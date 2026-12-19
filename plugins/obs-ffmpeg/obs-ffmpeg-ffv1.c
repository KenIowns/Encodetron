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
/* Encodetron FFV1 Lossless Encoder (8/10/12/14/16-Bit)                      */

struct ffv1_encoder {
	struct ffmpeg_video_encoder ffve;
};

static enum AVPixelFormat pick_ffv1_pix_fmt(enum video_format fmt, int bd)
{
	bool is_444 = (fmt == VIDEO_FORMAT_I444 || fmt == VIDEO_FORMAT_I412 || fmt == VIDEO_FORMAT_P416);
	bool is_422 = (fmt == VIDEO_FORMAT_I422 || fmt == VIDEO_FORMAT_I210 || fmt == VIDEO_FORMAT_P216 || fmt == VIDEO_FORMAT_P210 || fmt == VIDEO_FORMAT_I216);

	if (bd >= 16)
		return is_444 ? AV_PIX_FMT_YUV444P16LE : (is_422 ? AV_PIX_FMT_YUV422P16LE : AV_PIX_FMT_YUV420P16LE);
	if (bd >= 14)
		return is_444 ? AV_PIX_FMT_YUV444P14LE : (is_422 ? AV_PIX_FMT_YUV422P14LE : AV_PIX_FMT_YUV420P14LE);
	if (bd >= 12)
		return is_444 ? AV_PIX_FMT_YUV444P12LE : (is_422 ? AV_PIX_FMT_YUV422P12LE : AV_PIX_FMT_YUV420P12LE);
	if (bd >= 10)
		return is_444 ? AV_PIX_FMT_YUV444P10LE : (is_422 ? AV_PIX_FMT_YUV422P10LE : AV_PIX_FMT_YUV420P10LE);
	return is_444 ? AV_PIX_FMT_YUV444P : (is_422 ? AV_PIX_FMT_YUV422P : AV_PIX_FMT_YUV420P);
}

static void ffv1_video_info(void *data, struct video_scale_info *info)
{
	UNUSED_PARAMETER(data);
	switch (info->format) {
	case VIDEO_FORMAT_I016:
	case VIDEO_FORMAT_I216:
	case VIDEO_FORMAT_I416:
	case VIDEO_FORMAT_P416:
	case VIDEO_FORMAT_I412:
	case VIDEO_FORMAT_I444:
		break;
	case VIDEO_FORMAT_P210:
	case VIDEO_FORMAT_P410:
	case VIDEO_FORMAT_P016:
	case VIDEO_FORMAT_P216:
	case VIDEO_FORMAT_I210:
	case VIDEO_FORMAT_I422:
		break;
	case VIDEO_FORMAT_P010:
	case VIDEO_FORMAT_I010:
	case VIDEO_FORMAT_I420:
		break;
	default:
		info->format = VIDEO_FORMAT_I420;
		break;
	}
}

static void ffv1_destroy(void *data)
{
	struct ffv1_encoder *enc = data;
	ffmpeg_video_encoder_free(&enc->ffve);
	bfree(enc);
}

static void *ffv1_create(obs_data_t *settings, obs_encoder_t *encoder)
{
	struct ffv1_encoder *enc = bzalloc(sizeof(*enc));
	if (!ffmpeg_video_encoder_init(&enc->ffve, enc, encoder, "ffv1", NULL, "FFV1", NULL, NULL)) {
		ffv1_destroy(enc);
		return NULL;
	}

	int keyint_sec = (int)obs_data_get_int(settings, "keyint_sec");
	int enc_bd = (int)obs_data_get_int(settings, "encodetron_bitdepth");

	video_t *video = obs_encoder_video(encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	struct video_scale_info info;
	info.format = voi->format;
	info.colorspace = voi->colorspace;
	info.range = voi->range;
	ffv1_video_info(enc, &info);

	int bd = enc_bd;
	if (bd == 0) {
		if (voi->format == VIDEO_FORMAT_P416 || voi->format == VIDEO_FORMAT_P216 || voi->format == VIDEO_FORMAT_P016 || voi->format == VIDEO_FORMAT_P210 || voi->format == VIDEO_FORMAT_P410 || voi->format == VIDEO_FORMAT_I016 || voi->format == VIDEO_FORMAT_I216 || voi->format == VIDEO_FORMAT_I416)
			bd = 16;
		else if (voi->format == VIDEO_FORMAT_I412)
			bd = 12;
		else if (voi->format == VIDEO_FORMAT_P010 || voi->format == VIDEO_FORMAT_I010 || voi->format == VIDEO_FORMAT_I210)
			bd = 10;
		else
			bd = 8;
	}

	enc->ffve.context->thread_count = 0;
	av_opt_set_int(enc->ffve.context->priv_data, "level", 3, 0);
	av_opt_set_int(enc->ffve.context->priv_data, "slicecrc", 1, 0);

	const char *ffmpeg_opts = obs_data_get_string(settings, "ffmpeg_opts");
	ffmpeg_video_encoder_update(&enc->ffve, 0, keyint_sec, voi, &info, ffmpeg_opts);
	enc->ffve.context->pix_fmt = pick_ffv1_pix_fmt(voi->format, bd);

	if (!ffmpeg_video_encoder_init_codec(&enc->ffve)) {
		ffv1_destroy(enc);
		return NULL;
	}
	return enc;
}

static bool ffv1_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet, bool *received_packet)
{
	struct ffv1_encoder *enc = data;
	return ffmpeg_video_encode(&enc->ffve, frame, packet, received_packet);
}

static bool ffv1_extra_data(void *data, uint8_t **extra_data, size_t *size)
{
	struct ffv1_encoder *enc = data;
	if (enc->ffve.context && enc->ffve.context->extradata && enc->ffve.context->extradata_size > 0) {
		*extra_data = enc->ffve.context->extradata;
		*size = enc->ffve.context->extradata_size;
		return true;
	}
	return false;
}

static const char *ffv1_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "FFV1 Lossless (8/10/12/14/16-Bit)";
}

static void ffv1_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "keyint_sec", 1);
}

static obs_properties_t *ffv1_properties(void *unused)
{
	UNUSED_PARAMETER(unused);
	obs_properties_t *props = obs_properties_create();
	obs_properties_add_int(props, "keyint_sec", obs_module_text("KeyframeIntervalSec"), 0, 10, 1);
	obs_properties_add_text(props, "ffmpeg_opts", obs_module_text("FFmpegOpts"), OBS_TEXT_DEFAULT);
	return props;
}

struct obs_encoder_info ffv1_encoder_info = {
	.id = "ffmpeg_ffv1",
	.type = OBS_ENCODER_VIDEO,
	.codec = "ffv1",
	.get_name = ffv1_getname,
	.create = ffv1_create,
	.destroy = ffv1_destroy,
	.encode = ffv1_encode,
	.get_defaults = ffv1_defaults,
	.get_properties = ffv1_properties,
	.get_extra_data = ffv1_extra_data,
	.get_video_info = ffv1_video_info,
};
