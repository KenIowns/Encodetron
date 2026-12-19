/******************************************************************************
    Copyright (C) 2026 Encodetron

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.
******************************************************************************/

#include "obs-ffmpeg-video-encoders.h"
#include <obs-module.h>
#include <util/darray.h>
#include <util/platform.h>
#include <libavutil/opt.h>
#include <libavutil/hwcontext.h>
#include <libavcodec/avcodec.h>

struct vulkan_video_encoder {
	struct ffmpeg_video_encoder ffve;
	AVBufferRef *hw_device_ctx;
	AVBufferRef *hw_frames_ctx;
	AVFrame *hw_frame;
	DARRAY(uint8_t) header;
	bool is_av1;
};

static void vulkan_video_destroy(void *data)
{
	struct vulkan_video_encoder *enc = data;
	if (enc->hw_frame)
		av_frame_free(&enc->hw_frame);
	ffmpeg_video_encoder_free(&enc->ffve);
	if (enc->hw_frames_ctx)
		av_buffer_unref(&enc->hw_frames_ctx);
	if (enc->hw_device_ctx)
		av_buffer_unref(&enc->hw_device_ctx);
	da_free(enc->header);
	bfree(enc);
}

static void vulkan_on_first_packet(void *data, AVPacket *pkt, struct darray *da)
{
	struct vulkan_video_encoder *enc = data;
	if (enc->ffve.context && enc->ffve.context->extradata && enc->ffve.context->extradata_size > 0) {
		da_copy_array(enc->header, enc->ffve.context->extradata, enc->ffve.context->extradata_size);
	} else {
		for (int i = 0; i < pkt->side_data_elems; i++) {
			AVPacketSideData *sd = pkt->side_data + i;
			if (sd->type == AV_PKT_DATA_NEW_EXTRADATA) {
				da_copy_array(enc->header, sd->data, sd->size);
				break;
			}
		}
	}
	darray_copy_array(1, da, pkt->data, pkt->size);
}

static void vulkan_video_info(void *data, struct video_scale_info *info)
{
	UNUSED_PARAMETER(data);
	switch (info->format) {
	case VIDEO_FORMAT_I010:
	case VIDEO_FORMAT_P010:
	case VIDEO_FORMAT_I210:
	case VIDEO_FORMAT_I412:
	case VIDEO_FORMAT_P210:
	case VIDEO_FORMAT_P410:
	case VIDEO_FORMAT_P016:
	case VIDEO_FORMAT_P216:
	case VIDEO_FORMAT_I016:
	case VIDEO_FORMAT_I216:
	case VIDEO_FORMAT_I416:
	case VIDEO_FORMAT_P416:
		info->format = VIDEO_FORMAT_P010;
		break;
	default:
		info->format = VIDEO_FORMAT_NV12;
		break;
	}
}

static void *vulkan_video_create_internal(obs_data_t *settings, obs_encoder_t *encoder, const char *codec_name,
                                          const char *display_name, bool is_av1)
{
	struct vulkan_video_encoder *enc = bzalloc(sizeof(*enc));
	enc->is_av1 = is_av1;

	if (av_hwdevice_ctx_create(&enc->hw_device_ctx, AV_HWDEVICE_TYPE_VULKAN, NULL, NULL, 0) < 0 || !enc->hw_device_ctx) {
		blog(LOG_WARNING, "[Vulkan Video] Could not initialize Vulkan hardware device for %s", codec_name);
		vulkan_video_destroy(enc);
		return NULL;
	}

	if (!ffmpeg_video_encoder_init(&enc->ffve, enc, encoder, codec_name, NULL, display_name, NULL, vulkan_on_first_packet)) {
		vulkan_video_destroy(enc);
		return NULL;
	}

	const char *rc = obs_data_get_string(settings, "rate_control");
	int bitrate = (int)obs_data_get_int(settings, "bitrate");
	int cqp = (int)obs_data_get_int(settings, "cqp");
	int keyint_sec = (int)obs_data_get_int(settings, "keyint_sec");
	int enc_bd = (int)obs_data_get_int(settings, "encodetron_bitdepth");

	video_t *video = obs_encoder_video(encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	struct video_scale_info info;
	info.format = voi->format;
	info.colorspace = voi->colorspace;
	info.range = voi->range;
	vulkan_video_info(enc, &info);

	enum AVPixelFormat sw_fmt = (info.format == VIDEO_FORMAT_P010) ? AV_PIX_FMT_P010LE : AV_PIX_FMT_NV12;
	if (enc_bd == 8)
		sw_fmt = AV_PIX_FMT_NV12;
	else if (enc_bd == 10)
		sw_fmt = AV_PIX_FMT_P010LE;
	else if (enc_bd >= 12)
		sw_fmt = AV_PIX_FMT_P010LE;

	int bframes = (int)obs_data_get_int(settings, "bf");
	const char *b_ref = obs_data_get_string(settings, "b_ref_mode");
	const char *aq_mode = obs_data_get_string(settings, "aq_mode");
	int lookahead = (int)obs_data_get_int(settings, "rc_lookahead");
	if (bframes < 0) bframes = 0;
	if (bframes > 4) bframes = 4;
	enc->ffve.context->max_b_frames = enc->is_av1 ? 0 : bframes;
	if (bframes > 0) {
		enc->ffve.context->refs = 4;
		if (b_ref && *b_ref)
			av_opt_set(enc->ffve.context->priv_data, "b_ref_mode", b_ref, 0);
	}
	if (lookahead < 0) lookahead = 0;
	if (lookahead > 32) lookahead = 32;
	if (lookahead > 0) {
		av_opt_set_int(enc->ffve.context->priv_data, "rc-lookahead", lookahead, 0);
		av_opt_set_int(enc->ffve.context->priv_data, "lookahead", lookahead, 0);
	}
	if (aq_mode && *aq_mode) {
		if (strcmp(aq_mode, "spatial") == 0) {
			av_opt_set_int(enc->ffve.context->priv_data, "spatial_aq", 1, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "temporal_aq", 0, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "aq_mode", 1, 0);
		} else if (strcmp(aq_mode, "temporal") == 0) {
			av_opt_set_int(enc->ffve.context->priv_data, "spatial_aq", 0, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "temporal_aq", 1, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "aq_mode", 2, 0);
		} else if (strcmp(aq_mode, "both") == 0) {
			av_opt_set_int(enc->ffve.context->priv_data, "spatial_aq", 1, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "temporal_aq", 1, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "aq_mode", 3, 0);
		} else {
			av_opt_set_int(enc->ffve.context->priv_data, "spatial_aq", 0, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "temporal_aq", 0, 0);
			av_opt_set_int(enc->ffve.context->priv_data, "aq_mode", 0, 0);
		}
	}

	if (astrcmpi(rc, "CQP") == 0) {
		bitrate = 0;
		if (cqp < 1) cqp = 24;
		av_opt_set_int(enc->ffve.context->priv_data, "qp", cqp, 0);
	}

	const char *ffmpeg_opts = obs_data_get_string(settings, "ffmpeg_opts");
	ffmpeg_video_encoder_update(&enc->ffve, bitrate, keyint_sec, voi, &info, ffmpeg_opts);
	if (bitrate > 0)
		enc->ffve.context->rc_buffer_size = (keyint_sec > 0) ? (bitrate * 1000 * keyint_sec) : (bitrate * 1000);

	enc->hw_frames_ctx = av_hwframe_ctx_alloc(enc->hw_device_ctx);
	if (!enc->hw_frames_ctx) {
		vulkan_video_destroy(enc);
		return NULL;
	}
	AVHWFramesContext *fctx = (AVHWFramesContext *)enc->hw_frames_ctx->data;
	fctx->format = AV_PIX_FMT_VULKAN;
	fctx->sw_format = sw_fmt;
	fctx->width = enc->ffve.context->width;
	fctx->height = enc->ffve.context->height;
	fctx->initial_pool_size = 0;

	if (av_hwframe_ctx_init(enc->hw_frames_ctx) < 0) {
		if (sw_fmt != AV_PIX_FMT_P010LE && sw_fmt != AV_PIX_FMT_NV12) {
			sw_fmt = AV_PIX_FMT_P010LE;
			fctx->sw_format = sw_fmt;
		}
		if (av_hwframe_ctx_init(enc->hw_frames_ctx) < 0) {
			blog(LOG_WARNING, "[Vulkan Video] Failed to init Vulkan frames context for %s", codec_name);
			vulkan_video_destroy(enc);
			return NULL;
		}
	}

	enc->ffve.context->pix_fmt = AV_PIX_FMT_VULKAN;
	enc->ffve.context->hw_frames_ctx = av_buffer_ref(enc->hw_frames_ctx);
	enc->ffve.context->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

        int target_qp = (int)obs_data_get_int(settings, "gpu_target_qp");
        int min_qp = (int)obs_data_get_int(settings, "gpu_min_qp");
        int max_qp = (int)obs_data_get_int(settings, "gpu_max_qp");
        if (target_qp >= 0) {
                av_opt_set_int(enc->ffve.context->priv_data, "qp", target_qp, 0);
                enc->ffve.context->global_quality = target_qp;
        }
        if (min_qp >= 0) {
                enc->ffve.context->qmin = min_qp;
                av_opt_set_int(enc->ffve.context->priv_data, "qmin", min_qp, 0);
        }
        if (max_qp >= 0) {
                enc->ffve.context->qmax = max_qp;
                av_opt_set_int(enc->ffve.context->priv_data, "qmax", max_qp, 0);
        }
	if (avcodec_open2(enc->ffve.context, enc->ffve.avcodec, NULL) < 0) {
		blog(LOG_WARNING, "[Vulkan Video] Failed to open %s codec", codec_name);
		vulkan_video_destroy(enc);
		return NULL;
	}
	enc->ffve.vframe = av_frame_alloc();
	if (!enc->ffve.vframe) {
		vulkan_video_destroy(enc);
		return NULL;
	}
	enc->ffve.vframe->format = sw_fmt;
	enc->ffve.vframe->width = enc->ffve.context->width;
	enc->ffve.vframe->height = enc->ffve.context->height;
	enc->ffve.vframe->colorspace = enc->ffve.context->colorspace;
	enc->ffve.vframe->color_range = enc->ffve.context->color_range;
	if (av_frame_get_buffer(enc->ffve.vframe, 0) < 0) {
		blog(LOG_WARNING, "[Vulkan Video] Failed to allocate sw vframe for %s", codec_name);
		vulkan_video_destroy(enc);
		return NULL;
	}
	enc->hw_frame = av_frame_alloc();
	if (!enc->hw_frame) {
		vulkan_video_destroy(enc);
		return NULL;
	}
	enc->ffve.initialized = true;

	av_frame_free(&enc->ffve.vframe);
enc->ffve.vframe = av_frame_alloc();
enc->ffve.vframe->format = sw_fmt;
enc->ffve.vframe->width = enc->ffve.context->width;
enc->ffve.vframe->height = enc->ffve.context->height;
av_frame_get_buffer(enc->ffve.vframe, base_get_alignment());
enc->hw_frame = av_frame_alloc();
return enc;
}
static bool vulkan_video_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet, bool *received_packet)
{
struct vulkan_video_encoder *enc = data;
if (!enc || !enc->ffve.initialized)
return false;
if (av_frame_make_writable(enc->ffve.vframe) < 0)
		return false;
	for (int i = 0; i < MAX_AV_PLANES; i++) {
if (!frame->data[i])
break;
memcpy(enc->ffve.vframe->data[i], frame->data[i],
(size_t)enc->ffve.vframe->linesize[i] *
(i == 0 ? (size_t)enc->ffve.context->height : (size_t)enc->ffve.context->height / 2));
}
av_frame_unref(enc->hw_frame);
if (av_hwframe_get_buffer(enc->hw_frames_ctx, enc->hw_frame, 0) < 0)
return false;
if (av_hwframe_transfer_data(enc->hw_frame, enc->ffve.vframe, 0) < 0)
return false;
enc->hw_frame->pts = frame->pts;
int ret = avcodec_send_frame(enc->ffve.context, enc->hw_frame);
if (ret < 0)
return false;
AVPacket *pkt = av_packet_alloc();
ret = avcodec_receive_packet(enc->ffve.context, pkt);
if (ret == 0) {
if (enc->ffve.first_packet) {
enc->ffve.first_packet = false;
enc->ffve.on_first_packet(enc, pkt, &enc->ffve.buffer.da);
} else {
darray_copy_array(1, &enc->ffve.buffer.da, pkt->data, pkt->size);
}
packet->pts = pkt->pts;
packet->dts = pkt->dts;
packet->data = enc->ffve.buffer.array;
packet->size = enc->ffve.buffer.num;
packet->type = OBS_ENCODER_VIDEO;
packet->keyframe = (pkt->flags & AV_PKT_FLAG_KEY) != 0;
*received_packet = true;
} else {
*received_packet = false;
}
av_packet_free(&pkt);
return true;
}
static bool vulkan_video_extra_data(void *data, uint8_t **extra_data, size_t *size)
{
struct vulkan_video_encoder *enc = data;
if (enc->header.num > 0) {
*extra_data = enc->header.array;
*size = enc->header.num;
return true;
}
if (enc->ffve.context && enc->ffve.context->extradata && enc->ffve.context->extradata_size > 0) {
*extra_data = enc->ffve.context->extradata;
*size = enc->ffve.context->extradata_size;
return true;
}
return false;
}
static void vulkan_video_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "rate_control", "CBR");
	obs_data_set_default_int(settings, "bitrate", 12000);
        obs_data_set_default_int(settings, "gpu_target_qp", -1);
        obs_data_set_default_int(settings, "gpu_min_qp", -1);
        obs_data_set_default_int(settings, "gpu_max_qp", -1);
	obs_data_set_default_int(settings, "luma_qp_offset", 0);
	obs_data_set_default_int(settings, "chroma_qp_offset", 0);
	obs_data_set_default_int(settings, "cqp", 24);
	obs_data_set_default_int(settings, "encodetron_bitdepth", 0);
	obs_data_set_default_int(settings, "keyint_sec", 2);
	obs_data_set_default_int(settings, "bf", 2);
	obs_data_set_default_string(settings, "b_ref_mode", "middle");
	obs_data_set_default_string(settings, "aq_mode", "spatial");
	obs_data_set_default_int(settings, "rc_lookahead", 8);
}

static obs_properties_t *vulkan_video_properties(void *unused)
{
	UNUSED_PARAMETER(unused);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_list(props, "rate_control", obs_module_text("RateControl"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, "CBR", "CBR");
	obs_property_list_add_string(p, "CQP", "CQP");
	obs_properties_add_int(props, "bitrate", obs_module_text("Bitrate"), 1, 500000, 1);
        obs_property_t *p_tqp = obs_properties_add_int(props, "gpu_target_qp", "Target / Average QP (-1 = Default)", -1, 255, 1);
        obs_property_set_long_description(p_tqp, "Target / Average QP. Leave at -1 for encoder default.");
        obs_property_t *p_minqp = obs_properties_add_int(props, "gpu_min_qp", "Minimum QP (-1 = Default — Warning: Do not change unless needed)", -1, 255, 1);
        obs_property_set_long_description(p_minqp, "WARNING: Leave Minimum QP at -1 (Default). Changing Min/Max QP can cause severe bitrate spikes or artifacts — only adjust Target QP.");
        obs_property_t *p_maxqp = obs_properties_add_int(props, "gpu_max_qp", "Maximum QP (-1 = Default — Warning: Do not change unless needed)", -1, 255, 1);
        obs_property_set_long_description(p_maxqp, "WARNING: Leave Maximum QP at -1 (Default). Changing Min/Max QP can cause severe bitrate spikes or blockiness — only adjust Target QP.");
	obs_properties_add_int(props, "luma_qp_offset", "Luma QP Offset (0 = Default)", -12, 12, 1);
	obs_properties_add_int(props, "chroma_qp_offset", "Chroma QP Offset (0 = Default)", -12, 12, 1);
	obs_properties_add_int(props, "cqp", "CQP", 1, 51, 1);
	obs_properties_add_int(props, "keyint_sec", obs_module_text("KeyframeIntervalSec"), 0, 10, 1);
	obs_properties_add_int(props, "bf", "Max B-Frames", 0, 4, 1);
	obs_property_t *bref_p = obs_properties_add_list(props, "b_ref_mode", "B-Frames as Reference", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(bref_p, "Disabled", "disabled");
	obs_property_list_add_string(bref_p, "Each (Every B-Frame as Reference)", "each");
	obs_property_list_add_string(bref_p, "Middle (B-Pyramid)", "middle");
	obs_property_t *aq_p = obs_properties_add_list(props, "aq_mode", "AQ Mode (Adaptive Quantization)", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(aq_p, "Disabled", "disabled");
	obs_property_list_add_string(aq_p, "Spatial AQ", "spatial");
	obs_property_list_add_string(aq_p, "Temporal AQ", "temporal");
	obs_property_list_add_string(aq_p, "Spatial + Temporal AQ", "both");
	obs_properties_add_int(props, "rc_lookahead", "Lookahead (Frames)", 0, 32, 1);
	obs_properties_add_text(props, "ffmpeg_opts", obs_module_text("FFmpegOpts"), OBS_TEXT_DEFAULT);
	return props;
}

static const char *av1_vulkan_getname(void *unused) { UNUSED_PARAMETER(unused); return "Vulkan Video AV1 (8/10/12-Bit Hardware)"; }
static const char *hevc_vulkan_getname(void *unused) { UNUSED_PARAMETER(unused); return "Vulkan Video HEVC / H.265 (8/10/12-Bit Hardware)"; }
static const char *h264_vulkan_getname(void *unused) { UNUSED_PARAMETER(unused); return "Vulkan Video H.264 (8/10-Bit Hardware)"; }
static void *av1_vulkan_create(obs_data_t *s, obs_encoder_t *e) { return vulkan_video_create_internal(s, e, "av1_vulkan", "Vulkan AV1", true); }
static void *hevc_vulkan_create(obs_data_t *s, obs_encoder_t *e) { return vulkan_video_create_internal(s, e, "hevc_vulkan", "Vulkan HEVC", false); }
static void *h264_vulkan_create(obs_data_t *s, obs_encoder_t *e) { return vulkan_video_create_internal(s, e, "h264_vulkan", "Vulkan H.264", false); }
struct obs_encoder_info av1_vulkan_encoder_info = {
.id = "ffmpeg_av1_vulkan",
.type = OBS_ENCODER_VIDEO,
.codec = "av1",
	.caps = OBS_ENCODER_CAP_ROI,
.get_name = av1_vulkan_getname,
.create = av1_vulkan_create,
.destroy = vulkan_video_destroy,
.encode = vulkan_video_encode,
.get_defaults = vulkan_video_defaults,
.get_properties = vulkan_video_properties,
.get_extra_data = vulkan_video_extra_data,
.get_video_info = vulkan_video_info,
};
struct obs_encoder_info hevc_vulkan_encoder_info = {
.id = "ffmpeg_hevc_vulkan",
.type = OBS_ENCODER_VIDEO,
.codec = "hevc",
	.caps = OBS_ENCODER_CAP_ROI,
.get_name = hevc_vulkan_getname,
.create = hevc_vulkan_create,
.destroy = vulkan_video_destroy,
.encode = vulkan_video_encode,
.get_defaults = vulkan_video_defaults,
.get_properties = vulkan_video_properties,
.get_extra_data = vulkan_video_extra_data,
.get_video_info = vulkan_video_info,
};
struct obs_encoder_info h264_vulkan_encoder_info = {
.id = "ffmpeg_h264_vulkan",
.type = OBS_ENCODER_VIDEO,
.codec = "h264",
	.caps = OBS_ENCODER_CAP_ROI,
.get_name = h264_vulkan_getname,
.create = h264_vulkan_create,
.destroy = vulkan_video_destroy,
.encode = vulkan_video_encode,
.get_defaults = vulkan_video_defaults,
.get_properties = vulkan_video_properties,
.get_extra_data = vulkan_video_extra_data,
.get_video_info = vulkan_video_info,
};
