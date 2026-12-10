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
/* Encodetron Apple ProRes (prores_ks) & Vulkan Video Hardware Encoders      */

struct prores_encoder {
	struct ffmpeg_video_encoder ffve;
};

static const char *prores_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "Apple ProRes (prores_ks 10/12-Bit 422 / 4444)";
}

static void prores_video_info(void *data, struct video_scale_info *info)
{
	UNUSED_PARAMETER(data);
	switch (info->format) {
	case VIDEO_FORMAT_I444:
	case VIDEO_FORMAT_I412:
	case VIDEO_FORMAT_P416:
		info->format = VIDEO_FORMAT_I412;
		break;
	default:
		info->format = VIDEO_FORMAT_I210;
		break;
	}
}

static void prores_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "profile", 3);
	obs_data_set_default_int(settings, "encodetron_bitdepth", 0);
	obs_data_set_default_int(settings, "keyint_sec", 1);
}

static obs_properties_t *prores_properties(void *unused)
{
	UNUSED_PARAMETER(unused);
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_list(props, "profile", "ProRes Profile",
	                                            OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(p, "ProRes 422 Proxy (0)", 0);
	obs_property_list_add_int(p, "ProRes 422 LT (1)", 1);
	obs_property_list_add_int(p, "ProRes 422 Standard (2)", 2);
	obs_property_list_add_int(p, "ProRes 422 HQ (3)", 3);
	obs_property_list_add_int(p, "ProRes 4444 (4)", 4);
	obs_property_list_add_int(p, "ProRes 4444 XQ (5)", 5);
	obs_properties_add_int(props, "keyint_sec", obs_module_text("KeyframeIntervalSec"), 0, 10, 1);
	obs_properties_add_text(props, "ffmpeg_opts", obs_module_text("FFmpegOpts"), OBS_TEXT_DEFAULT);
	return props;
}

static void prores_destroy(void *data)
{
	struct prores_encoder *enc = data;
	ffmpeg_video_encoder_free(&enc->ffve);
	bfree(enc);
}

static void *prores_create(obs_data_t *settings, obs_encoder_t *encoder)
{
	struct prores_encoder *enc = bzalloc(sizeof(*enc));
	if (!ffmpeg_video_encoder_init(&enc->ffve, enc, encoder, "prores_ks", NULL, "Apple ProRes", NULL, NULL)) {
		prores_destroy(enc);
		return NULL;
	}

	int profile = (int)obs_data_get_int(settings, "profile");
	if (profile < 0) profile = 0;
	if (profile > 5) profile = 5;
	int enc_bd = (int)obs_data_get_int(settings, "encodetron_bitdepth");
	int keyint_sec = (int)obs_data_get_int(settings, "keyint_sec");

	video_t *video = obs_encoder_video(encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	struct video_scale_info info;
	info.format = (profile >= 4) ? VIDEO_FORMAT_I412 : VIDEO_FORMAT_I210;
	info.colorspace = voi->colorspace;
	info.range = voi->range;

	enc->ffve.context->thread_count = 0;
	enc->ffve.context->profile = profile;
	av_opt_set_int(enc->ffve.context->priv_data, "profile", profile, 0);
	av_opt_set(enc->ffve.context->priv_data, "vendor", "apl0", 0);

	const char *ffmpeg_opts = obs_data_get_string(settings, "ffmpeg_opts");
	ffmpeg_video_encoder_update(&enc->ffve, 0, keyint_sec, voi, &info, ffmpeg_opts);
	bool want_12bit = (enc_bd >= 12) || (enc_bd == 0 && (voi->format == VIDEO_FORMAT_P416 || voi->format == VIDEO_FORMAT_P216 || voi->format == VIDEO_FORMAT_I412));
	if (want_12bit) {
		enc->ffve.context->pix_fmt = (profile >= 4) ? AV_PIX_FMT_YUV444P12LE : AV_PIX_FMT_YUV422P12LE;
	} else {
		enc->ffve.context->pix_fmt = (profile >= 4) ? AV_PIX_FMT_YUV444P10LE : AV_PIX_FMT_YUV422P10LE;
	}
	enc->ffve.context->bit_rate = 0;
	enc->ffve.context->rc_max_rate = 0;
	enc->ffve.context->rc_buffer_size = 0;
	enc->ffve.context->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;

	if (!ffmpeg_video_encoder_init_codec(&enc->ffve)) {
		enc->ffve.context->pix_fmt = (profile >= 4) ? AV_PIX_FMT_YUV444P10LE : AV_PIX_FMT_YUV422P10LE;
		if (!ffmpeg_video_encoder_init_codec(&enc->ffve)) {
			prores_destroy(enc);
			return NULL;
		}
	}
	return enc;
}

static bool prores_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet, bool *received_packet)
{
	struct prores_encoder *enc = data;
	return ffmpeg_video_encode(&enc->ffve, frame, packet, received_packet);
}

static bool prores_extra_data(void *data, uint8_t **extra_data, size_t *size)
{
	struct prores_encoder *enc = data;
	*extra_data = enc->ffve.context->extradata;
	*size = enc->ffve.context->extradata_size;
	return *size > 0;
}

struct obs_encoder_info prores_encoder_info = {
	.id = "ffmpeg_prores",
	.type = OBS_ENCODER_VIDEO,
	.codec = "prores",
	.get_name = prores_getname,
	.create = prores_create,
	.destroy = prores_destroy,
	.encode = prores_encode,
	.get_defaults = prores_defaults,
	.get_properties = prores_properties,
	.get_extra_data = prores_extra_data,
	.get_video_info = prores_video_info,
};


