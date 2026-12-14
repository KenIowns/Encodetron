#pragma once
#include <obs-module.h>
#include <util/dstr.h>
#include <util/platform.h>
#include <stdio.h>
#include <stdlib.h>

static obs_data_t *last_x265_settings = NULL;

static void parse_hevc_grid(const char *txt, uint8_t *dst, int count, uint8_t def_val)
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

static void write_hevc_mat(FILE *fp, const char *name, const uint8_t *m, int count, int cols)
{
        fprintf(fp, "%s =\n", name);
        for (int i = 0; i < count; i++)
                fprintf(fp, "%d%s", (int)m[i], (i + 1 < count) ? ((i + 1) % cols == 0 ? ",\n" : ", ") : "\n\n");
}

static char *build_x265_scaling_list(obs_data_t *settings)
{
        const char *mode = obs_data_get_string(settings, "hevc_scaling_mode");
        if (!mode || astrcmpi(mode, "default") == 0)
                return NULL;
        if (astrcmpi(mode, "flat") == 0)
                return bstrdup("flat");



        uint8_t i4y[16], p4y[16], i4c[16], p4c[16];
        uint8_t i8y[64], p8y[64], i8c[64], p8c[64];
        uint8_t i16y[64], p16y[64], i16c[64], p16c[64];
        uint8_t i32y[64], p32y[64];

        parse_hevc_grid(obs_data_get_string(settings, "hevc_i4_luma"), i4y, 16, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_p4_luma"), p4y, 16, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_i4_chroma"), i4c, 16, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_p4_chroma"), p4c, 16, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_i8_luma"), i8y, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_p8_luma"), p8y, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_i8_chroma"), i8c, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_p8_chroma"), p8c, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_i16_luma"), i16y, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_p16_luma"), p16y, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_i16_chroma"), i16c, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_p16_chroma"), p16c, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_i32_luma"), i32y, 64, 16);
        parse_hevc_grid(obs_data_get_string(settings, "hevc_p32_luma"), p32y, 64, 16);

        int dc_i16y = (int)obs_data_get_int(settings, "hevc_dc_i16_luma");
        int dc_p16y = (int)obs_data_get_int(settings, "hevc_dc_p16_luma");
        int dc_i16c = (int)obs_data_get_int(settings, "hevc_dc_i16_chroma");
        int dc_p16c = (int)obs_data_get_int(settings, "hevc_dc_p16_chroma");
        int dc_i32y = (int)obs_data_get_int(settings, "hevc_dc_i32_luma");
        int dc_p32y = (int)obs_data_get_int(settings, "hevc_dc_p32_luma");

        char *path = os_get_config_path_ptr("encodetron_hevc_scaling.cfg");
        if (!path)
                return NULL;
        FILE *fp = fopen(path, "wb");
        if (!fp) {
                bfree(path);
                return NULL;
        }
        write_hevc_mat(fp, "INTRA4X4_LUMA", i4y, 16, 4);
        write_hevc_mat(fp, "INTRA4X4_CHROMAU", i4c, 16, 4);
        write_hevc_mat(fp, "INTRA4X4_CHROMAV", i4c, 16, 4);
        write_hevc_mat(fp, "INTER4X4_LUMA", p4y, 16, 4);
        write_hevc_mat(fp, "INTER4X4_CHROMAU", p4c, 16, 4);
        write_hevc_mat(fp, "INTER4X4_CHROMAV", p4c, 16, 4);
        write_hevc_mat(fp, "INTRA8X8_LUMA", i8y, 64, 8);
        write_hevc_mat(fp, "INTRA8X8_CHROMAU", i8c, 64, 8);
        write_hevc_mat(fp, "INTRA8X8_CHROMAV", i8c, 64, 8);
        write_hevc_mat(fp, "INTER8X8_LUMA", p8y, 64, 8);
        write_hevc_mat(fp, "INTER8X8_CHROMAU", p8c, 64, 8);
        write_hevc_mat(fp, "INTER8X8_CHROMAV", p8c, 64, 8);
        write_hevc_mat(fp, "INTRA16X16_LUMA", i16y, 64, 8);
        write_hevc_mat(fp, "INTRA16X16_CHROMAU", i16c, 64, 8);
        write_hevc_mat(fp, "INTRA16X16_CHROMAV", i16c, 64, 8);
        write_hevc_mat(fp, "INTER16X16_LUMA", p16y, 64, 8);
        write_hevc_mat(fp, "INTER16X16_CHROMAU", p16c, 64, 8);
        write_hevc_mat(fp, "INTER16X16_CHROMAV", p16c, 64, 8);
        write_hevc_mat(fp, "INTRA32X32_LUMA", i32y, 64, 8);
        write_hevc_mat(fp, "INTER32X32_LUMA", p32y, 64, 8);
        fprintf(fp, "INTRA16X16_LUMA_DC =\n%d\n\nINTRA16X16_CHROMAU_DC =\n%d\n\nINTRA16X16_CHROMAV_DC =\n%d\n\n", dc_i16y, dc_i16c, dc_i16c);
        fprintf(fp, "INTER16X16_LUMA_DC =\n%d\n\nINTER16X16_CHROMAU_DC =\n%d\n\nINTER16X16_CHROMAV_DC =\n%d\n\n", dc_p16y, dc_p16c, dc_p16c);
        fprintf(fp, "INTRA32X32_LUMA_DC =\n%d\n\nINTER32X32_LUMA_DC =\n%d\n", dc_i32y, dc_p32y);
        fclose(fp);
        return path;
}

static bool hevc_export_clicked(obs_properties_t *ppts, obs_property_t *p, void *data)
{
        UNUSED_PARAMETER(ppts);
        UNUSED_PARAMETER(p);
        UNUSED_PARAMETER(data);
        obs_data_t *settings = last_x265_settings;
        if (!settings)
                return false;

        char *gen_cfg = build_x265_scaling_list(settings);
        if (gen_cfg && astrcmpi(gen_cfg, "flat") != 0) {
                const char *cf = obs_data_get_string(settings, "hevc_scaling_file");
                char *out_path = NULL;
                if (cf && *cf) {
                        out_path = bstrdup(cf);
                } else {
                        const char *home = getenv("HOME");
                        struct dstr dp = {0};
                        dstr_printf(&dp, "%s/encodetron_hevc_scaling.cfg", (home && *home) ? home : ".");
                        out_path = bstrdup(dp.array);
                        dstr_free(&dp);
                }
                if (strcmp(gen_cfg, out_path) != 0) {
                        FILE *src_f = fopen(gen_cfg, "rb");
                        FILE *dst_f = fopen(out_path, "wb");
                        if (src_f && dst_f) {
                                char buf[4096];
                                size_t n;
                                while ((n = fread(buf, 1, sizeof(buf), src_f)) > 0)
                                        fwrite(buf, 1, n, dst_f);
                                obs_data_set_string(settings, "hevc_scaling_file", out_path);
                        }
                        if (src_f)
                                fclose(src_f);
                        if (dst_f)
                                fclose(dst_f);
                }
                bfree(out_path);
        }
        if (gen_cfg)
                bfree(gen_cfg);
        return true;
}

static void load_hevc_sec(const char *buf, const char *sec, const char *prop_name, obs_data_t *settings, int count, int cols)
{
        const char *p = strstr(buf, sec);
        if (!p) return;
        p = strchr(p, '=');
        if (!p) return;
        p++;
        uint8_t vals[64];
        int idx = 0;
        while (*p && idx < count) {
                while (*p && (*p < '0' || *p > '9') && *p != '=' && *p != '[') p++;
                if (!*p || *p == '=' || *p == '[') break;
                char *endp = NULL;
                long v = strtol(p, &endp, 10);
                if (endp == p) { p++; continue; }
                vals[idx++] = (uint8_t)(v < 1 ? 1 : (v > 255 ? 255 : v));
                p = endp;
        }
        if (idx == count) {
                if (count == 1) {
                        obs_data_set_int(settings, prop_name, vals[0]);
                } else {
                        struct dstr out = {0};
                        for (int i = 0; i < count; i++)
                                dstr_catf(&out, "%d%s", (int)vals[i], (i + 1 < count) ? ((i + 1) % cols == 0 ? ",\n" : ", ") : "");
                        obs_data_set_string(settings, prop_name, out.array);
                        dstr_free(&out);
                }
        }
}

static bool hevc_file_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
        UNUSED_PARAMETER(ppts); UNUSED_PARAMETER(p);
        const char *cf = obs_data_get_string(settings, "hevc_scaling_file");
        if (!cf || !*cf) return false;
        FILE *fp = fopen(cf, "rb");
        if (!fp) return false;
        fseek(fp, 0, SEEK_END);
        long sz = ftell(fp);
        fseek(fp, 0, SEEK_SET);
        if (sz > 0 && sz < 262144) {
                char *buf = bzalloc(sz + 1);
                if (fread(buf, 1, sz, fp) == (size_t)sz) {
                        load_hevc_sec(buf, "INTRA4X4_LUMA", "hevc_i4_luma", settings, 16, 4);
                        load_hevc_sec(buf, "INTER4X4_LUMA", "hevc_p4_luma", settings, 16, 4);
                        load_hevc_sec(buf, "INTRA4X4_CHROMAU", "hevc_i4_chroma", settings, 16, 4);
                        load_hevc_sec(buf, "INTER4X4_CHROMAU", "hevc_p4_chroma", settings, 16, 4);
                        load_hevc_sec(buf, "INTRA8X8_LUMA", "hevc_i8_luma", settings, 64, 8);
                        load_hevc_sec(buf, "INTER8X8_LUMA", "hevc_p8_luma", settings, 64, 8);
                        load_hevc_sec(buf, "INTRA8X8_CHROMAU", "hevc_i8_chroma", settings, 64, 8);
                        load_hevc_sec(buf, "INTER8X8_CHROMAU", "hevc_p8_chroma", settings, 64, 8);
                        load_hevc_sec(buf, "INTRA16X16_LUMA\n", "hevc_i16_luma", settings, 64, 8);
                        load_hevc_sec(buf, "INTRA16X16_LUMA =", "hevc_i16_luma", settings, 64, 8);
                        load_hevc_sec(buf, "INTER16X16_LUMA =", "hevc_p16_luma", settings, 64, 8);
                        load_hevc_sec(buf, "INTRA16X16_CHROMAU =", "hevc_i16_chroma", settings, 64, 8);
                        load_hevc_sec(buf, "INTER16X16_CHROMAU =", "hevc_p16_chroma", settings, 64, 8);
                        load_hevc_sec(buf, "INTRA32X32_LUMA =", "hevc_i32_luma", settings, 64, 8);
                        load_hevc_sec(buf, "INTER32X32_LUMA =", "hevc_p32_luma", settings, 64, 8);
                        load_hevc_sec(buf, "INTRA16X16_LUMA_DC", "hevc_dc_i16_luma", settings, 1, 1);
                        load_hevc_sec(buf, "INTER16X16_LUMA_DC", "hevc_dc_p16_luma", settings, 1, 1);
                        load_hevc_sec(buf, "INTRA16X16_CHROMAU_DC", "hevc_dc_i16_chroma", settings, 1, 1);
                        load_hevc_sec(buf, "INTER16X16_CHROMAU_DC", "hevc_dc_p16_chroma", settings, 1, 1);
                        load_hevc_sec(buf, "INTRA32X32_LUMA_DC", "hevc_dc_i32_luma", settings, 1, 1);
                        load_hevc_sec(buf, "INTER32X32_LUMA_DC", "hevc_dc_p32_luma", settings, 1, 1);
                }
                bfree(buf);
        }
        fclose(fp);
        return true;
}

static bool hevc_empty_clicked(obs_properties_t *ppts, obs_property_t *p, void *data)
{
        UNUSED_PARAMETER(ppts); UNUSED_PARAMETER(p); UNUSED_PARAMETER(data);
        obs_data_t *settings = last_x265_settings;
        if (!settings) return false;
        obs_data_set_string(settings, "hevc_scaling_file", "");
obs_data_set_string(settings, "hevc_i4_luma", "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
obs_data_set_string(settings, "hevc_p4_luma", "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
obs_data_set_string(settings, "hevc_i8_luma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_string(settings, "hevc_p8_luma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_string(settings, "hevc_i16_luma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_int(settings, "hevc_dc_i16_luma", 16);
obs_data_set_string(settings, "hevc_p16_luma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_int(settings, "hevc_dc_p16_luma", 16);
obs_data_set_string(settings, "hevc_i32_luma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_int(settings, "hevc_dc_i32_luma", 16);
obs_data_set_string(settings, "hevc_p32_luma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_int(settings, "hevc_dc_p32_luma", 16);
obs_data_set_string(settings, "hevc_i4_chroma", "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
obs_data_set_string(settings, "hevc_p4_chroma", "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16");
obs_data_set_string(settings, "hevc_i8_chroma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_string(settings, "hevc_p8_chroma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_string(settings, "hevc_i16_chroma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_int(settings, "hevc_dc_i16_chroma", 16);
obs_data_set_string(settings, "hevc_p16_chroma", "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16");
obs_data_set_int(settings, "hevc_dc_p16_chroma", 16);
return true;
}
static bool hevc_export_path_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
        UNUSED_PARAMETER(ppts); UNUSED_PARAMETER(p);
        const char *out_path = obs_data_get_string(settings, "hevc_export_path");
        if (!out_path || !*out_path) return false;

        char *gen_cfg = build_x265_scaling_list(settings);
        if (gen_cfg && astrcmpi(gen_cfg, "flat") != 0) {
                FILE *src_f = fopen(gen_cfg, "rb");
                FILE *dst_f = fopen(out_path, "wb");
                if (src_f && dst_f) {
                        char buf[4096];
                        size_t n;
                        while ((n = fread(buf, 1, sizeof(buf), src_f)) > 0)
                                fwrite(buf, 1, n, dst_f);
                }
                if (src_f) fclose(src_f);
                if (dst_f) fclose(dst_f);
        }
        if (gen_cfg) bfree(gen_cfg);
        obs_data_set_string(settings, "hevc_export_path", "");
        return true;
}

static bool hevc_scaling_modified(obs_properties_t *ppts, obs_property_t *p, obs_data_t *settings)
{
        last_x265_settings = settings;
        const char *mode = obs_data_get_string(settings, "hevc_scaling_mode");
        bool is_custom = mode && astrcmpi(mode, "custom") == 0;

        p = obs_properties_get(ppts, "hevc_scaling_file");
        obs_property_set_visible(p, is_custom);
        p = obs_properties_get(ppts, "hevc_group_luma");
        obs_property_set_visible(p, is_custom);
        p = obs_properties_get(ppts, "hevc_group_chroma");
        obs_property_set_visible(p, is_custom);
        p = obs_properties_get(ppts, "hevc_export_path");
        obs_property_set_visible(p, is_custom);
        p = obs_properties_get(ppts, "hevc_empty_btn");
        obs_property_set_visible(p, is_custom);
        return true;
}

static void add_hevc_scaling_defaults(obs_data_t *settings)
{
        const char *g4 = "16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16,\n16, 16, 16, 16";
        const char *g8 = "16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16,\n16, 16, 16, 16, 16, 16, 16, 16";
        obs_data_set_default_string(settings, "hevc_scaling_mode", "default");
        obs_data_set_default_string(settings, "hevc_scaling_file", "");
        obs_data_set_default_string(settings, "hevc_export_path", "");
        obs_data_set_default_string(settings, "hevc_i4_luma", g4);
        obs_data_set_default_string(settings, "hevc_p4_luma", g4);
        obs_data_set_default_string(settings, "hevc_i8_luma", g8);
        obs_data_set_default_string(settings, "hevc_p8_luma", g8);
        obs_data_set_default_string(settings, "hevc_i16_luma", g8);
        obs_data_set_default_int(settings, "hevc_dc_i16_luma", 16);
        obs_data_set_default_string(settings, "hevc_p16_luma", g8);
        obs_data_set_default_int(settings, "hevc_dc_p16_luma", 16);
        obs_data_set_default_string(settings, "hevc_i32_luma", g8);
        obs_data_set_default_int(settings, "hevc_dc_i32_luma", 16);
        obs_data_set_default_string(settings, "hevc_p32_luma", g8);
        obs_data_set_default_int(settings, "hevc_dc_p32_luma", 16);
        obs_data_set_default_string(settings, "hevc_i4_chroma", g4);
        obs_data_set_default_string(settings, "hevc_p4_chroma", g4);
        obs_data_set_default_string(settings, "hevc_i8_chroma", g8);
        obs_data_set_default_string(settings, "hevc_p8_chroma", g8);
        obs_data_set_default_string(settings, "hevc_i16_chroma", g8);
obs_data_set_default_int(settings, "hevc_dc_i16_chroma", 16);
obs_data_set_default_string(settings, "hevc_p16_chroma", g8);
obs_data_set_default_int(settings, "hevc_dc_p16_chroma", 16);
}
static void add_hevc_scaling_properties(obs_properties_t *props)
{
obs_property_t *hevc_list = obs_properties_add_list(props, "hevc_scaling_mode", "HEVC Scaling List", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
obs_property_list_add_string(hevc_list, "Default (HEVC Standard)", "default");
obs_property_list_add_string(hevc_list, "Flat (Uniform 16)", "flat");
obs_property_list_add_string(hevc_list, "Custom", "custom");
obs_property_set_modified_callback(hevc_list, hevc_scaling_modified);
obs_property_set_visible(obs_properties_add_path(props, "hevc_scaling_file", "HEVC Scaling List File (.cfg)", OBS_PATH_FILE,
"HEVC Scaling List (.cfg .txt);;All Files (.)", NULL), false);
        obs_property_set_modified_callback(obs_properties_get(props, "hevc_scaling_file"), hevc_file_modified);
obs_properties_t *luma_g = obs_properties_create();
obs_properties_add_text(luma_g, "hevc_i4_luma", "Intra 4x4 Luma (16 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(luma_g, "hevc_p4_luma", "Inter 4x4 Luma (16 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(luma_g, "hevc_i8_luma", "Intra 8x8 Luma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(luma_g, "hevc_p8_luma", "Inter 8x8 Luma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(luma_g, "hevc_i16_luma", "Intra 16x16 Luma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_int(luma_g, "hevc_dc_i16_luma", "Intra 16x16 Luma DC", 1, 255, 1);
obs_properties_add_text(luma_g, "hevc_p16_luma", "Inter 16x16 Luma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_int(luma_g, "hevc_dc_p16_luma", "Inter 16x16 Luma DC", 1, 255, 1);
obs_properties_add_text(luma_g, "hevc_i32_luma", "Intra 32x32 Luma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_int(luma_g, "hevc_dc_i32_luma", "Intra 32x32 Luma DC", 1, 255, 1);
obs_properties_add_text(luma_g, "hevc_p32_luma", "Inter 32x32 Luma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_int(luma_g, "hevc_dc_p32_luma", "Inter 32x32 Luma DC", 1, 255, 1);
obs_property_set_visible(obs_properties_add_group(props, "hevc_group_luma", "HEVC Custom Scaling — Luma (Y)", OBS_GROUP_NORMAL, luma_g), false);
obs_properties_t *chroma_g = obs_properties_create();
obs_properties_add_text(chroma_g, "hevc_i4_chroma", "Intra 4x4 Chroma (16 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(chroma_g, "hevc_p4_chroma", "Inter 4x4 Chroma (16 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(chroma_g, "hevc_i8_chroma", "Intra 8x8 Chroma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(chroma_g, "hevc_p8_chroma", "Inter 8x8 Chroma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_text(chroma_g, "hevc_i16_chroma", "Intra 16x16 Chroma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_int(chroma_g, "hevc_dc_i16_chroma", "Intra 16x16 Chroma DC", 1, 255, 1);
obs_properties_add_text(chroma_g, "hevc_p16_chroma", "Inter 16x16 Chroma (64 values)", OBS_TEXT_MULTILINE);
obs_properties_add_int(chroma_g, "hevc_dc_p16_chroma", "Inter 16x16 Chroma DC", 1, 255, 1);
obs_property_set_visible(obs_properties_add_group(props, "hevc_group_chroma", "HEVC Custom Scaling — Chroma (Cb / Cr)", OBS_GROUP_NORMAL, chroma_g), false);
obs_property_t *exp265 = obs_properties_add_path(props, "hevc_export_path", "Export HEVC Scaling List (.cfg)", OBS_PATH_FILE_SAVE, "HEVC Scaling List (*.cfg);;All Files (*.*)", NULL);
        obs_property_set_modified_callback(exp265, hevc_export_path_modified);
        obs_property_set_visible(exp265, false);
        obs_property_set_visible(obs_properties_add_button2(props, "hevc_empty_btn", "Empty 4 List", hevc_empty_clicked, NULL), false);
}
