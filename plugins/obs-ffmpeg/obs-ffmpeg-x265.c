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
#include "encodetron_hevc_cqm.h"

/* ------------------------------------------------------------------------- */
/* Encodetron High-Bit-Depth CPU Encoders: libx265 (12-bit) & FFV1 (16-bit)  */

struct hbd_sw_encoder {
	struct ffmpeg_video_encoder ffve;
	bool is_ffv1;
};

static enum AVPixelFormat pick_hbd_pix_fmt(enum video_format canvas_fmt, int bd, bool allow_14_16)
{
	bool is_444 = (canvas_fmt == VIDEO_FORMAT_P416 || canvas_fmt == VIDEO_FORMAT_I416 || canvas_fmt == VIDEO_FORMAT_P410 || canvas_fmt == VIDEO_FORMAT_I444 || canvas_fmt == VIDEO_FORMAT_I412);
	bool is_422 = (canvas_fmt == VIDEO_FORMAT_P216 || canvas_fmt == VIDEO_FORMAT_P210 || canvas_fmt == VIDEO_FORMAT_I216 || canvas_fmt == VIDEO_FORMAT_I422 || canvas_fmt == VIDEO_FORMAT_I210);

	if (allow_14_16 && bd >= 16)
		return is_444 ? AV_PIX_FMT_YUV444P16LE : (is_422 ? AV_PIX_FMT_YUV422P16LE : AV_PIX_FMT_YUV420P16LE);
	if (allow_14_16 && bd >= 14)
		return is_444 ? AV_PIX_FMT_YUV444P14LE : (is_422 ? AV_PIX_FMT_YUV422P14LE : AV_PIX_FMT_YUV420P14LE);
	if (bd >= 12)
		return is_444 ? AV_PIX_FMT_YUV444P12LE : (is_422 ? AV_PIX_FMT_YUV422P12LE : AV_PIX_FMT_YUV420P12LE);
	if (bd >= 10)
		return is_444 ? AV_PIX_FMT_YUV444P10LE : (is_422 ? AV_PIX_FMT_YUV422P10LE : AV_PIX_FMT_YUV420P10LE);
	return is_444 ? AV_PIX_FMT_YUV444P : (is_422 ? AV_PIX_FMT_YUV422P : AV_PIX_FMT_YUV420P);
}

static void hbd_video_info(void *data, struct video_scale_info *info)
{
	struct hbd_sw_encoder *enc = data;
	video_t *video = obs_encoder_video(enc->ffve.encoder);
	const struct video_output_info *voi = video ? video_output_get_info(video) : NULL;
	obs_data_t *settings = obs_encoder_get_settings(enc->ffve.encoder);
	int bd = settings ? (int)obs_data_get_int(settings, "encodetron_bitdepth") : 10;
	if (settings)
		obs_data_release(settings);
	if (bd <= 0)
		bd = 10;

	if (bd == 8) {
		if (voi && (voi->format == VIDEO_FORMAT_P416 || voi->format == VIDEO_FORMAT_I416 || voi->format == VIDEO_FORMAT_P410 || voi->format == VIDEO_FORMAT_I412 || voi->format == VIDEO_FORMAT_I444))
			info->format = VIDEO_FORMAT_I444;
		else if (voi && (voi->format == VIDEO_FORMAT_P216 || voi->format == VIDEO_FORMAT_P210 || voi->format == VIDEO_FORMAT_I216 || voi->format == VIDEO_FORMAT_I422))
			info->format = VIDEO_FORMAT_I422;
		else
			info->format = VIDEO_FORMAT_I420;
	} else if (voi) {
		if (voi->format == VIDEO_FORMAT_I444)
			info->format = VIDEO_FORMAT_P416;
		else if (voi->format == VIDEO_FORMAT_I422)
			info->format = VIDEO_FORMAT_P216;
		else if (voi->format == VIDEO_FORMAT_NV12 || voi->format == VIDEO_FORMAT_I420)
			info->format = VIDEO_FORMAT_I010;
		else
			if (voi->format == VIDEO_FORMAT_I444)
                        info->format = VIDEO_FORMAT_P416;
                else if (voi->format == VIDEO_FORMAT_I422)
                        info->format = VIDEO_FORMAT_P216;
                else if (voi->format == VIDEO_FORMAT_NV12 || voi->format == VIDEO_FORMAT_I420)
                        info->format = VIDEO_FORMAT_I010;
                else
                        info->format = voi->format;
	}
}
static bool hbd_update(struct hbd_sw_encoder *enc, obs_data_t *settings)
{
	const char *rc = obs_data_get_string(settings, "rate_control");
	int bitrate = (int)obs_data_get_int(settings, "bitrate");
	int crf = (int)obs_data_get_int(settings, "crf");
	int keyint_sec = (int)obs_data_get_int(settings, "keyint_sec");
	const char *preset = obs_data_get_string(settings, "preset");
	const char *ffmpeg_opts = obs_data_get_string(settings, "ffmpeg_opts");
	int bd = (int)obs_data_get_int(settings, "encodetron_bitdepth");
	if (bd <= 0)
		bd = 10;
	video_t *video = obs_encoder_video(enc->ffve.encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	struct video_scale_info info = {0};
	info.format = voi->format;
	info.colorspace = voi->colorspace;
	info.range = voi->range;
	hbd_video_info(enc, &info);
	if (bd >= 10 && info.format == VIDEO_FORMAT_P010)
		info.format = VIDEO_FORMAT_I010;
	enc->ffve.context->thread_count = 0;
	if (enc->is_ffv1) {
		av_opt_set_int(enc->ffve.context->priv_data, "level", 3, 0);
		av_opt_set_int(enc->ffve.context->priv_data, "coder", 1, 0);
		av_opt_set_int(enc->ffve.context->priv_data, "context", 1, 0);
		av_opt_set_int(enc->ffve.context->priv_data, "slicecrc", 1, 0);
	} else {
		if (preset && *preset)
			av_opt_set(enc->ffve.context->priv_data, "preset", preset, 0);
		if (rc && astrcmpi(rc, "CRF") == 0) {
			bitrate = 0;
			av_opt_set_int(enc->ffve.context->priv_data, "crf", crf, 0);
		}
                {
                        char *sl = build_x265_scaling_list(settings);
                        if (sl) {
                                struct dstr x265p = {0};
                                dstr_printf(&x265p, "scaling-list=%s", sl);
                                av_opt_set(enc->ffve.context->priv_data, "x265-params", x265p.array, 0);
                                dstr_free(&x265p);
                                bfree(sl);
                        }
                }
	}
	ffmpeg_video_encoder_update(&enc->ffve, bitrate, keyint_sec, voi, &info, ffmpeg_opts);
	bool use_bufsize = obs_data_get_bool(settings, "use_bufsize");
	int64_t bufsize = obs_data_get_int(settings, "bufsize");
	if (use_bufsize && bufsize > 0)
		enc->ffve.context->rc_buffer_size = (int)(bufsize * 1000);
	else if (bitrate > 0)
		enc->ffve.context->rc_buffer_size = (keyint_sec > 0) ? (bitrate * 1000 * keyint_sec) : (bitrate * 1000);
	int refs_265 = (int)obs_data_get_int(settings, "refs");
        int bf_265 = (int)obs_data_get_int(settings, "bf");
        const char *bref_265 = obs_data_get_string(settings, "b_ref_mode");
        int la_265 = (int)obs_data_get_int(settings, "rc_lookahead");
        int aq_265 = (int)obs_data_get_int(settings, "aq_mode");
        if (refs_265 < 1) refs_265 = 3;
        if (bf_265 < 0) bf_265 = 0;
        int bpyramid_265 = (bref_265 && astrcmpi(bref_265, "disabled") == 0) ? 0 : 1;
        enc->ffve.context->refs = refs_265;
        enc->ffve.context->max_b_frames = bf_265;
        if (!enc->is_ffv1) {
                char *cur_p = NULL;
                av_opt_get(enc->ffve.context->priv_data, "x265-params", 0, (uint8_t **)&cur_p);
                struct dstr xp = {0};
                if (cur_p && *cur_p)
                        dstr_printf(&xp, "%s:ref=%d:bframes=%d:b-pyramid=%d:rc-lookahead=%d:aq-mode=%d", cur_p, refs_265, bf_265, bpyramid_265, la_265, aq_265);
                else
                        dstr_printf(&xp, "ref=%d:bframes=%d:b-pyramid=%d:rc-lookahead=%d:aq-mode=%d", refs_265, bf_265, bpyramid_265, la_265, aq_265);
                av_opt_set(enc->ffve.context->priv_data, "x265-params", xp.array, 0);
                dstr_free(&xp);
                av_free(cur_p);
        }
        int luma_qp_off = (int)obs_data_get_int(settings, "luma_qp_offset");
	int chroma_qp_off = (int)obs_data_get_int(settings, "chroma_qp_offset");
	if (luma_qp_off != 0) {
		int cur_crf = (int)obs_data_get_int(settings, "crf") + luma_qp_off;
		if (cur_crf < 0) cur_crf = 0;
		if (cur_crf > 51) cur_crf = 51;
		av_opt_set_int(enc->ffve.context->priv_data, "crf", cur_crf, 0);
	}
	if (chroma_qp_off != 0) {
		char *cur_p = NULL;
		av_opt_get(enc->ffve.context->priv_data, "x265-params", 0, (uint8_t **)&cur_p);
		struct dstr xp = {0};
		if (cur_p && *cur_p)
			dstr_printf(&xp, "%s:cbqpoffs=%d:crqpoffs=%d", cur_p, chroma_qp_off, chroma_qp_off);
		else
			dstr_printf(&xp, "cbqpoffs=%d:crqpoffs=%d", chroma_qp_off, chroma_qp_off);
		av_opt_set(enc->ffve.context->priv_data, "x265-params", xp.array, 0);
		dstr_free(&xp);
		av_free(cur_p);
	}
	enc->ffve.context->pix_fmt = pick_hbd_pix_fmt(voi->format, bd, enc->is_ffv1);
	enc->ffve.context->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	return ffmpeg_video_encoder_init_codec(&enc->ffve);
}
static void hbd_destroy(void *data)
{
	struct hbd_sw_encoder *enc = data;
	ffmpeg_video_encoder_free(&enc->ffve);
	bfree(enc);
}
static void *x265_create(obs_data_t *settings, obs_encoder_t *encoder)
{
	struct hbd_sw_encoder *enc = bzalloc(sizeof(*enc));
	enc->is_ffv1 = false;
	if (!ffmpeg_video_encoder_init(&enc->ffve, enc, encoder, "libx265", NULL, "libx265", NULL, NULL)) {
		hbd_destroy(enc);
		return NULL;
	}
	if (!hbd_update(enc, settings)) {
		hbd_destroy(enc);
		return NULL;
	}
	return enc;
}
static bool hbd_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet, bool *received_packet)
{
	struct hbd_sw_encoder *enc = data;
	return ffmpeg_video_encode(&enc->ffve, frame, packet, received_packet);
}
static bool hbd_extra_data(void *data, uint8_t **extra_data, size_t *size)
{
	struct hbd_sw_encoder *enc = data;
	*extra_data = enc->ffve.context->extradata;
	*size = enc->ffve.context->extradata_size;
	return *size > 0;
}
static const char *x265_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "HEVC / H.265 (libx265 8/10/12-Bit)";
}
static void x265_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "rate_control", "CRF");
	obs_data_set_default_int(settings, "bitrate", 8000);
	obs_data_set_default_int(settings, "crf", 22);
	obs_data_set_default_int(settings, "luma_qp_offset", 0);
	obs_data_set_default_int(settings, "chroma_qp_offset", 0);
	obs_data_set_default_string(settings, "preset", "medium");
	obs_data_set_default_int(settings, "keyint_sec", 2);
	obs_data_set_default_int(settings, "refs", 4);
	obs_data_set_default_int(settings, "bf", 4);
	obs_data_set_default_string(settings, "b_ref_mode", "middle");
	obs_data_set_default_int(settings, "rc_lookahead", 40);
	obs_data_set_default_int(settings, "aq_mode", 2);
        add_hevc_scaling_defaults(settings);
}

static obs_properties_t *x265_properties(void *unused)
{
	UNUSED_PARAMETER(unused);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_list(props, "rate_control", obs_module_text("RateControl"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, "CRF", "CRF");
	obs_property_list_add_string(p, "CBR", "CBR");
	obs_properties_add_int(props, "bitrate", obs_module_text("Bitrate"), 1, 300000, 1);
	obs_properties_add_int(props, "crf", "CRF", 0, 51, 1);
	obs_properties_add_int(props, "luma_qp_offset", "Luma QP Offset (0 = Default)", -12, 12, 1);
	obs_properties_add_int(props, "chroma_qp_offset", "Chroma QP Offset (0 = Default, cb/cr)", -12, 12, 1);
	obs_properties_add_int(props, "keyint_sec", obs_module_text("KeyframeIntervalSec"), 0, 10, 1);
	p = obs_properties_add_list(props, "preset", obs_module_text("Preset"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, "ultrafast", "ultrafast");
	obs_property_list_add_string(p, "superfast", "superfast");
	obs_property_list_add_string(p, "veryfast", "veryfast");
	obs_property_list_add_string(p, "faster", "faster");
	obs_property_list_add_string(p, "fast", "fast");
	obs_property_list_add_string(p, "medium", "medium");
	obs_property_list_add_string(p, "slow", "slow");
	obs_property_list_add_string(p, "slower", "slower");
	obs_property_list_add_string(p, "veryslow", "veryslow");
	obs_properties_add_int(props, "refs", "P-Frames (Ref)", 1, 16, 1);
	obs_properties_add_int(props, "bf", "Max B-Frames", 0, 16, 1);
	obs_property_t *bref_x265 = obs_properties_add_list(props, "b_ref_mode", "B-Frames as Reference", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(bref_x265, "Disabled", "disabled");
	obs_property_list_add_string(bref_x265, "Each (Strict)", "each");
	obs_property_list_add_string(bref_x265, "Middle (B-Pyramid)", "middle");
	obs_properties_add_int(props, "rc_lookahead", "Lookahead (Frames)", 0, 250, 1);
	obs_property_t *aq_x265 = obs_properties_add_list(props, "aq_mode", "AQ Mode", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(aq_x265, "0 - Disabled", 0);
	obs_property_list_add_int(aq_x265, "1 - Variance AQ", 1);
	obs_property_list_add_int(aq_x265, "2 - Auto-Variance AQ (Default)", 2);
	obs_property_list_add_int(aq_x265, "3 - Auto-Variance AQ (Dark Bias)", 3);
	obs_property_list_add_int(aq_x265, "4 - Auto-Variance AQ (Edge / Biased)", 4);
	add_hevc_scaling_properties(props);
        obs_properties_add_text(props, "ffmpeg_opts", obs_module_text("FFmpegOpts"), OBS_TEXT_DEFAULT);
	return props;
}

struct obs_encoder_info x265_encoder_info = {
	.id = "ffmpeg_x265",
	.type = OBS_ENCODER_VIDEO,
	.codec = "hevc",
	.caps = OBS_ENCODER_CAP_ROI,
	.get_name = x265_getname,
	.create = x265_create,
	.destroy = hbd_destroy,
	.encode = hbd_encode,
	.get_defaults = x265_defaults,
	.get_properties = x265_properties,
	.get_extra_data = hbd_extra_data,
	.get_video_info = hbd_video_info,
};

