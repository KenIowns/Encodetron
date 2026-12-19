#include <libavutil/hwcontext.h>
/******************************************************************************
    Copyright (C) 2023 by Lain Bailey <lain@obsproject.com>

    This program is free software: you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation, either version 2 of the License, or
    (at your option) any later version.

    This program is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with this program.  If not, see <http://www.gnu.org/licenses/>.
******************************************************************************/

#include "obs-ffmpeg-video-encoders.h"

#define do_log(level, format, ...) \
	blog(level, "[AV1 encoder: '%s'] " format, obs_encoder_get_name(enc->ffve.encoder), ##__VA_ARGS__)

#define error(format, ...) do_log(LOG_ERROR, format, ##__VA_ARGS__)
#define warn(format, ...) do_log(LOG_WARNING, format, ##__VA_ARGS__)
#define info(format, ...) do_log(LOG_INFO, format, ##__VA_ARGS__)
#define debug(format, ...) do_log(LOG_DEBUG, format, ##__VA_ARGS__)

enum av1_encoder_type {
	AV1_ENCODER_TYPE_AOM,
	AV1_ENCODER_TYPE_SVT,
};

struct av1_encoder {
	struct ffmpeg_video_encoder ffve;
	enum av1_encoder_type type;

	DARRAY(uint8_t) header;
};

static const char *aom_av1_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "AOM AV1";
}

static const char *svt_av1_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "SVT-AV1 (8/10/12-Bit)";
}

static void av1_video_info(void *data, struct video_scale_info *info)
{
	struct av1_encoder *enc = data;
	obs_data_t *settings = enc ? obs_encoder_get_settings(enc->ffve.encoder) : NULL;
	int enc_bd = settings ? (int)obs_data_get_int(settings, "encodetron_bitdepth") : 10;
	if (settings)
		obs_data_release(settings);
	if (enc_bd <= 0)
		enc_bd = 10;

	bool is_444 = (info->format == VIDEO_FORMAT_I444 || info->format == VIDEO_FORMAT_I412 || info->format == VIDEO_FORMAT_P416);
	bool is_422 = (info->format == VIDEO_FORMAT_I422 || info->format == VIDEO_FORMAT_I210 || info->format == VIDEO_FORMAT_P216 || info->format == VIDEO_FORMAT_P210 || info->format == VIDEO_FORMAT_I216);

	if (enc_bd >= 10) {
		if (is_444)
			info->format = VIDEO_FORMAT_I412;
		else if (is_422)
			info->format = VIDEO_FORMAT_I210;
		else
			info->format = VIDEO_FORMAT_I010;
	} else {
		if (is_444)
			info->format = VIDEO_FORMAT_I444;
		else if (is_422)
			info->format = VIDEO_FORMAT_I422;
		else
			info->format = VIDEO_FORMAT_I420;
	}
}

static bool av1_update(struct av1_encoder *enc, obs_data_t *settings)
{
	const char *rc = obs_data_get_string(settings, "rate_control");
	int bitrate = (int)obs_data_get_int(settings, "bitrate");
	int cqp = (int)obs_data_get_int(settings, "cqp");
	int keyint_sec = (int)obs_data_get_int(settings, "keyint_sec");
	int preset = (int)obs_data_get_int(settings, "preset");
	AVDictionary *svtav1_opts = NULL;

	video_t *video = obs_encoder_video(enc->ffve.encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	struct video_scale_info info;

	info.format = voi->format;
	info.colorspace = voi->colorspace;
	info.range = voi->range;

	enc->ffve.context->thread_count = 0;

	av1_video_info(enc, &info);

	if (enc->type == AV1_ENCODER_TYPE_SVT) {
		if (preset < 0) preset = 0;
		if (preset > 12) preset = 12;
		if (info.format != VIDEO_FORMAT_I010)
			info.format = VIDEO_FORMAT_I420;
		av_opt_set_int(enc->ffve.context->priv_data, "preset", preset, 0);
	} else if (enc->type == AV1_ENCODER_TYPE_AOM) {
		int aom_preset = preset;
		if (aom_preset < 0) aom_preset = 6;
		if (aom_preset > 8) aom_preset = 8;
		av_opt_set_int(enc->ffve.context->priv_data, "cpu-used", aom_preset, 0);
		av_opt_set(enc->ffve.context->priv_data, "usage", "realtime", 0);
		av_opt_set_int(enc->ffve.context->priv_data, "tile-columns", 2, 0);
		av_opt_set_int(enc->ffve.context->priv_data, "tile-rows", 2, 0);
		av_opt_set_int(enc->ffve.context->priv_data, "row-mt", 1, 0);
	}

	if (astrcmpi(rc, "cqp") == 0) {
		bitrate = 0;
		if (cqp < 1) cqp = 28;
		if (cqp > 63) cqp = 63;
		av_opt_set_int(enc->ffve.context->priv_data, "crf", cqp, 0);
		if (enc->type == AV1_ENCODER_TYPE_SVT)
			av_opt_set(enc->ffve.context->priv_data, "svtav1-params", "rc=0:aq-mode=2", 0);
	} else if (astrcmpi(rc, "vbr") != 0) {
		const int64_t rate = bitrate * INT64_C(1000);
		cqp = 0;
		if (enc->type == AV1_ENCODER_TYPE_SVT) {
			av_opt_set(enc->ffve.context->priv_data, "svtav1-params", "rc=1:aq-mode=2", 0);
		} else {
			enc->ffve.context->rc_min_rate = rate;
			enc->ffve.context->rc_max_rate = rate;
		}
	} else if (enc->type == AV1_ENCODER_TYPE_SVT) {
		av_opt_set(enc->ffve.context->priv_data, "svtav1-params", "rc=1:aq-mode=2", 0);
	}

	int bf_av1 = (int)obs_data_get_int(settings, "bf");
	int refs_av1 = (int)obs_data_get_int(settings, "refs");
	if (refs_av1 > 0) enc->ffve.context->refs = refs_av1;
	int la_av1 = (int)obs_data_get_int(settings, "rc_lookahead");
        int aq_av1 = (int)obs_data_get_int(settings, "aq_mode");
        const char *bref_av1 = obs_data_get_string(settings, "b_ref_mode");
        if (enc->type == AV1_ENCODER_TYPE_SVT) {
                char svt_p[128];
                int h_lvl = (bref_av1 && astrcmpi(bref_av1, "disabled") == 0) ? 1 : 4;
                snprintf(svt_p, sizeof(svt_p), "rc=1:aq-mode=%d:hierarchical-levels=%d:lookahead=%d", aq_av1, h_lvl, la_av1);
                av_opt_set(enc->ffve.context->priv_data, "svtav1-params", svt_p, 0);
        } else {
                av_opt_set_int(enc->ffve.context->priv_data, "aq-mode", aq_av1, 0);
                if (bref_av1 && astrcmpi(bref_av1, "disabled") == 0)
                        av_opt_set_int(enc->ffve.context->priv_data, "arnr-maxframes", 0, 0);
        }
	if (bf_av1 >= 0) enc->ffve.context->max_b_frames = bf_av1;
	if (la_av1 > 0) {
		if (enc->type == AV1_ENCODER_TYPE_SVT)
			av_opt_set_int(enc->ffve.context->priv_data, "lookahead", la_av1, 0);
		else
			av_opt_set_int(enc->ffve.context->priv_data, "lag-in-frames", la_av1, 0);
	}
	const char *ffmpeg_opts = obs_data_get_string(settings, "ffmpeg_opts");
	ffmpeg_video_encoder_update(&enc->ffve, bitrate, keyint_sec, voi, &info, ffmpeg_opts);
	if (bitrate > 0)
		enc->ffve.context->rc_buffer_size = (keyint_sec > 0) ? (bitrate * 1000 * keyint_sec) : (bitrate * 1000);
	int enc_bd = (int)obs_data_get_int(settings, "encodetron_bitdepth");
	if (enc->type == AV1_ENCODER_TYPE_SVT) {
		if (enc_bd >= 10)
			enc->ffve.context->pix_fmt = AV_PIX_FMT_YUV420P10LE;
		else if (enc_bd == 8)
			enc->ffve.context->pix_fmt = AV_PIX_FMT_YUV420P;
	}
	if (enc->type == AV1_ENCODER_TYPE_AOM && enc_bd >= 12) {
		if (voi->format == VIDEO_FORMAT_P416 || voi->format == VIDEO_FORMAT_I416 || voi->format == VIDEO_FORMAT_P410 || voi->format == VIDEO_FORMAT_I412)
			enc->ffve.context->pix_fmt = AV_PIX_FMT_YUV444P12LE;
		else if (voi->format == VIDEO_FORMAT_P216 || voi->format == VIDEO_FORMAT_I216 || voi->format == VIDEO_FORMAT_P210 || voi->format == VIDEO_FORMAT_I210)
			enc->ffve.context->pix_fmt = AV_PIX_FMT_YUV422P12LE;
		else
			enc->ffve.context->pix_fmt = AV_PIX_FMT_YUV420P12LE;
	}
	av_dict_free(&svtav1_opts);

	info("settings:\n"
	     "\tencoder:      %s\n"
	     "\trate_control: %s\n"
	     "\tbitrate:      %d\n"
	     "\tcqp:          %d\n"
	     "\tkeyint:       %d\n"
	     "\tpreset:       %d\n"
	     "\twidth:        %d\n"
	     "\theight:       %d\n"
	     "\tffmpeg opts:  %s\n",
	     enc->ffve.enc_name, rc, bitrate, cqp, enc->ffve.context->gop_size, preset, enc->ffve.context->width,
	     enc->ffve.height, ffmpeg_opts);

	if (enc->type == AV1_ENCODER_TYPE_SVT) {
		enc->ffve.context->rc_min_rate = 0;
		enc->ffve.context->rc_max_rate = 0;
		enc->ffve.context->rc_buffer_size = 0;
		if (enc->ffve.context->color_primaries == AVCOL_PRI_UNSPECIFIED)
			enc->ffve.context->color_primaries = AVCOL_PRI_BT709;
		if (enc->ffve.context->color_trc == AVCOL_TRC_UNSPECIFIED)
			enc->ffve.context->color_trc = AVCOL_TRC_BT709;
		if (enc->ffve.context->colorspace == AVCOL_SPC_UNSPECIFIED)
			enc->ffve.context->colorspace = AVCOL_SPC_BT709;
	}
	enc->ffve.context->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
	if (enc->type == AV1_ENCODER_TYPE_SVT) {
		enc->ffve.context->rc_min_rate = 0;
		enc->ffve.context->rc_max_rate = 0;
		enc->ffve.context->rc_buffer_size = 0;
	}
	return ffmpeg_video_encoder_init_codec(&enc->ffve);
}

static void av1_destroy(void *data)
{
	struct av1_encoder *enc = data;

	ffmpeg_video_encoder_free(&enc->ffve);
	da_free(enc->header);
	bfree(enc);
}

static void on_first_packet(void *data, AVPacket *pkt, struct darray *da)
{
	struct av1_encoder *enc = data;

	if (enc->type == AV1_ENCODER_TYPE_SVT) {
		da_copy_array(enc->header, enc->ffve.context->extradata, enc->ffve.context->extradata_size);
	} else {
		for (int i = 0; i < pkt->side_data_elems; i++) {
			AVPacketSideData *side_data = pkt->side_data + i;
			if (side_data->type == AV_PKT_DATA_NEW_EXTRADATA) {
				da_copy_array(enc->header, side_data->data, side_data->size);
				break;
			}
		}
	}

	darray_copy_array(1, da, pkt->data, pkt->size);
}

static void *av1_create_internal(obs_data_t *settings, obs_encoder_t *encoder, const char *enc_lib,
				 const char *enc_name)
{
	video_t *video = obs_encoder_video(encoder);
	const struct video_output_info *voi = video_output_get_info(video);

	if (voi->format != VIDEO_FORMAT_P010 && voi->format != VIDEO_FORMAT_I010 &&
		voi->format != VIDEO_FORMAT_P416 && voi->format != VIDEO_FORMAT_P216 && voi->format != VIDEO_FORMAT_P016 && voi->format != VIDEO_FORMAT_P210 && voi->format != VIDEO_FORMAT_P410 && voi->format != VIDEO_FORMAT_I016 && voi->format != VIDEO_FORMAT_I216 && voi->format != VIDEO_FORMAT_I416 &&
		voi->format != VIDEO_FORMAT_I412) {
		/* if (voi->colorspace == VIDEO_CS_2100_PQ || voi->colorspace == VIDEO_CS_2100_HLG) {
			const char *const text = obs_module_text("AV1.8bitUnsupportedHdr");
			obs_encoder_set_last_error(encoder, text);
			blog(LOG_ERROR, "[AV1 encoder] %s", text);
			return NULL;
		} */
		}

	struct av1_encoder *enc = bzalloc(sizeof(*enc));

	if (strcmp(enc_lib, "libsvtav1") == 0)
		enc->type = AV1_ENCODER_TYPE_SVT;
	else if (strcmp(enc_lib, "libaom-av1") == 0)
		enc->type = AV1_ENCODER_TYPE_AOM;

	if (!ffmpeg_video_encoder_init(&enc->ffve, enc, encoder, enc_lib, NULL, enc_name, NULL, on_first_packet))
		goto fail;
	if (!av1_update(enc, settings))
		goto fail;

	return enc;

fail:
	av1_destroy(enc);
	return NULL;
}

static void *svt_av1_create(obs_data_t *settings, obs_encoder_t *encoder)
{
	int enc_bd = (int)obs_data_get_int(settings, "encodetron_bitdepth");
	if (enc_bd >= 12 && avcodec_find_encoder_by_name("libaom-av1")) {
		return av1_create_internal(settings, encoder, "libaom-av1", "SVT-AV1 (12-Bit)");
	}
	return av1_create_internal(settings, encoder, "libsvtav1", "SVT-AV1");
}

static void *aom_av1_create(obs_data_t *settings, obs_encoder_t *encoder)
{
	return av1_create_internal(settings, encoder, "libaom-av1", "AOM AV1");
}

static bool av1_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet, bool *received_packet)
{
	struct av1_encoder *enc = data;
	return ffmpeg_video_encode(&enc->ffve, frame, packet, received_packet);
}

void av1_defaults(obs_data_t *settings)
{
	obs_data_set_default_string(settings, "rate_control", "CBR");
	obs_data_set_default_int(settings, "bitrate", 6000);
	obs_data_set_default_int(settings, "cqp", 50);
	obs_data_set_default_int(settings, "crf", 35);
	obs_data_set_default_int(settings, "preset", 8);
	obs_data_set_default_int(settings, "keyint_sec", 0);
	obs_data_set_default_int(settings, "refs", 3);
	obs_data_set_default_int(settings, "bf", 2);
	obs_data_set_default_string(settings, "b_ref_mode", "middle");
	obs_data_set_default_int(settings, "rc_lookahead", 8);
	obs_data_set_default_int(settings, "aq_mode", 1);
}

static obs_properties_t *av1_properties(enum av1_encoder_type type)
{
	obs_properties_t *props = obs_properties_create();
	obs_property_t *p = obs_properties_add_list(props, "rate_control", obs_module_text("RateControl"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(p, "CBR", "CBR");
	obs_property_list_add_string(p, "CQP", "CQP");
	obs_property_list_add_string(p, "CRF", "CRF");
	obs_properties_add_int(props, "bitrate", obs_module_text("Bitrate"), 1, 300000, 1);
	obs_properties_add_int(props, "cqp", "CQP", 1, 63, 1);
	obs_properties_add_int(props, "crf", "CRF", 1, 63, 1);
	obs_properties_add_int(props, "keyint_sec", obs_module_text("KeyframeIntervalSec"), 0, 10, 1);
	p = obs_properties_add_list(props, "preset", obs_module_text("Preset"), OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	if (type == AV1_ENCODER_TYPE_SVT) {
		for (int i = 13; i >= 0; i--) {
			char buf[16];
			snprintf(buf, sizeof(buf), "%d", i);
			obs_property_list_add_int(p, buf, i);
		}
	} else {
		for (int i = 8; i >= 0; i--) {
			char buf[16];
			snprintf(buf, sizeof(buf), "%d", i);
			obs_property_list_add_int(p, buf, i);
		}
	}
	obs_properties_add_int(props, "refs", "P-Frames (Ref)", 1, 7, 1);
	obs_properties_add_int(props, "bf", "Max B-Frames", 0, 16, 1);
	obs_property_t *bref_av1 = obs_properties_add_list(props, "b_ref_mode", "B-Frames as Reference", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(bref_av1, "Disabled", "disabled");
	obs_property_list_add_string(bref_av1, "Each (Every B-Frame as Reference)", "each");
	obs_property_list_add_string(bref_av1, "Middle (B-Pyramid)", "middle");
	obs_properties_add_int(props, "rc_lookahead", "Lookahead (Frames)", 0, 120, 1);
	obs_property_t *aq_av1 = obs_properties_add_list(props, "aq_mode", "AQ Mode", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(aq_av1, "0 - Disabled", 0);
	obs_property_list_add_int(aq_av1, "1 - Variance AQ (Default)", 1);
	obs_property_list_add_int(aq_av1, "2 - Complexity / Adaptive AQ", 2);
	obs_property_list_add_int(aq_av1, "3 - Cyclic Refresh AQ", 3);
	obs_properties_add_text(props, "ffmpeg_opts", obs_module_text("FFmpegOpts"), OBS_TEXT_DEFAULT);
	return props;
}

obs_properties_t *aom_av1_properties(void *unused)
{
	UNUSED_PARAMETER(unused);
	return av1_properties(AV1_ENCODER_TYPE_AOM);
}

obs_properties_t *svt_av1_properties(void *unused)
{
	UNUSED_PARAMETER(unused);
	return av1_properties(AV1_ENCODER_TYPE_SVT);
}

static bool av1_extra_data(void *data, uint8_t **extra_data, size_t *size)
{
	struct av1_encoder *enc = data;

	*extra_data = enc->header.array;
	*size = enc->header.num;
	return true;
}

struct obs_encoder_info svt_av1_encoder_info = {
	.id = "ffmpeg_svt_av1",
	.type = OBS_ENCODER_VIDEO,
	.codec = "av1",
	.caps = OBS_ENCODER_CAP_ROI,
	.get_name = svt_av1_getname,
	.create = svt_av1_create,
	.destroy = av1_destroy,
	.encode = av1_encode,
	.get_defaults = av1_defaults,
	.get_properties = svt_av1_properties,
	.get_extra_data = av1_extra_data,
	.get_video_info = av1_video_info,
};

struct obs_encoder_info aom_av1_encoder_info = {
	.id = "ffmpeg_aom_av1",
	.type = OBS_ENCODER_VIDEO,
	.codec = "av1",
	.caps = OBS_ENCODER_CAP_ROI,
	.get_name = aom_av1_getname,
	.create = aom_av1_create,
	.destroy = av1_destroy,
	.encode = av1_encode,
	.get_defaults = av1_defaults,
	.get_properties = aom_av1_properties,
	.get_extra_data = av1_extra_data,
	.get_video_info = av1_video_info,
};


