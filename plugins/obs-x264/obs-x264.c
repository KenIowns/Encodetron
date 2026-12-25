extern int encodetron_get_vfr_mode(void);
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

#include <stdio.h>
#include <string.h>
#include <util/bmem.h>
#include <util/dstr.h>
#include <util/darray.h>
#include <util/platform.h>
#include <obs-module.h>
#include <opts-parser.h>

#ifndef _STDINT_H_INCLUDED
#define _STDINT_H_INCLUDED
#endif

#include <x264.h>

#define do_log_enc(level, encoder, format, ...) \
	blog(level, "[x264 encoder: '%s'] " format, obs_encoder_get_name(encoder), ##__VA_ARGS__)
#define do_log(level, format, ...) do_log_enc(level, obsx264->encoder, format, ##__VA_ARGS__)

#define warn(format, ...) do_log(LOG_WARNING, format, ##__VA_ARGS__)
#define warn_enc(encoder, format, ...) do_log_enc(LOG_WARNING, encoder, format, ##__VA_ARGS__)
#define info(format, ...) do_log(LOG_INFO, format, ##__VA_ARGS__)
#define debug(format, ...) do_log(LOG_DEBUG, format, ##__VA_ARGS__)

//#define ENABLE_VFR

/* ------------------------------------------------------------------------- */

struct obs_x264 {
	obs_encoder_t *encoder;

	x264_param_t params;
	x264_t *context;

	DARRAY(uint8_t) packet_data;

	uint8_t *extra_data;
	uint8_t *sei;

	size_t extra_data_size;
	size_t sei_size;

	os_performance_token_t *performance_token;

	uint32_t roi_increment;
	float *quant_offsets;
	uint16_t *plane10_buf;
	size_t plane10_cap;
};

/* ------------------------------------------------------------------------- */

static const char *obs_x264_getname(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "x264";
}

static void clear_data(struct obs_x264 *obsx264)
{
	if (obsx264->context) {
		x264_encoder_close(obsx264->context);
		bfree(obsx264->sei);
		bfree(obsx264->extra_data);
		bfree(obsx264->quant_offsets);
		bfree(obsx264->plane10_buf);
		obsx264->plane10_buf = NULL;
		obsx264->plane10_cap = 0;

		obsx264->context = NULL;
		obsx264->sei = NULL;
		obsx264->extra_data = NULL;
	}
}

static void obs_x264_destroy(void *data)
{
	struct obs_x264 *obsx264 = data;

	if (obsx264) {
		os_end_high_performance(obsx264->performance_token);
		clear_data(obsx264);
		da_free(obsx264->packet_data);
		bfree(obsx264);
	}
}

static void obs_x264_defaults(obs_data_t *settings)
{
	obs_data_set_default_int(settings, "bitrate", 5872);
	obs_data_set_default_bool(settings, "use_bufsize", false);
	obs_data_set_default_int(settings, "buffer_size", 5872);
	obs_data_set_default_int(settings, "keyint_sec", 0);
	obs_data_set_default_int(settings, "crf", 23);
	obs_data_set_default_int(settings, "luma_qp_offset", 0);
	obs_data_set_default_int(settings, "chroma_qp_offset", 0);
#ifdef ENABLE_VFR
	obs_data_set_default_bool(settings, "vfr", false);
#endif
	obs_data_set_default_string(settings, "rate_control", "CBR");

	obs_data_set_default_string(settings, "preset", "veryfast");
	obs_data_set_default_int(settings, "refs", 3);
	obs_data_set_default_int(settings, "bf", 2);
	obs_data_set_default_string(settings, "b_ref_mode", "normal");
	obs_data_set_default_int(settings, "rc_lookahead", 40);
	obs_data_set_default_int(settings, "sync_lookahead", 0);
	obs_data_set_default_int(settings, "aq_mode", 1);
	obs_data_set_default_string(settings, "profile", "high");
	obs_data_set_default_string(settings, "tune", "");
	obs_data_set_default_string(settings, "cqm_matrix", "optimized");
	obs_data_set_default_string(settings, "cqm_file", "");
	obs_data_set_default_string(settings, "cqm_export_path", "");
	obs_data_set_default_string(settings, "cqm_man_light_i4",
				    "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
	obs_data_set_default_string(settings, "cqm_man_light_p4",
				    "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
	obs_data_set_default_string(
		settings, "cqm_man_light_i8",
		"16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
	obs_data_set_default_string(
		settings, "cqm_man_light_p8",
		"16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
	obs_data_set_default_string(settings, "cqm_man_color_i4",
				    "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
	obs_data_set_default_string(settings, "cqm_man_color_p4",
				    "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
	obs_data_set_default_string(
		settings, "cqm_man_color_i8",
		"16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
	obs_data_set_default_string(
		settings, "cqm_man_color_p8",
		"16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
	obs_data_set_default_int(settings, "cqm_flat_val_4x4", 16);
	obs_data_set_default_int(settings, "cqm_flat_val_8x8", 64);
	obs_data_set_default_int(settings, "cqm_light_i4", 16);
	obs_data_set_default_int(settings, "cqm_light_p4", 16);
	obs_data_set_default_int(settings, "cqm_light_i8", 64);
	obs_data_set_default_int(settings, "cqm_light_p8", 64);
	obs_data_set_default_int(settings, "cqm_color_i4", 16);
	obs_data_set_default_int(settings, "cqm_color_p4", 16);
	obs_data_set_default_int(settings, "cqm_color_i8", 64);
	obs_data_set_default_int(settings, "cqm_color_p8", 64);
	obs_data_set_default_string(settings, "x264opts", "");
	obs_data_set_default_bool(settings, "repeat_headers", false);
}

static inline void add_strings(obs_property_t *list, const char *const *strings)
{
	while (*strings) {
		obs_property_list_add_string(list, *strings, *strings);
		strings++;
	}
}

#define TEXT_RATE_CONTROL obs_module_text("RateControl")
#define TEXT_BITRATE obs_module_text("Bitrate")
#define TEXT_CUSTOM_BUF obs_module_text("CustomBufsize")
#define TEXT_BUF_SIZE obs_module_text("BufferSize")
#define TEXT_VFR obs_module_text("VFR")
#define TEXT_CRF obs_module_text("CRF")
#define TEXT_KEYINT_SEC obs_module_text("KeyframeIntervalSec")
#define TEXT_PRESET obs_module_text("CPUPreset")
#define TEXT_PROFILE obs_module_text("Profile")
#define TEXT_TUNE obs_module_text("Tune")
#define TEXT_NONE obs_module_text("None")
#define TEXT_X264_OPTS obs_module_text("EncoderOptions")

static bool use_bufsize_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
	bool use_bufsize = obs_data_get_bool(settings, "use_bufsize");
	const char *rc = obs_data_get_string(settings, "rate_control");
	bool rc_crf = astrcmpi(rc, "CRF") == 0;

	p = obs_properties_get(ppts, "buffer_size");
	obs_property_set_visible(p, use_bufsize && !rc_crf);
	return true;
}

static bool rate_control_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
	const char *rc = obs_data_get_string(settings, "rate_control");
	bool use_bufsize = obs_data_get_bool(settings, "use_bufsize");
	bool abr = astrcmpi(rc, "CBR") == 0 || astrcmpi(rc, "ABR") == 0;
	bool rc_crf = astrcmpi(rc, "CRF") == 0;

	p = obs_properties_get(ppts, "crf");
	obs_property_set_visible(p, !abr);

	p = obs_properties_get(ppts, "bitrate");
	obs_property_set_visible(p, !rc_crf);
	p = obs_properties_get(ppts, "use_bufsize");
	obs_property_set_visible(p, !rc_crf);
	p = obs_properties_get(ppts, "buffer_size");
	obs_property_set_visible(p, !rc_crf && use_bufsize);
	return true;
}

static obs_data_t *last_x264_settings = NULL;

static void parse_cqm_grid(const char *txt, uint8_t *dst, int count, uint8_t def_val)
{
	memset(dst, def_val, count);
	if (!txt || !*txt)
		return;
	const char *p = txt;
	int idx = 0;
	while (*p && idx < count) {
		while (*p && (*p < '0' || *p > '9') && *p != '-')
			p++;
		if (!*p)
			break;
		char *endp = NULL;
		long v = strtol(p, &endp, 10);
		if (endp == p) {
			p++;
			continue;
		}
		dst[idx++] = (uint8_t)(v < 1 ? 1 : (v > 255 ? 255 : v));
		p = endp;
	}
}

static void write_x264_mat(FILE *fp, const char *name, const uint8_t *m, int count, int cols)
{
	fprintf(fp, "%s =\n", name);
	for (int i = 0; i < count; i++)
		fprintf(fp, "%d%s", (int)m[i], (i + 1 < count) ? ((i + 1) % cols == 0 ? ",\n" : ", ") : "\n\n");
}

static void load_section_to_prop(const char *buf, const char *sec, const char *prop_name, obs_data_t *settings,
				 int count, int cols)
{
	const char *p = strstr(buf, sec);
	if (!p)
		return;
	p = strchr(p, '=');
	if (!p)
		return;
	p++;
	uint8_t vals[64];
	int idx = 0;
	while (*p && idx < count) {
		while (*p && (*p < '0' || *p > '9') && *p != '=' && *p != '[')
			p++;
		if (!*p || *p == '=' || *p == '[')
			break;
		char *endp = NULL;
		long v = strtol(p, &endp, 10);
		if (endp == p) {
			p++;
			continue;
		}
		vals[idx++] = (uint8_t)(v < 1 ? 1 : (v > 255 ? 255 : v));
		p = endp;
	}
	if (idx == count) {
		struct dstr out = {0};
		for (int i = 0; i < count; i++)
			dstr_catf(&out, "%d%s", (int)vals[i],
				  (i + 1 < count) ? ((i + 1) % cols == 0 ? ",\n" : ", ") : "");
		obs_data_set_string(settings, prop_name, out.array);
		dstr_free(&out);
	}
}

static bool cqm_file_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(ppts);
	UNUSED_PARAMETER(p);
	const char *cf = obs_data_get_string(settings, "cqm_file");
	if (!cf || !*cf)
		return false;
	FILE *fp = fopen(cf, "rb");
	if (!fp)
		return false;
	fseek(fp, 0, SEEK_END);
	long sz = ftell(fp);
	fseek(fp, 0, SEEK_SET);
	if (sz > 0 && sz < 262144) {
		char *buf = bzalloc(sz + 1);
		if (fread(buf, 1, sz, fp) == (size_t)sz) {
			load_section_to_prop(buf, "INTRA4X4_LUMA", "cqm_man_light_i4", settings, 16, 4);
			load_section_to_prop(buf, "INTER4X4_LUMA", "cqm_man_light_p4", settings, 16, 4);
			load_section_to_prop(buf, "INTRA4X4_CHROMAU", "cqm_man_color_i4", settings, 16, 4);
			load_section_to_prop(buf, "INTER4X4_CHROMAU", "cqm_man_color_p4", settings, 16, 4);
			load_section_to_prop(buf, "INTRA8X8_LUMA", "cqm_man_light_i8", settings, 64, 8);
			load_section_to_prop(buf, "INTER8X8_LUMA", "cqm_man_light_p8", settings, 64, 8);
			load_section_to_prop(buf, "INTRA8X8_CHROMAU", "cqm_man_color_i8", settings, 64, 8);
			load_section_to_prop(buf, "INTER8X8_CHROMAU", "cqm_man_color_p8", settings, 64, 8);
		}
		bfree(buf);
	}
	fclose(fp);
	return true;
}

static bool cqm_export_path_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
	UNUSED_PARAMETER(ppts);
	UNUSED_PARAMETER(p);
	const char *out_path = obs_data_get_string(settings, "cqm_export_path");
	if (!out_path || !*out_path)
		return false;

	uint8_t m4iy[16], m4py[16], m4ic[16], m4pc[16], m8iy[64], m8py[64], m8ic[64], m8pc[64];
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_i4"), m4iy, 16, 16);
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_p4"), m4py, 16, 16);
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_i4"), m4ic, 16, 16);
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_p4"), m4pc, 16, 16);
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_i8"), m8iy, 64, 16);
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_p8"), m8py, 64, 16);
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_i8"), m8ic, 64, 16);
	parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_p8"), m8pc, 64, 16);

	FILE *fp = fopen(out_path, "wb");
	if (fp) {
		write_x264_mat(fp, "INTRA4X4_LUMA", m4iy, 16, 4);
		write_x264_mat(fp, "INTRA4X4_CHROMAU", m4ic, 16, 4);
		write_x264_mat(fp, "INTRA4X4_CHROMAV", m4ic, 16, 4);
		write_x264_mat(fp, "INTER4X4_LUMA", m4py, 16, 4);
		write_x264_mat(fp, "INTER4X4_CHROMAU", m4pc, 16, 4);
		write_x264_mat(fp, "INTER4X4_CHROMAV", m4pc, 16, 4);
		write_x264_mat(fp, "INTRA8X8_LUMA", m8iy, 64, 8);
		write_x264_mat(fp, "INTRA8X8_CHROMAU", m8ic, 64, 8);
		write_x264_mat(fp, "INTRA8X8_CHROMAV", m8ic, 64, 8);
		write_x264_mat(fp, "INTER8X8_LUMA", m8py, 64, 8);
		write_x264_mat(fp, "INTER8X8_CHROMAU", m8pc, 64, 8);
		write_x264_mat(fp, "INTER8X8_CHROMAV", m8pc, 64, 8);
		fclose(fp);
	}
	obs_data_set_string(settings, "cqm_export_path", "");
	return true;
}

static bool cqm_matrix_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
	last_x264_settings = settings;
	const char *cqm = obs_data_get_string(settings, "cqm_matrix");
	bool is_custom = cqm && astrcmpi(cqm, "custom") == 0;
	bool is_custom_flat = cqm && astrcmpi(cqm, "custom_flat") == 0;
	bool is_custom_flat_lc = cqm && astrcmpi(cqm, "custom_flat_lc") == 0;

	p = obs_properties_get(ppts, "cqm_file");
	obs_property_set_visible(p, is_custom);

	p = obs_properties_get(ppts, "cqm_flat_val_4x4");
	obs_property_set_visible(p, is_custom_flat);

	p = obs_properties_get(ppts, "cqm_flat_val_8x8");
	obs_property_set_visible(p, is_custom_flat);

	p = obs_properties_get(ppts, "cqm_group_light");
	obs_property_set_visible(p, is_custom_flat_lc);

	p = obs_properties_get(ppts, "cqm_group_color");
	obs_property_set_visible(p, is_custom_flat_lc);
	p = obs_properties_get(ppts, "cqm_man_group_light");
	obs_property_set_visible(p, is_custom);
	p = obs_properties_get(ppts, "cqm_man_group_color");
	obs_property_set_visible(p, is_custom);
	p = obs_properties_get(ppts, "cqm_export_path");
	obs_property_set_visible(p, false);
	return true;
}

static obs_properties_t *obs_x264_props(void *unused)
{
	UNUSED_PARAMETER(unused);

	obs_properties_t *props = obs_properties_create();
	obs_property_t *list;
	obs_property_t *p;
	obs_property_t *headers;

	list = obs_properties_add_list(props, "rate_control", TEXT_RATE_CONTROL, OBS_COMBO_TYPE_LIST,
				       OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(list, "CBR", "CBR");
	obs_property_list_add_string(list, "ABR", "ABR");
	obs_property_list_add_string(list, "VBR", "VBR");
	obs_property_list_add_string(list, "CRF", "CRF");

	obs_property_set_modified_callback(list, rate_control_modified);

	p = obs_properties_add_int(props, "bitrate", TEXT_BITRATE, 1, 10000000, 1);
	obs_property_int_set_suffix(p, " Kbps");

	p = obs_properties_add_bool(props, "use_bufsize", TEXT_CUSTOM_BUF);
	obs_property_set_modified_callback(p, use_bufsize_modified);
	obs_properties_add_int(props, "buffer_size", TEXT_BUF_SIZE, 0, 10000000, 1);

	obs_properties_add_int(props, "crf", TEXT_CRF, 0, 51, 1);

	p = obs_properties_add_int(props, "keyint_sec", TEXT_KEYINT_SEC, 0, 20, 1);
	obs_property_int_set_suffix(p, " s");

	list = obs_properties_add_list(props, "preset", TEXT_PRESET, OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	add_strings(list, x264_preset_names);

	list = obs_properties_add_list(props, "profile", TEXT_PROFILE, OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(list, TEXT_NONE, "");
	obs_property_list_add_string(list, "baseline", "baseline");
	obs_property_list_add_string(list, "main", "main");
	obs_property_list_add_string(list, "high", "high");
	obs_property_list_add_string(list, "high10", "high10");
	obs_property_list_add_string(list, "high422", "high422");
	obs_property_list_add_string(list, "high444", "high444");

	list = obs_properties_add_list(props, "tune", TEXT_TUNE, OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(list, TEXT_NONE, "");
	add_strings(list, x264_tune_names);

	list = obs_properties_add_list(props, "cqm_matrix", "Quantization Matrix", OBS_COMBO_TYPE_LIST,
				       OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(list, "Default", "default");
	obs_property_list_add_string(list, "JVT", "jvt");
	obs_property_list_add_string(list, "Optimized", "optimized");
	obs_property_list_add_string(list, "Custom", "custom");
	obs_property_list_add_string(list, "Custom Flat Matrix", "custom_flat");
	obs_property_list_add_string(list, "Custom Flat Matrix (Light / Color / Colour)", "custom_flat_lc");
	obs_property_set_modified_callback(list, cqm_matrix_modified);

	obs_properties_add_path(props, "cqm_file", "Quantization Matrix File", OBS_PATH_FILE,
				"CQM Files (*.cfg *.cqm *.txt);;All Files (*.*)", NULL);
	obs_property_set_modified_callback(obs_properties_get(props, "cqm_file"), cqm_file_modified);
	obs_property_t *exp264 = obs_properties_add_path(props, "cqm_export_path", "", OBS_PATH_FILE_SAVE,
							 "CQM Files (*.cfg);;All Files (*.*)", NULL);
	obs_property_set_modified_callback(exp264, cqm_export_path_modified);
	obs_property_set_visible(exp264, false);
	obs_properties_t *ml = obs_properties_create();
	obs_properties_add_text(ml, "cqm_man_light_i4", "Intra 4x4 (16 values)", OBS_TEXT_MULTILINE);
	obs_properties_add_text(ml, "cqm_man_light_p4", "Inter 4x4 (16 values)", OBS_TEXT_MULTILINE);
	obs_properties_add_text(ml, "cqm_man_light_i8", "Intra 8x8 (64 values)", OBS_TEXT_MULTILINE);
	obs_properties_add_text(ml, "cqm_man_light_p8", "Inter 8x8 (64 values)", OBS_TEXT_MULTILINE);
	obs_property_set_visible(obs_properties_add_group(props, "cqm_man_group_light", "Manual Matrix — Light (Luma)",
							  OBS_GROUP_NORMAL, ml),
				 false);
	obs_properties_t *mc = obs_properties_create();
	obs_properties_add_text(mc, "cqm_man_color_i4", "Intra 4x4 (16 values)", OBS_TEXT_MULTILINE);
	obs_properties_add_text(mc, "cqm_man_color_p4", "Inter 4x4 (16 values)", OBS_TEXT_MULTILINE);
	obs_properties_add_text(mc, "cqm_man_color_i8", "Intra 8x8 (64 values)", OBS_TEXT_MULTILINE);
	obs_properties_add_text(mc, "cqm_man_color_p8", "Inter 8x8 (64 values)", OBS_TEXT_MULTILINE);
	obs_property_set_visible(obs_properties_add_group(props, "cqm_man_group_color",
							  "Manual Matrix — Color / Colour (Chroma)", OBS_GROUP_NORMAL,
							  mc),
				 false);
	obs_properties_add_int(props, "cqm_flat_val_4x4", "Flat Matrix Value 4x4", 1, 255, 1);
	obs_properties_add_int(props, "cqm_flat_val_8x8", "Flat Matrix Value 8x8", 1, 255, 1);
	obs_properties_add_int(props, "luma_qp_offset", "Luma QP Offset (0 = Default)", -12, 12, 1);
	obs_properties_add_int(props, "chroma_qp_offset",
			       "Chroma QP Offset (0 = Default, -3 to -12 for CQM \"Optimized\")", -12, 12, 1);

	obs_properties_t *light_props = obs_properties_create();
	obs_properties_add_int(light_props, "cqm_light_i4", "Intra 4x4", 1, 255, 1);
	obs_properties_add_int(light_props, "cqm_light_p4", "Inter 4x4", 1, 255, 1);
	obs_properties_add_int(light_props, "cqm_light_i8", "Intra 8x8", 1, 255, 1);
	obs_properties_add_int(light_props, "cqm_light_p8", "Inter 8x8", 1, 255, 1);
	obs_properties_add_group(props, "cqm_group_light", "Light", OBS_GROUP_NORMAL, light_props);

	obs_properties_t *color_props = obs_properties_create();
	obs_properties_add_int(color_props, "cqm_color_i4", "Intra 4x4", 1, 255, 1);
	obs_properties_add_int(color_props, "cqm_color_p4", "Inter 4x4", 1, 255, 1);
	obs_properties_add_int(color_props, "cqm_color_i8", "Intra 8x8", 1, 255, 1);
	obs_properties_add_int(color_props, "cqm_color_p8", "Inter 8x8", 1, 255, 1);
	obs_properties_add_group(props, "cqm_group_color", "Color / Colour", OBS_GROUP_NORMAL, color_props);
#ifdef ENABLE_VFR
	obs_properties_add_bool(props, "vfr", TEXT_VFR);
#endif

	obs_properties_add_int(props, "refs", "P-Frames (Ref)", 1, 16, 1);
	obs_properties_add_int(props, "bf", "Max B-Frames", 0, 32, 1);
	obs_property_t *bref_x264 = obs_properties_add_list(props, "b_ref_mode", "B-Frames as Reference",
							    OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
	obs_property_list_add_string(bref_x264, "Disabled", "none");
	obs_property_list_add_string(bref_x264, "Strict", "strict");
	obs_property_list_add_string(bref_x264, "Normal (B-Pyramid)", "normal");
	obs_properties_add_int(props, "rc_lookahead", "RC Lookahead (Frames)", 0, 600, 1);
	obs_properties_add_int(props, "sync_lookahead", "Sync Lookahead (Frames)", 0, 600, 1);
	obs_property_t *aq_x264 =
		obs_properties_add_list(props, "aq_mode", "AQ Mode", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
	obs_property_list_add_int(aq_x264, "0 - Disabled", 0);
	obs_property_list_add_int(aq_x264, "1 - Variance AQ (Default)", 1);
	obs_property_list_add_int(aq_x264, "2 - Auto-Variance AQ", 2);
	obs_property_list_add_int(aq_x264, "3 - Auto-Variance AQ (Dark Bias)", 3);
	obs_property_list_add_int(aq_x264, "4 - Auto-Variance AQ (Edge / Biased)", 4);
	obs_properties_add_text(props, "x264opts", TEXT_X264_OPTS, OBS_TEXT_DEFAULT);

	headers = obs_properties_add_bool(props, "repeat_headers", "repeat_headers");
	obs_property_set_visible(headers, false);

	return props;
}

static const char *validate(struct obs_x264 *obsx264, const char *val, const char *name, const char *const *list)
{
	if (!val || !*val)
		return val;

	while (*list) {
		if (strcmp(val, *list) == 0)
			return val;

		list++;
	}

	warn("Invalid %s: %s", name, val);
	return NULL;
}

static void override_base_param(struct obs_x264 *obsx264, struct obs_option option, char **preset, char **profile,
				char **tune)
{
	const char *name = option.name;
	const char *val = option.value;
	if (astrcmpi(name, "preset") == 0) {
		const char *valid_name = validate(obsx264, val, "preset", x264_preset_names);
		if (valid_name) {
			bfree(*preset);
			*preset = bstrdup(val);
		}

	} else if (astrcmpi(name, "profile") == 0) {
		const char *valid_name = validate(obsx264, val, "profile", x264_profile_names);
		if (valid_name) {
			bfree(*profile);
			*profile = bstrdup(val);
		}

	} else if (astrcmpi(name, "tune") == 0) {
		const char *valid_name = validate(obsx264, val, "tune", x264_tune_names);
		if (valid_name) {
			bfree(*tune);
			*tune = bstrdup(val);
		}
	}
}

static inline void override_base_params(struct obs_x264 *obsx264, const struct obs_options *options, char **preset,
					char **profile, char **tune)
{
	for (size_t i = 0; i < options->count; ++i)
		override_base_param(obsx264, options->options[i], preset, profile, tune);
}

#define OPENCL_ALIAS "opencl_is_experimental_and_potentially_unstable"

static inline void set_param(struct obs_x264 *obsx264, struct obs_option option)
{
	const char *name = option.name;
	const char *val = option.value;
	if (strcmp(name, "preset") != 0 && strcmp(name, "profile") != 0 && strcmp(name, "tune") != 0 &&
	    strcmp(name, "fps") != 0 && strcmp(name, "force-cfr") != 0 && strcmp(name, "cfr") != 0 && strcmp(name, "width") != 0 &&
	    strcmp(name, "height") != 0 && strcmp(name, "opencl") != 0 && strcmp(name, "stats") != 0 &&
	    strcmp(name, "qpfile") != 0 && strcmp(name, "pass") != 0) {
		if (strcmp(option.name, OPENCL_ALIAS) == 0)
			name = "opencl";
		if (x264_param_parse(&obsx264->params, name, val) != 0)
			warn("x264 param: %s=%s failed", name, val);
	}
}

static inline void apply_x264_profile(struct obs_x264 *obsx264, const char *profile)
{
	if (!obsx264->context && profile && *profile) {
		const char *eff_profile = profile;
		obs_data_t *enc_s = obs_encoder_get_settings(obsx264->encoder);
	int cfg_bd = enc_s ? (int)obs_data_get_int(enc_s, "encodetron_bitdepth") : 8;
	if (enc_s)
		obs_data_release(enc_s);
	if (cfg_bd >= 10 || obsx264->params.i_bitdepth >= 10) {
			if (obsx264->params.i_csp == X264_CSP_I444)
				eff_profile = "high444";
			else if (obsx264->params.i_csp == X264_CSP_I422)
				eff_profile = "high422";
			else if (astrcmpi(profile, "high") == 0 || astrcmpi(profile, "main") == 0 ||
				 astrcmpi(profile, "baseline") == 0)
				eff_profile = "high10";
		}
		int ret = x264_param_apply_profile(&obsx264->params, eff_profile);
		if (ret != 0)
			warn("Failed to set x264 profile '%s'", eff_profile);
	}
}

static inline const char *validate_preset(struct obs_x264 *obsx264, const char *preset)
{
	const char *new_preset = validate(obsx264, preset, "preset", x264_preset_names);
	return new_preset ? new_preset : "veryfast";
}

static bool reset_x264_params(struct obs_x264 *obsx264, const char *preset, const char *tune)
{
	int ret = x264_param_default_preset(&obsx264->params, validate_preset(obsx264, preset),
					    validate(obsx264, tune, "tune", x264_tune_names));
	return ret == 0;
}

static void log_x264(void *param, int level, const char *format, va_list args)
{
	static const int level_map[] = {
		LOG_ERROR,
		LOG_WARNING,
		LOG_INFO,
		LOG_DEBUG,
	};

	UNUSED_PARAMETER(param);
	if (level < X264_LOG_ERROR)
		level = X264_LOG_ERROR;
	else if (level > X264_LOG_DEBUG)
		level = X264_LOG_DEBUG;

	blogva(level_map[level], format, args);
}

static inline int get_x264_cs_val(const char *const name, const char *const names[])
{
	int idx = 0;
	do {
		if (strcmp(names[idx], name) == 0)
			return idx;
	} while (!!names[++idx]);

	return 0;
}

static void obs_x264_video_info(void *data, struct video_scale_info *info);

enum rate_control { RATE_CONTROL_CBR, RATE_CONTROL_VBR, RATE_CONTROL_ABR, RATE_CONTROL_CRF };

static void update_params(struct obs_x264 *obsx264, obs_data_t *settings, const struct obs_options *options,
			  bool update)
{
	video_t *video = obs_encoder_video(obsx264->encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	struct video_scale_info info;

	info.format = voi->format;
	info.colorspace = voi->colorspace;
	info.range = voi->range;

	obs_x264_video_info(obsx264, &info);

	const char *rate_control = obs_data_get_string(settings, "rate_control");

	int bitrate = (int)obs_data_get_int(settings, "bitrate");
	int buffer_size = (int)obs_data_get_int(settings, "buffer_size");
	int keyint_sec = (int)obs_data_get_int(settings, "keyint_sec");
	int crf = (int)obs_data_get_int(settings, "crf");
	int width = (int)obs_encoder_get_width(obsx264->encoder);
	int height = (int)obs_encoder_get_height(obsx264->encoder);
	int bf = (int)obs_data_get_int(settings, "bf");
	bool use_bufsize = obs_data_get_bool(settings, "use_bufsize");
	bool cbr_override = obs_data_get_bool(settings, "cbr");
	enum rate_control rc;

#ifdef ENABLE_VFR
	bool vfr = obs_data_get_bool(settings, "vfr");
#endif

	/* XXX: "cbr" setting has been deprecated */
	if (cbr_override) {
		warn("\"cbr\" setting has been deprecated for all encoders!  "
		     "Please set \"rate_control\" to \"CBR\" instead.  "
		     "Forcing CBR mode.  "
		     "(Note to all: this is why you shouldn't use strings for "
		     "common settings)");
		rate_control = "CBR";
	}

	if (astrcmpi(rate_control, "ABR") == 0) {
		rc = RATE_CONTROL_ABR;
		crf = 0;

	} else if (astrcmpi(rate_control, "VBR") == 0) {
		rc = RATE_CONTROL_VBR;

	} else if (astrcmpi(rate_control, "CRF") == 0) {
		rc = RATE_CONTROL_CRF;
		bitrate = 0;
		buffer_size = 0;

	} else { /* CBR */
		rc = RATE_CONTROL_CBR;
		crf = 0;
	}

	if (keyint_sec)
		obsx264->params.i_keyint_max = keyint_sec * voi->fps_num / voi->fps_den;

	if (!use_bufsize)
		buffer_size = (keyint_sec > 0) ? (bitrate * keyint_sec) : bitrate;

#ifdef ENABLE_VFR
	bool is_stream_enc = obs_encoder_get_name(obsx264->encoder) && strstr(obs_encoder_get_name(obsx264->encoder), "stream") != NULL;
	obsx264->params.b_vfr_input = !is_stream_enc && (vfr || (encodetron_get_vfr_mode() == 1 || (getenv("ENCODETRON_VFR") && getenv("ENCODETRON_VFR")[0] == '1')));
#else
	bool is_stream_enc = obs_encoder_get_name(obsx264->encoder) && strstr(obs_encoder_get_name(obsx264->encoder), "stream") != NULL;
	obsx264->params.b_vfr_input = !is_stream_enc && (encodetron_get_vfr_mode() == 1 || (getenv("ENCODETRON_VFR") && getenv("ENCODETRON_VFR")[0] == '1'));
#endif
	if (!use_bufsize && buffer_size < bitrate * 2)
		buffer_size = bitrate * 2;
	obsx264->params.rc.i_vbv_max_bitrate = bitrate;
	obsx264->params.rc.i_vbv_buffer_size = buffer_size;
	obsx264->params.rc.i_bitrate = bitrate;
	if (rc == RATE_CONTROL_CBR || rc == RATE_CONTROL_VBR) {
		obsx264->params.rc.f_rate_tolerance = 0.1f;
		if (obsx264->params.rc.i_qp_min < 12)
			obsx264->params.rc.i_qp_min = 12;
		if (obsx264->params.rc.i_qp_step < 8)
			obsx264->params.rc.i_qp_step = 8;
	}
	obsx264->params.i_width = width;
	int luma_qp_off = (int)obs_data_get_int(settings, "luma_qp_offset");
	int chroma_qp_off = (int)obs_data_get_int(settings, "chroma_qp_offset");
	if (luma_qp_off != 0) {
		if (obsx264->params.rc.i_rc_method == X264_RC_CRF) {
			float new_rf = obsx264->params.rc.f_rf_constant + (float)luma_qp_off;
			obsx264->params.rc.f_rf_constant = new_rf < 0.0f ? 0.0f : (new_rf > 51.0f ? 51.0f : new_rf);
		} else if (obsx264->params.rc.i_rc_method == X264_RC_CQP) {
			int new_qp = obsx264->params.rc.i_qp_constant + luma_qp_off;
			obsx264->params.rc.i_qp_constant = new_qp < 0 ? 0 : (new_qp > 51 ? 51 : new_qp);
		} else {
			int qmin = obsx264->params.rc.i_qp_min + luma_qp_off;
			int qmax = obsx264->params.rc.i_qp_max + luma_qp_off;
			obsx264->params.rc.i_qp_min = qmin < 0 ? 0 : (qmin > 51 ? 51 : qmin);
			obsx264->params.rc.i_qp_max = qmax < 1 ? 1 : (qmax > 69 ? 69 : qmax);
		}
	}
	if (chroma_qp_off != 0) {
		obsx264->params.analyse.i_chroma_qp_offset = chroma_qp_off;
	}
	obsx264->params.i_height = height;
	obsx264->params.i_fps_num = voi->fps_num;
	obsx264->params.i_fps_den = voi->fps_den;
	obsx264->params.i_timebase_num = voi->fps_den;
	obsx264->params.i_timebase_den = voi->fps_num;
	obsx264->params.pf_log = log_x264;
	obsx264->params.p_log_private = obsx264;
	obsx264->params.i_log_level = X264_LOG_WARNING;

	if (obs_data_has_user_value(settings, "bf"))
		obsx264->params.i_bframe = bf;

	static const char *const smpte170m = "smpte170m";
	static const char *const bt709 = "bt709";
	const char *colorprim = bt709;
	const char *transfer = bt709;
	const char *colmatrix = bt709;
	switch (info.colorspace) {
	case VIDEO_CS_DEFAULT:
	case VIDEO_CS_709:
		colorprim = bt709;
		transfer = bt709;
		colmatrix = bt709;
		break;
	case VIDEO_CS_601:
		colorprim = smpte170m;
		transfer = smpte170m;
		colmatrix = smpte170m;
		break;
	case VIDEO_CS_SRGB:
		colorprim = bt709;
		transfer = "iec61966-2-1";
		colmatrix = bt709;
		break;
	case VIDEO_CS_2020:
		colorprim = "bt2020";
		transfer = "bt2020-12";
		colmatrix = "bt2020nc";
		break;
	case VIDEO_CS_2100_PQ:
		colorprim = "bt2020";
		transfer = "smpte2084";
		colmatrix = "bt2020nc";
		break;
	case VIDEO_CS_2100_HLG:
		colorprim = "bt2020";
		transfer = "arib-std-b67";
		colmatrix = "bt2020nc";
		break;
	default:
		break;
	}

	obsx264->params.vui.i_sar_height = 1;
	obsx264->params.vui.i_sar_width = 1;
	obsx264->params.vui.b_fullrange = info.range == VIDEO_RANGE_FULL;
	const char *tune = obs_data_get_string(settings, "tune");
	if (tune && astrcmpi(tune, "hdr") == 0) {
		colorprim = "bt2020";
		transfer = "smpte2084";
		colmatrix = "bt2020nc";
	}

	obsx264->params.vui.i_colorprim = get_x264_cs_val(colorprim, x264_colorprim_names);
	obsx264->params.vui.i_transfer = get_x264_cs_val(transfer, x264_transfer_names);
	obsx264->params.vui.i_colmatrix = get_x264_cs_val(colmatrix, x264_colmatrix_names);

	/* use the new filler method for CBR to allow real-time adjusting of
	 * the bitrate */
	if (rc == RATE_CONTROL_CBR || rc == RATE_CONTROL_ABR) {
		obsx264->params.rc.i_rc_method = X264_RC_ABR;

		if (rc == RATE_CONTROL_CBR) {
#if X264_BUILD >= 139
			obsx264->params.rc.b_filler = true;
#else
			obsx264->params.i_nal_hrd = X264_NAL_HRD_CBR;
#endif
		}
	} else {
		obsx264->params.rc.i_rc_method = X264_RC_CRF;
		obsx264->params.rc.f_rf_constant = (float)crf;
	}

	enum video_format fmt = info.format;
	if (fmt == VIDEO_FORMAT_NONE)
		fmt = obs_encoder_get_preferred_video_format(obsx264->encoder);
	if (fmt == VIDEO_FORMAT_NONE) {
		video_t *video = obs_encoder_video(obsx264->encoder);
		if (!video)
			video = obs_get_video();
		fmt = video ? video_output_get_format(video) : VIDEO_FORMAT_NV12;
		int bd = (int)obs_data_get_int(settings, "encodetron_bitdepth");
		if (bd == 8 && (fmt == VIDEO_FORMAT_P010 || fmt == VIDEO_FORMAT_I010))
			fmt = VIDEO_FORMAT_NV12;
		else if (bd == 8 && fmt == VIDEO_FORMAT_P216)
			fmt = VIDEO_FORMAT_I422;
		else if (bd == 8 && fmt == VIDEO_FORMAT_P416)
			fmt = VIDEO_FORMAT_I444;
	}

	if (fmt == VIDEO_FORMAT_NV12) {
		obsx264->params.i_csp = X264_CSP_NV12;
		obsx264->params.i_bitdepth = 8;
	} else if (fmt == VIDEO_FORMAT_I420) {
		obsx264->params.i_csp = X264_CSP_I420;
		obsx264->params.i_bitdepth = 8;
	} else if (fmt == VIDEO_FORMAT_I422) {
		obsx264->params.i_csp = X264_CSP_I422;
		obsx264->params.i_bitdepth = 8;
	} else if (fmt == VIDEO_FORMAT_I444) {
		obsx264->params.i_csp = X264_CSP_I444;
		obsx264->params.i_bitdepth = 8;
	} else if (fmt == VIDEO_FORMAT_P010) {
		obsx264->params.i_csp = X264_CSP_I420;
		obsx264->params.i_bitdepth = 10;
	} else if (fmt == VIDEO_FORMAT_I010) {
		obsx264->params.i_csp = X264_CSP_I420;
		obsx264->params.i_bitdepth = 10;
	} else if (fmt == VIDEO_FORMAT_P216) {
		obsx264->params.i_csp = X264_CSP_I422;
		obsx264->params.i_bitdepth = 10;
	} else if (fmt == VIDEO_FORMAT_P016 || fmt == VIDEO_FORMAT_I016) {
		obsx264->params.i_csp = X264_CSP_I420;
		obsx264->params.i_bitdepth = 10;
	} else if (fmt == VIDEO_FORMAT_P210 || fmt == VIDEO_FORMAT_I210 || fmt == VIDEO_FORMAT_I216 || fmt == VIDEO_FORMAT_P216) {
		obsx264->params.i_csp = X264_CSP_I422;
		obsx264->params.i_bitdepth = 10;
	} else if (fmt == VIDEO_FORMAT_P410 || fmt == VIDEO_FORMAT_I412 || fmt == VIDEO_FORMAT_I416 || fmt == VIDEO_FORMAT_P416) {
		obsx264->params.i_csp = X264_CSP_I444;
		obsx264->params.i_bitdepth = 10;
	} else {
		obsx264->params.i_csp = X264_CSP_NV12;
		obsx264->params.i_bitdepth = 8;
	}

	if (obsx264->params.i_bitdepth >= 10) {
		obsx264->params.rc.i_qp_max = 81;
	} else {
		obsx264->params.rc.i_qp_max = 69;
	}

	const char *cqm_matrix = obs_data_get_string(settings, "cqm_matrix");
	if (cqm_matrix && astrcmpi(cqm_matrix, "optimized") == 0) {
		static const uint8_t opt_4iy[16] = {13, 17, 23, 5, 17, 19, 17, 5, 23, 17, 17, 5, 5, 5, 5, 3};
		static const uint8_t opt_4ic[16] = {115, 115, 127, 109, 115, 127, 127, 109,
						    127, 127, 127, 109, 109, 109, 109, 105};
		static const uint8_t opt_4py[16] = {13, 17, 23, 5, 17, 19, 17, 5, 23, 17, 17, 5, 5, 5, 5, 3};
		static const uint8_t opt_4pc[16] = {115, 115, 127, 109, 115, 127, 127, 109,
						    127, 127, 127, 109, 109, 109, 109, 105};
		static const uint8_t opt_8iy[64] = {11, 13, 20, 23, 39, 17, 11, 11, 13, 17, 20, 23, 23, 39, 7, 7,
						    20, 20, 23, 39, 20, 23, 11, 11, 23, 23, 39, 23, 23, 20, 7, 7,
						    39, 23, 20, 23, 20, 23, 11, 11, 17, 39, 23, 20, 23, 39, 7, 9,
						    11, 7,  11, 7,  11, 7,  9,  7,  11, 7,  11, 7,  11, 9,  7, 3};
		static const uint8_t opt_8ic[64] = {19, 23, 31, 37, 53, 29, 19, 19, 23, 29, 31, 37, 37, 53, 13, 13,
						    31, 31, 37, 53, 31, 37, 19, 19, 37, 37, 53, 37, 37, 31, 13, 13,
						    53, 37, 31, 37, 31, 37, 19, 19, 29, 53, 37, 31, 37, 53, 13, 17,
						    19, 13, 19, 13, 19, 13, 17, 13, 19, 13, 19, 13, 19, 17, 13, 11};
		static const uint8_t opt_8py[64] = {11, 13, 20, 23, 39, 17, 11, 11, 13, 17, 20, 23, 23, 39, 7, 7,
						    20, 20, 23, 39, 20, 23, 11, 11, 23, 23, 39, 23, 23, 20, 7, 7,
						    39, 23, 20, 23, 20, 23, 11, 11, 17, 39, 23, 20, 23, 39, 7, 9,
						    11, 7,  11, 7,  11, 7,  9,  7,  11, 7,  11, 7,  11, 9,  7, 3};
		static const uint8_t opt_8pc[64] = {19, 23, 31, 37, 53, 29, 19, 19, 23, 29, 31, 37, 37, 53, 13, 13,
						    31, 31, 37, 53, 31, 37, 19, 19, 37, 37, 53, 37, 37, 31, 13, 13,
						    53, 37, 31, 37, 31, 37, 19, 19, 29, 53, 37, 31, 37, 53, 13, 17,
						    19, 13, 19, 13, 19, 13, 17, 13, 19, 13, 19, 13, 19, 17, 13, 11};
		obsx264->params.i_cqm_preset = X264_CQM_CUSTOM;
		memcpy(obsx264->params.cqm_4iy, opt_4iy, sizeof(obsx264->params.cqm_4iy));
		memcpy(obsx264->params.cqm_4py, opt_4py, sizeof(obsx264->params.cqm_4py));
		memcpy(obsx264->params.cqm_4ic, opt_4ic, sizeof(obsx264->params.cqm_4ic));
		memcpy(obsx264->params.cqm_4pc, opt_4pc, sizeof(obsx264->params.cqm_4pc));
		memcpy(obsx264->params.cqm_8iy, opt_8iy, sizeof(obsx264->params.cqm_8iy));
		memcpy(obsx264->params.cqm_8py, opt_8py, sizeof(obsx264->params.cqm_8py));
		memcpy(obsx264->params.cqm_8ic, opt_8ic, sizeof(obsx264->params.cqm_8ic));
		memcpy(obsx264->params.cqm_8pc, opt_8pc, sizeof(obsx264->params.cqm_8pc));
	} else if (cqm_matrix && astrcmpi(cqm_matrix, "jvt") == 0) {
		obsx264->params.i_cqm_preset = X264_CQM_JVT;
	} else if (cqm_matrix && astrcmpi(cqm_matrix, "custom") == 0) {
		{
			obsx264->params.i_cqm_preset = X264_CQM_CUSTOM;
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_i4"), obsx264->params.cqm_4iy, 16,
				       16);
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_p4"), obsx264->params.cqm_4py, 16,
				       16);
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_i4"), obsx264->params.cqm_4ic, 16,
				       16);
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_p4"), obsx264->params.cqm_4pc, 16,
				       16);
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_i8"), obsx264->params.cqm_8iy, 64,
				       16);
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_light_p8"), obsx264->params.cqm_8py, 64,
				       16);
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_i8"), obsx264->params.cqm_8ic, 64,
				       16);
			parse_cqm_grid(obs_data_get_string(settings, "cqm_man_color_p8"), obsx264->params.cqm_8pc, 64,
				       16);
		}
	} else if (cqm_matrix && astrcmpi(cqm_matrix, "custom_flat") == 0) {
		int val4 = (int)obs_data_get_int(settings, "cqm_flat_val_4x4");
		int val8 = (int)obs_data_get_int(settings, "cqm_flat_val_8x8");
		if (val4 < 1)
			val4 = 1;
		else if (val4 > 255)
			val4 = 255;
		if (val8 < 1)
			val8 = 1;
		else if (val8 > 255)
			val8 = 255;

		if (val4 == 16 && val8 == 16) {
			obsx264->params.i_cqm_preset = X264_CQM_FLAT;
		} else {
			uint8_t v4 = (uint8_t)val4;
			uint8_t v8 = (uint8_t)val8;
			obsx264->params.i_cqm_preset = X264_CQM_CUSTOM;
			memset(obsx264->params.cqm_4iy, v4, 16);
			memset(obsx264->params.cqm_4py, v4, 16);
			memset(obsx264->params.cqm_4ic, v4, 16);
			memset(obsx264->params.cqm_4pc, v4, 16);
			memset(obsx264->params.cqm_8iy, v8, 64);
			memset(obsx264->params.cqm_8py, v8, 64);
			memset(obsx264->params.cqm_8ic, v8, 64);
			memset(obsx264->params.cqm_8pc, v8, 64);
		}
	} else if (cqm_matrix && astrcmpi(cqm_matrix, "custom_flat_lc") == 0) {
		int l_i4 = (int)obs_data_get_int(settings, "cqm_light_i4");
		int l_p4 = (int)obs_data_get_int(settings, "cqm_light_p4");
		int l_i8 = (int)obs_data_get_int(settings, "cqm_light_i8");
		int l_p8 = (int)obs_data_get_int(settings, "cqm_light_p8");
		int c_i4 = (int)obs_data_get_int(settings, "cqm_color_i4");
		int c_p4 = (int)obs_data_get_int(settings, "cqm_color_p4");
		int c_i8 = (int)obs_data_get_int(settings, "cqm_color_i8");
		int c_p8 = (int)obs_data_get_int(settings, "cqm_color_p8");

		int *vals[8] = {&l_i4, &l_p4, &l_i8, &l_p8, &c_i4, &c_p4, &c_i8, &c_p8};
		for (int i = 0; i < 8; ++i) {
			if (*vals[i] < 1)
				*vals[i] = 1;
			else if (*vals[i] > 255)
				*vals[i] = 255;
		}

		if (l_i4 == 16 && l_p4 == 16 && l_i8 == 16 && l_p8 == 16 && c_i4 == 16 && c_p4 == 16 && c_i8 == 16 &&
		    c_p8 == 16) {
			obsx264->params.i_cqm_preset = X264_CQM_FLAT;
		} else {
			obsx264->params.i_cqm_preset = X264_CQM_CUSTOM;
			memset(obsx264->params.cqm_4iy, (uint8_t)l_i4, 16);
			memset(obsx264->params.cqm_4py, (uint8_t)l_p4, 16);
			memset(obsx264->params.cqm_8iy, (uint8_t)l_i8, 64);
			memset(obsx264->params.cqm_8py, (uint8_t)l_p8, 64);
			memset(obsx264->params.cqm_4ic, (uint8_t)c_i4, 16);
			memset(obsx264->params.cqm_4pc, (uint8_t)c_p4, 16);
			memset(obsx264->params.cqm_8ic, (uint8_t)c_i8, 64);
			memset(obsx264->params.cqm_8pc, (uint8_t)c_p8, 64);
			info("Quantization Matrix: Custom Flat (Light: %d/%d/%d/%d, Color: %d/%d/%d/%d)", l_i4, l_p4,
			     l_i8, l_p8, c_i4, c_p4, c_i8, c_p8);
		}
	} else {
		obsx264->params.i_cqm_preset = X264_CQM_FLAT;
	}

	for (size_t i = 0; i < options->ignored_word_count; ++i)
		warn("ignoring invalid x264 option: %s", options->ignored_words[i]);
	for (size_t i = 0; i < options->count; ++i)
		set_param(obsx264, options->options[i]);

	if (!update) {
		info("settings:\n"
		     "\trate_control: %s\n"
		     "\tbitrate:      %d\n"
		     "\tbuffer size:  %d\n"
		     "\tcrf:          %d\n"
		     "\tfps_num:      %d\n"
		     "\tfps_den:      %d\n"
		     "\twidth:        %d\n"
		     "\theight:       %d\n"
		     "\tkeyint:       %d\n",
		     rate_control, obsx264->params.rc.i_vbv_max_bitrate, obsx264->params.rc.i_vbv_buffer_size,
		     (int)obsx264->params.rc.f_rf_constant, voi->fps_num, voi->fps_den, width, height,
		     obsx264->params.i_keyint_max);
	}
}

static void log_custom_options(struct obs_x264 *obsx264, const struct obs_options *options)
{
	if (options->count == 0) {
		return;
	}
	size_t settings_string_length = 0;
	for (size_t i = 0; i < options->count; ++i)
		settings_string_length += strlen(options->options[i].name) + strlen(options->options[i].value) + 5;
	size_t buffer_size = settings_string_length + 1;
	char *settings_string = bmalloc(settings_string_length + 1);
	char *p = settings_string;
	size_t remaining_buffer_size = buffer_size;
	for (size_t i = 0; i < options->count; ++i) {
		int chars_written = snprintf(p, remaining_buffer_size, "\n\t%s = %s", options->options[i].name,
					     options->options[i].value);
		assert(chars_written >= 0);
		assert((size_t)chars_written <= remaining_buffer_size);
		p += chars_written;
		remaining_buffer_size -= chars_written;
	}
	assert(remaining_buffer_size == 1);
	assert(*p == '\0');
	info("custom settings: %s", settings_string);
	bfree(settings_string);
}

static bool update_settings(struct obs_x264 *obsx264, obs_data_t *settings, bool update)
{
	char *preset = bstrdup(obs_data_get_string(settings, "preset"));
	char *profile = bstrdup(obs_data_get_string(settings, "profile"));
	char *tune = bstrdup(obs_data_get_string(settings, "tune"));
	struct obs_options options = obs_parse_options(obs_data_get_string(settings, "x264opts"));
	bool repeat_headers = obs_data_get_bool(settings, "repeat_headers");

	bool success = true;

	if (!update)
		blog(LOG_INFO, "---------------------------------");

	if (!obsx264->context) {
		//override_base_params(obsx264, &options, &preset, &profile, &tune);

		if (preset && *preset)
			info("preset: %s", preset);
		if (profile && *profile)
			info("profile: %s", profile);
		if (tune && *tune)
			info("tune: %s", tune);

		success = reset_x264_params(obsx264, preset, tune);
	}
	if (success) {
	int enc_refs = (int)obs_data_get_int(settings, "refs");
	int enc_bf = (int)obs_data_get_int(settings, "bf");
	const char *enc_bref = obs_data_get_string(settings, "b_ref_mode");
	int enc_rc_la = (int)obs_data_get_int(settings, "rc_lookahead");
	int enc_sync_la = (int)obs_data_get_int(settings, "sync_lookahead");
	if (enc_refs >= 1 && enc_refs <= 16)
		obsx264->params.i_frame_reference = enc_refs;
	if (enc_bf >= 0 && enc_bf <= 32)
		obsx264->params.i_bframe = enc_bf;
	if (enc_bref && *enc_bref) {
		if (strcmp(enc_bref, "none") == 0)
			obsx264->params.i_bframe_pyramid = X264_B_PYRAMID_NONE;
		else if (strcmp(enc_bref, "strict") == 0)
			obsx264->params.i_bframe_pyramid = X264_B_PYRAMID_STRICT;
		else
			obsx264->params.i_bframe_pyramid = X264_B_PYRAMID_NORMAL;
	}
	if (enc_rc_la >= 0 && enc_rc_la <= 600)
		obsx264->params.rc.i_lookahead = enc_rc_la;
	if (enc_sync_la >= 0 && enc_sync_la <= 600)
		obsx264->params.i_sync_lookahead = enc_sync_la;
	int enc_aq = (int)obs_data_get_int(settings, "aq_mode");
	if (enc_aq >= 0 && enc_aq <= 4)
		obsx264->params.rc.i_aq_mode = enc_aq;
	}

	if (repeat_headers) {
		obsx264->params.b_repeat_headers = 1;
		obsx264->params.b_annexb = 1;
		obsx264->params.b_aud = 1;
	}

	if (success) {
		update_params(obsx264, settings, &options, update);
		if (!update) {
			log_custom_options(obsx264, &options);
		}

		if (!obsx264->context)
			apply_x264_profile(obsx264, profile);
	}

	obs_free_options(options);
	bfree(preset);
	bfree(profile);
	bfree(tune);

	return success;
}

static bool obs_x264_update(void *data, obs_data_t *settings)
{
	struct obs_x264 *obsx264 = data;
	bool success = update_settings(obsx264, settings, true);
	int ret;

	if (success) {
		ret = x264_encoder_reconfig(obsx264->context, &obsx264->params);
		if (ret != 0)
			warn("Failed to reconfigure: %d", ret);
		return ret == 0;
	}

	return false;
}

static void load_headers(struct obs_x264 *obsx264)
{
	x264_nal_t *nals;
	int nal_count;
	DARRAY(uint8_t) header;
	DARRAY(uint8_t) sei;

	da_init(header);
	da_init(sei);

	x264_encoder_headers(obsx264->context, &nals, &nal_count);

	for (int i = 0; i < nal_count; i++) {
		x264_nal_t *nal = nals + i;

		if (nal->i_type == NAL_SEI)
			da_push_back_array(sei, nal->p_payload, nal->i_payload);
		else
			da_push_back_array(header, nal->p_payload, nal->i_payload);
	}

	obsx264->extra_data = header.array;
	obsx264->extra_data_size = header.num;
	obsx264->sei = sei.array;
	obsx264->sei_size = sei.num;
}

static void *obs_x264_create(obs_data_t *settings, obs_encoder_t *encoder)
{
	video_t *video = obs_encoder_video(encoder);
	const struct video_output_info *voi = video_output_get_info(video);
	switch (voi->format) {
	case VIDEO_FORMAT_I010:
	case VIDEO_FORMAT_P010:
	case VIDEO_FORMAT_P210:
	case VIDEO_FORMAT_P410:
	case VIDEO_FORMAT_P016:
	case VIDEO_FORMAT_P216:
	case VIDEO_FORMAT_I016:
	case VIDEO_FORMAT_I216:
	case VIDEO_FORMAT_I416:
	case VIDEO_FORMAT_P416:
		blog(LOG_INFO, "Encodetron Stable Bypass: Unlocked for x264.");
		break; // Erlaubt das Laden des Encoders!
	default:
		// HDR-RETTUNG: Wir haben das blockierende "return NULL" gelöscht!
		// Das Encodetron erlaubt jetzt Rec. 2100 (PQ und HLG) ungehindert.
		if (voi->colorspace == VIDEO_CS_2100_PQ || voi->colorspace == VIDEO_CS_2100_HLG) {
			blog(LOG_INFO, "Encodetron Stable Bypass: Rec. 2100 (HDR) enabled for x264.");
		}
		break;
	}

	struct obs_x264 *obsx264 = bzalloc(sizeof(struct obs_x264));
	obsx264->encoder = encoder;

	if (update_settings(obsx264, settings, false)) {
		info("Encodetron x264 open: i_csp=0x%x i_bitdepth=%d", obsx264->params.i_csp,
		     obsx264->params.i_bitdepth);
		os_set_physical_first_thread_affinity(obsx264->params.i_threads > 0 ? obsx264->params.i_threads
										    : os_get_logical_cores());
        const char *gpu_la = getenv("ENCODETRON_GPU_LOOKAHEAD");
        const char *sw_gl = getenv("LIBGL_ALWAYS_SOFTWARE");
        if (gpu_la && gpu_la[0] == 49 && !(sw_gl && sw_gl[0] == 49) && obsx264->params.i_bitdepth == 8) {
                obsx264->params.b_opencl = 1;
        }
        if (obsx264->params.b_opencl && (uint64_t)obsx264->params.i_width * (uint64_t)obsx264->params.i_height >= 3840ULL * 2160ULL) {
		warn("Disabling x264 OpenCL lookahead above 4K (%dx%d) to prevent CL_MEM_OBJECT_ALLOCATION_FAILURE", obsx264->params.i_width, obsx264->params.i_height);
		obsx264->params.b_opencl = 0;
	}
	if (obs_encoder_get_name(encoder) && strstr(obs_encoder_get_name(encoder), "stream")) {
		if (obsx264->params.rc.i_lookahead > 30) obsx264->params.rc.i_lookahead = 30;
		if (obsx264->params.i_sync_lookahead > 16) obsx264->params.i_sync_lookahead = 16;
	}
	obsx264->context = x264_encoder_open(&obsx264->params);
        if (!obsx264->context && obsx264->params.b_opencl) {
                blog(LOG_WARNING, "[x264] OpenCL GPU lookahead unavailable on this GPU/driver, falling back to CPU lookahead");
                obsx264->params.b_opencl = 0;
                obsx264->context = x264_encoder_open(&obsx264->params);
        }
		os_reset_thread_affinity();

		if (obsx264->context == NULL)
			warn("x264 failed to load");
		else
			load_headers(obsx264);
	} else {
		warn("bad settings specified");
	}

	if (!obsx264->context) {
		bfree(obsx264);
		return NULL;
	}

	obsx264->performance_token = os_request_high_performance("x264 encoding");

	return obsx264;
}

static void parse_packet(struct obs_x264 *obsx264, struct encoder_packet *packet, x264_nal_t *nals, int nal_count,
			 x264_picture_t *pic_out)
{
	if (!nal_count)
		return;

	da_resize(obsx264->packet_data, 0);

	for (int i = 0; i < nal_count; i++) {
		x264_nal_t *nal = nals + i;
		da_push_back_array(obsx264->packet_data, nal->p_payload, nal->i_payload);
	}

	packet->data = obsx264->packet_data.array;
	packet->size = obsx264->packet_data.num;
	packet->type = OBS_ENCODER_VIDEO;
	packet->pts = pic_out->i_pts;
	packet->dts = pic_out->i_dts;
	packet->keyframe = pic_out->b_keyframe != 0;
}

static inline void init_pic_data(struct obs_x264 *obsx264, x264_picture_t *pic, struct encoder_frame *frame)
{
	x264_picture_init(pic);

	pic->i_pts = frame->pts;
	int base_csp = obsx264->params.i_csp & X264_CSP_MASK;
	pic->img.i_csp = base_csp | (obsx264->params.i_bitdepth > 8 ? X264_CSP_HIGH_DEPTH : 0);

	if (base_csp == X264_CSP_NV12)
		pic->img.i_plane = 2;
	else
		pic->img.i_plane = 3;

	if (obsx264->params.i_bitdepth > 8) {
		int w_full = obsx264->params.i_width;
		int h_full = obsx264->params.i_height;
		bool semi_planar_3 = (pic->img.i_plane == 3 && (!frame->data[2] || frame->linesize[2] == 0));
		int w_sub = (base_csp == X264_CSP_I444) ? w_full : (w_full / 2);
		int h_sub = (base_csp == X264_CSP_I444 || base_csp == X264_CSP_I422) ? h_full : (h_full / 2);

		size_t stride0 = ((size_t)w_full * 2 + 63) & ~(size_t)63;
		size_t stride1 = (base_csp == X264_CSP_NV12) ? (((size_t)w_full * 2 + 63) & ~(size_t)63)
							     : (((size_t)w_sub * 2 + 63) & ~(size_t)63);
		size_t total_bytes =
			stride0 * (size_t)h_full + stride1 * (size_t)h_sub * (pic->img.i_plane == 3 ? 2 : 1);

		if (total_bytes > obsx264->plane10_cap) {
			bfree(obsx264->plane10_buf);
			obsx264->plane10_buf = bmalloc(total_bytes);
			obsx264->plane10_cap = total_bytes;
		}

		video_t *v_enc = obs_encoder_video(obsx264->encoder);
		const struct video_output_info *voi_enc = v_enc ? video_output_get_info(v_enc) : NULL;
		enum video_format enc_fmt = obs_encoder_get_preferred_video_format(obsx264->encoder);
		if (enc_fmt == VIDEO_FORMAT_NONE && voi_enc) enc_fmt = voi_enc->format;
		int rshift = (enc_fmt == VIDEO_FORMAT_I010 || enc_fmt == VIDEO_FORMAT_I210) ? 0 : (enc_fmt == VIDEO_FORMAT_I412 ? 2 : 6);

		uint8_t *dst_y = (uint8_t *)obsx264->plane10_buf;
		pic->img.i_stride[0] = (int)stride0;
		pic->img.plane[0] = dst_y;
		for (int y = 0; y < h_full; y++) {
			const uint16_t *src = (const uint16_t *)(frame->data[0] + (size_t)y * frame->linesize[0]);
			uint16_t *dst = (uint16_t *)(dst_y + (size_t)y * stride0);
			for (int x = 0; x < w_full; x++)
				dst[x] = src[x] >> rshift;
		}

		if (base_csp == X264_CSP_NV12) {
			uint8_t *dst_uv = dst_y + stride0 * (size_t)h_full;
			pic->img.i_stride[1] = (int)stride1;
			pic->img.plane[1] = dst_uv;
			for (int y = 0; y < h_sub; y++) {
				const uint16_t *src =
					(const uint16_t *)(frame->data[1] + (size_t)y * frame->linesize[1]);
				uint16_t *dst = (uint16_t *)(dst_uv + (size_t)y * stride1);
				for (int x = 0; x < w_full; x++)
					dst[x] = src[x] >> 6;
			}
		} else if (semi_planar_3) {
			uint8_t *dst_u = dst_y + stride0 * (size_t)h_full;
			uint8_t *dst_v = dst_u + stride1 * (size_t)h_sub;
			pic->img.i_stride[1] = (int)stride1;
			pic->img.i_stride[2] = (int)stride1;
			pic->img.plane[1] = dst_u;
			pic->img.plane[2] = dst_v;
			for (int y = 0; y < h_sub; y++) {
				const uint16_t *src_uv =
					(const uint16_t *)(frame->data[1] + (size_t)y * frame->linesize[1]);
				uint16_t *du = (uint16_t *)(dst_u + (size_t)y * stride1);
				uint16_t *dv = (uint16_t *)(dst_v + (size_t)y * stride1);
				for (int x = 0; x < w_sub; x++) {
					du[x] = src_uv[2 * x] >> 6;
					dv[x] = src_uv[2 * x + 1] >> 6;
				}
			}
		} else {
			uint8_t *dst_u = dst_y + stride0 * (size_t)h_full;
			uint8_t *dst_v = dst_u + stride1 * (size_t)h_sub;
			pic->img.i_stride[1] = (int)stride1;
			pic->img.i_stride[2] = (int)stride1;
			pic->img.plane[1] = dst_u;
			pic->img.plane[2] = dst_v;
			for (int y = 0; y < h_sub; y++) {
				const uint16_t *su =
					(const uint16_t *)(frame->data[1] + (size_t)y * frame->linesize[1]);
				const uint16_t *sv =
					(const uint16_t *)(frame->data[2] + (size_t)y * frame->linesize[2]);
				uint16_t *du = (uint16_t *)(dst_u + (size_t)y * stride1);
				uint16_t *dv = (uint16_t *)(dst_v + (size_t)y * stride1);
				for (int x = 0; x < w_sub; x++) {
					du[x] = su[x] >> rshift;
					dv[x] = sv[x] >> rshift;
				}
			}
		}
	} else {
		for (int i = 0; i < pic->img.i_plane; i++) {
			pic->img.i_stride[i] = (int)frame->linesize[i];
			pic->img.plane[i] = frame->data[i];
		}
	}
}

/* H.264 always uses 16x16 macroblocks */
static const uint32_t MB_SIZE = 16;

struct roi_params {
	uint32_t mb_width;
	uint32_t mb_height;
	float *map;
};

static void roi_cb(void *param, struct obs_encoder_roi *roi)
{
	const struct roi_params *rp = param;

	const uint32_t roi_left = roi->left / MB_SIZE;
	const uint32_t roi_top = roi->top / MB_SIZE;
	const uint32_t roi_right = (roi->right - 1) / MB_SIZE;
	const uint32_t roi_bottom = (roi->bottom - 1) / MB_SIZE;
	/* QP range is 0..51 */
	const float qp_offset = -51.0f * roi->priority;

	for (uint32_t mb_y = 0; mb_y < rp->mb_height; mb_y++) {
		if (mb_y < roi_top || mb_y > roi_bottom)
			continue;

		for (uint32_t mb_x = 0; mb_x < rp->mb_width; mb_x++) {
			if (mb_x < roi_left || mb_x > roi_right)
				continue;

			rp->map[mb_y * rp->mb_width + mb_x] = qp_offset;
		}
	}
}

static void add_roi(struct obs_x264 *obsx264, x264_picture_t *pic)
{
	const uint32_t increment = obs_encoder_get_roi_increment(obsx264->encoder);

	if (obsx264->quant_offsets && obsx264->roi_increment == increment) {
		pic->prop.quant_offsets = obsx264->quant_offsets;
		return;
	}

	const uint32_t width = obs_encoder_get_width(obsx264->encoder);
	const uint32_t height = obs_encoder_get_height(obsx264->encoder);
	const uint32_t mb_width = (width + MB_SIZE - 1) / MB_SIZE;
	const uint32_t mb_height = (height + MB_SIZE - 1) / MB_SIZE;
	const size_t map_size = sizeof(float) * mb_width * mb_height;

	float *map = bzalloc(map_size);

	struct roi_params par = {mb_width, mb_height, map};

	obs_encoder_enum_roi(obsx264->encoder, roi_cb, &par);

	pic->prop.quant_offsets = map;
	obsx264->quant_offsets = map;
	obsx264->roi_increment = increment;
}

static bool obs_x264_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet,
			    bool *received_packet)
{
	struct obs_x264 *obsx264 = data;
	x264_nal_t *nals;
	int nal_count;
	int ret;
	x264_picture_t pic, pic_out;

	if (!frame || !packet || !received_packet)
		return false;

	if (frame)
		init_pic_data(obsx264, &pic, frame);

	if (obs_encoder_has_roi(obsx264->encoder))
		add_roi(obsx264, &pic);

	ret = x264_encoder_encode(obsx264->context, &nals, &nal_count, (frame ? &pic : NULL), &pic_out);
	if (ret < 0) {
		warn("encode failed");
		return false;
	}

	*received_packet = (nal_count != 0);
	parse_packet(obsx264, packet, nals, nal_count, &pic_out);

	return true;
}

static bool obs_x264_extra_data(void *data, uint8_t **extra_data, size_t *size)
{
	struct obs_x264 *obsx264 = data;

	if (!obsx264->context)
		return false;

	*extra_data = obsx264->extra_data;
	*size = obsx264->extra_data_size;
	return true;
}

static bool obs_x264_sei(void *data, uint8_t **sei, size_t *size)
{
	struct obs_x264 *obsx264 = data;

	if (!obsx264->context)
		return false;

	*sei = obsx264->sei;
	*size = obsx264->sei_size;
	return true;
}

static inline bool valid_format(enum video_format format)
{
	return format == VIDEO_FORMAT_I420 || format == VIDEO_FORMAT_NV12 || format == VIDEO_FORMAT_I422 || format == VIDEO_FORMAT_I444 ||
	       format == VIDEO_FORMAT_I010 || format == VIDEO_FORMAT_P010 || format == VIDEO_FORMAT_P210 || format == VIDEO_FORMAT_I210 || format == VIDEO_FORMAT_P410 ||
	       format == VIDEO_FORMAT_I412 || format == VIDEO_FORMAT_P016 || format == VIDEO_FORMAT_I016 || format == VIDEO_FORMAT_P216 || format == VIDEO_FORMAT_I216 ||
	       format == VIDEO_FORMAT_P416 || format == VIDEO_FORMAT_I416;
}

static void obs_x264_video_info(void *data, struct video_scale_info *info)
{
	struct obs_x264 *obsx264 = data;
	enum video_format pref_format;

	pref_format = obs_encoder_get_preferred_video_format(obsx264->encoder);

	if (!valid_format(pref_format)) {
		pref_format = valid_format(info->format) ? info->format : VIDEO_FORMAT_NV12;
	}
	if (obsx264->params.i_bitdepth >= 10) {
		if (pref_format == VIDEO_FORMAT_NV12)
			pref_format = VIDEO_FORMAT_P010;
		else if (pref_format == VIDEO_FORMAT_I420)
			pref_format = VIDEO_FORMAT_I010;
		else if (pref_format == VIDEO_FORMAT_I422)
			pref_format = VIDEO_FORMAT_P216;
		else if (pref_format == VIDEO_FORMAT_I444)
			pref_format = VIDEO_FORMAT_P416;
	}

	info->format = pref_format;

	int want_bd = (pref_format == VIDEO_FORMAT_P010 || pref_format == VIDEO_FORMAT_I010 ||
		       pref_format == VIDEO_FORMAT_P210 || pref_format == VIDEO_FORMAT_I210 || pref_format == VIDEO_FORMAT_P410 ||
		       pref_format == VIDEO_FORMAT_I412 || pref_format == VIDEO_FORMAT_P016 || pref_format == VIDEO_FORMAT_I016 ||
		       pref_format == VIDEO_FORMAT_P216 || pref_format == VIDEO_FORMAT_I216 || pref_format == VIDEO_FORMAT_P416 || pref_format == VIDEO_FORMAT_I416)
			      ? 10
			      : 8;
	int want_csp = obsx264->params.i_csp;
	if (pref_format == VIDEO_FORMAT_NV12)
		want_csp = X264_CSP_NV12;
	else if (pref_format == VIDEO_FORMAT_I420 || pref_format == VIDEO_FORMAT_P010 || pref_format == VIDEO_FORMAT_I010 ||
		 pref_format == VIDEO_FORMAT_P016 || pref_format == VIDEO_FORMAT_I016)
		want_csp = X264_CSP_I420;
	else if (pref_format == VIDEO_FORMAT_I422 || pref_format == VIDEO_FORMAT_P210 || pref_format == VIDEO_FORMAT_I210 ||
		 pref_format == VIDEO_FORMAT_P216 || pref_format == VIDEO_FORMAT_I216)
		want_csp = X264_CSP_I422;
	else if (pref_format == VIDEO_FORMAT_I444 || pref_format == VIDEO_FORMAT_P410 || pref_format == VIDEO_FORMAT_I412 ||
		 pref_format == VIDEO_FORMAT_P416 || pref_format == VIDEO_FORMAT_I416)
		want_csp = X264_CSP_I444;

	if (obsx264->params.i_bitdepth != want_bd || obsx264->params.i_csp != want_csp) {
		obsx264->params.i_bitdepth = want_bd;
		obsx264->params.i_csp = want_csp;
		obsx264->params.rc.i_qp_max = (want_bd >= 10) ? 81 : 69;
		if (want_bd >= 10) {
			const char *prof = (want_csp == X264_CSP_I444)
						   ? "high444"
						   : (want_csp == X264_CSP_I422 ? "high422" : "high10");
			x264_param_apply_profile(&obsx264->params, prof);
		}
		if (obsx264->context)
			x264_encoder_close(obsx264->context);
		info("Encodetron x264 synced in video_info for format=%d: i_csp=0x%x i_bitdepth=%d", pref_format,
		     obsx264->params.i_csp, obsx264->params.i_bitdepth);
		os_set_physical_first_thread_affinity(obsx264->params.i_threads > 0 ? obsx264->params.i_threads
										    : os_get_logical_cores());
        const char *gpu_la = getenv("ENCODETRON_GPU_LOOKAHEAD");
        const char *sw_gl = getenv("LIBGL_ALWAYS_SOFTWARE");
        if (gpu_la && gpu_la[0] == 49 && !(sw_gl && sw_gl[0] == 49) && obsx264->params.i_bitdepth == 8) {
                obsx264->params.b_opencl = 1;
        }
        obsx264->context = x264_encoder_open(&obsx264->params);
        if (!obsx264->context && obsx264->params.b_opencl) {
                blog(LOG_WARNING, "[x264] OpenCL GPU lookahead unavailable on this GPU/driver, falling back to CPU lookahead");
                obsx264->params.b_opencl = 0;
                obsx264->context = x264_encoder_open(&obsx264->params);
        }
		os_reset_thread_affinity();
		if (obsx264->context) {
			bfree(obsx264->extra_data);
			bfree(obsx264->sei);
			obsx264->extra_data = NULL;
			obsx264->sei = NULL;
			load_headers(obsx264);
		}
	}
}

struct obs_encoder_info obs_x264_encoder = {
	.id = "obs_x264",
	.type = OBS_ENCODER_VIDEO,
	.codec = "h264",
	.get_name = obs_x264_getname,
	.create = obs_x264_create,
	.destroy = obs_x264_destroy,
	.encode = obs_x264_encode,
	.update = obs_x264_update,
	.get_properties = obs_x264_props,
	.get_defaults = obs_x264_defaults,
	.get_extra_data = obs_x264_extra_data,
	.get_sei_data = obs_x264_sei,
	.get_video_info = obs_x264_video_info,
	.caps = OBS_ENCODER_CAP_DYN_BITRATE | OBS_ENCODER_CAP_ROI,
};
