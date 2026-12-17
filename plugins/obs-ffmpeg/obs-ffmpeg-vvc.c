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
#include <libavcodec/avcodec.h>

/* ------------------------------------------------------------------------- */
/* Encodetron H.266 / VVC Encoder (Fraunhofer libvvenc 10-Bit 4:2:0)         */

struct vvenc_encoder {
	struct ffmpeg_video_encoder ffve;
	DARRAY(uint8_t) header;
};

static const char *vvenc_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "H.266 / VVC (libvvenc 10-Bit)";
}

static void vvenc_video_info(void *data, struct video_scale_info *info)
{
	UNUSED_PARAMETER(data);
	info->format = VIDEO_FORMAT_I010;
}

static void vvenc_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "rate_control", "CQP");
	obs_data_set_default_int(settings, "luma_qp_offset", 0);
	obs_data_set_default_int(settings, "chroma_qp_offset", 0);
	obs_data_set_default_int(settings, "bitrate", 8000);
	obs_data_set_default_int(settings, "qp", 28);
	obs_data_set_default_string(settings, "preset", "faster");
	obs_data_set_default_string(settings, "tier", "auto");
	obs_data_set_default_int(settings, "keyint_sec", 2);
	obs_data_set_default_int(settings, "refs", 4);
	obs_data_set_default_int(settings, "bf", 4);
	obs_data_set_default_string(settings, "b_ref_mode", "middle");
	obs_data_set_default_int(settings, "rc_lookahead", 32);
	obs_data_set_default_int(settings, "aq_mode", 1);
}

static obs_properties_t *vvenc_properties(void *unused)
{
	UNUSED_PARAMETER(unused);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_list(props, "rate_control", obs_module_text("RateControl"),
	                                            OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, "CQP", "CQP");
	obs_property_list_add_string(p, "CBR", "CBR");
	obs_properties_add_int(props, "luma_qp_offset", "Luma QP Offset (0 = Default)", -12, 12, 1);
	obs_properties_add_int(props, "chroma_qp_offset", "Chroma QP Offset (0 = Default, Cb/Cr)", -12, 12, 1);
	obs_properties_add_int(props, "bitrate", obs_module_text("Bitrate"), 1, 300000, 1);
	obs_properties_add_int(props, "qp", "QP", 0, 63, 1);
	obs_properties_add_int(props, "keyint_sec", obs_module_text("KeyframeIntervalSec"), 1, 10, 1);

	p = obs_properties_add_list(props, "preset", obs_module_text("Preset"),
	                            OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, "faster", "faster");
	obs_property_list_add_string(p, "fast", "fast");
	obs_property_list_add_string(p, "medium", "medium");
	obs_property_list_add_string(p, "slow", "slow");
	obs_property_list_add_string(p, "slower", "slower");

	p = obs_properties_add_list(props, "tier", "VVC Tier",
	                            OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, "Auto (High for >4K / High Bitrate)", "auto");
	obs_property_list_add_string(p, "Main", "main");
	obs_property_list_add_string(p, "High", "high");

	obs_properties_add_int(props, "refs", "P-Frames (Ref)", 1, 16, 1);
	obs_properties_add_int(props, "bf", "Max B-Frames", 0, 16, 1);
	obs_property_t *bref_vv = obs_properties_add_list(props, "b_ref_mode", "B-Frames as Reference",
	                                                  OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(bref_vv, "Disabled", "disabled");
	obs_property_list_add_string(bref_vv, "Each (Every B-Frame as Reference)", "each");
	obs_property_list_add_string(bref_vv, "Middle (B-Pyramid)", "middle");
	obs_properties_add_int(props, "rc_lookahead", "Lookahead (Frames)", 0, 250, 1);
	obs_property_t *aq_vv = obs_properties_add_list(props, "aq_mode", "AQ Mode",
	                                                OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(aq_vv, "0 - Disabled", 0);
	obs_property_list_add_int(aq_vv, "1 - Perceptual QPA (Default)", 1);
	obs_properties_add_text(props, "ffmpeg_opts", obs_module_text("FFmpegOpts"), OBS_TEXT_DEFAULT);
	return props;
}

static void vvenc_destroy(void *data)
{
	struct vvenc_encoder *enc = data;
	ffmpeg_video_encoder_free(&enc->ffve);
	da_free(enc->header);
	bfree(enc);
}

static void vvenc_on_first_packet(void *data, AVPacket *pkt, struct darray *da)
{
	struct vvenc_encoder *enc = data;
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

static void *vvenc_create(obs_data_t *settings, obs_encoder_t *encoder)
{
	struct vvenc_encoder *enc = bzalloc(sizeof(*enc));
	if (!ffmpeg_video_encoder_init(&enc->ffve, enc, encoder, "libvvenc", NULL, "H.266 / VVC", NULL, vvenc_on_first_packet)) {
		vvenc_destroy(enc);
		return NULL;
	}

	const char *rc = obs_data_get_string(settings, "rate_control");
	int bitrate = (int)obs_data_get_int(settings, "bitrate");
	int qp = (int)obs_data_get_int(settings, "qp");
	int keyint_sec = (int)obs_data_get_int(settings, "keyint_sec");
	if (keyint_sec < 1) keyint_sec = 2;

	const char *preset = obs_data_get_string(settings, "preset");
	const char *tier = obs_data_get_string(settings, "tier");
	int bf_vv = (int)obs_data_get_int(settings, "bf");
	int la_vvenc = (int)obs_data_get_int(settings, "rc_lookahead");
	int refs_vv = (int)obs_data_get_int(settings, "refs");
	int aq_vv = (int)obs_data_get_int(settings, "aq_mode");

	if (refs_vv < 1) refs_vv = 4;
	if (refs_vv > 16) refs_vv = 16;
	if (bf_vv < 0) bf_vv = 0;
	if (bf_vv > 16) bf_vv = 16;
	if (la_vvenc < 0) la_vvenc = 0;
	if (la_vvenc > 250) la_vvenc = 250;

	video_t *video = obs_encoder_video(encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	struct video_scale_info info;
	info.format = VIDEO_FORMAT_I010;
	info.colorspace = voi->colorspace;
	info.range = voi->range;

	enc->ffve.context->thread_count = 0;
	const char *bref_vv = obs_data_get_string(settings, "b_ref_mode");
        enc->ffve.context->refs = refs_vv;
        if (bref_vv && astrcmpi(bref_vv, "disabled") == 0)
                av_opt_set(enc->ffve.context->priv_data, "vvenc-params", "MaxBFrames=0", 0);
	enc->ffve.context->max_b_frames = bf_vv;

	if (preset && *preset)
		av_opt_set(enc->ffve.context->priv_data, "preset", preset, 0);

	av_opt_set_int(enc->ffve.context->priv_data, "period", keyint_sec, 0);
	av_opt_set_int(enc->ffve.context->priv_data, "qpa", aq_vv > 0 ? 1 : 0, 0);
        {
                char *cur_vp = NULL;
                av_opt_get(enc->ffve.context->priv_data, "vvenc-params", 0, (uint8_t **)&cur_vp);
                struct dstr vp_all = {0};
                if (cur_vp && *cur_vp)
                        dstr_printf(&vp_all, "%s:LookAhead=%d:NumRefPics=%d", cur_vp, la_vvenc, refs_vv);
                else
                        dstr_printf(&vp_all, "LookAhead=%d:NumRefPics=%d", la_vvenc, refs_vv);
                av_opt_set(enc->ffve.context->priv_data, "vvenc-params", vp_all.array, 0);
                dstr_free(&vp_all);
                av_free(cur_vp);
        }

	const char *eff_tier = "main";
	if (tier && strcmp(tier, "high") == 0) {
		eff_tier = "high";
	} else if (!tier || strcmp(tier, "auto") == 0) {
		if (voi->width > 4096 || voi->height > 2160 || bitrate > 25000)
			eff_tier = "high";
	}
	av_opt_set(enc->ffve.context->priv_data, "tier", eff_tier, 0);

	if (astrcmpi(rc, "CQP") == 0) {
		bitrate = 0;
		if (qp < 0) qp = 28;
		if (qp > 63) qp = 63;
		av_opt_set_int(enc->ffve.context->priv_data, "qp", qp, 0);
	}

	const char *ffmpeg_opts = obs_data_get_string(settings, "ffmpeg_opts");
	ffmpeg_video_encoder_update(&enc->ffve, bitrate, keyint_sec, voi, &info, ffmpeg_opts);
	int luma_qp_off = (int)obs_data_get_int(settings, "luma_qp_offset");
	int chroma_qp_off = (int)obs_data_get_int(settings, "chroma_qp_offset");
	if (luma_qp_off != 0) {
		int64_t cur_qp = 28;
		av_opt_get_int(enc->ffve.context->priv_data, "qp", 0, &cur_qp);
		cur_qp += luma_qp_off;
		if (cur_qp < 0) cur_qp = 0;
		if (cur_qp > 63) cur_qp = 63;
		av_opt_set_int(enc->ffve.context->priv_data, "qp", cur_qp, 0);
	}
	if (chroma_qp_off != 0) {
		struct dstr vp = {0};
		dstr_printf(&vp, "CbQpOffset=%d:CrQpOffset=%d", chroma_qp_off, chroma_qp_off);
		av_opt_set(enc->ffve.context->priv_data, "vvenc-params", vp.array, 0);
		dstr_free(&vp);
	}
	enc->ffve.context->pix_fmt = AV_PIX_FMT_YUV420P10LE;
	enc->ffve.context->color_range = AVCOL_RANGE_MPEG;
	bool use_bufsize = obs_data_get_bool(settings, "use_bufsize");
	int64_t bufsize = obs_data_get_int(settings, "bufsize");
	if (enc->ffve.context->bit_rate > 0 && enc->ffve.context->rc_max_rate < enc->ffve.context->bit_rate * 2) {
		enc->ffve.context->rc_max_rate = enc->ffve.context->bit_rate * 2;
	}
	if (use_bufsize && bufsize > 0) {
		enc->ffve.context->rc_buffer_size = (int)(bufsize * 1000);
	} else if (enc->ffve.context->bit_rate > 0) {
		int64_t vvc_buf = (keyint_sec > 0) ? (enc->ffve.context->bit_rate * keyint_sec) : (enc->ffve.context->bit_rate * 2);
		if (vvc_buf < enc->ffve.context->bit_rate * 2) vvc_buf = enc->ffve.context->bit_rate * 2;
		enc->ffve.context->rc_buffer_size = (int)vvc_buf;
	}
	if (enc->ffve.context->gop_size > 0) {
		int g = ((enc->ffve.context->gop_size + 16) / 32) * 32;
		if (g < 32) g = 32;
		enc->ffve.context->gop_size = g;
	}
	enc->ffve.context->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

	if (!ffmpeg_video_encoder_init_codec(&enc->ffve)) {
		vvenc_destroy(enc);
		return NULL;
	}
	return enc;
}

static bool vvenc_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet, bool *received_packet)
{
	struct vvenc_encoder *enc = data;
	return ffmpeg_video_encode(&enc->ffve, frame, packet, received_packet);
}

static bool vvenc_extra_data(void *data, uint8_t **extra_data, size_t *size)
{
	struct vvenc_encoder *enc = data;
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

struct obs_encoder_info vvenc_encoder_info = {
	.id = "ffmpeg_vvenc",
	.type = OBS_ENCODER_VIDEO,
	.codec = "vvc",
	.caps = OBS_ENCODER_CAP_ROI,
	.get_name = vvenc_getname,
	.create = vvenc_create,
	.destroy = vvenc_destroy,
	.encode = vvenc_encode,
	.get_defaults = vvenc_defaults,
	.get_properties = vvenc_properties,
	.get_extra_data = vvenc_extra_data,
	.get_video_info = vvenc_video_info,
};
