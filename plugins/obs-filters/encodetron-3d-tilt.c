#include <obs-module.h>
#include <graphics/math-defs.h>
#include <graphics/matrix4.h>
#include <math.h>

struct encodetron_3d_tilt_data {
	obs_source_t *context;
	gs_effect_t *effect;
	gs_eparam_t *param_rot_mat;
	gs_eparam_t *param_out_size;
	gs_eparam_t *param_in_size;
	gs_eparam_t *param_height_z;
	gs_eparam_t *param_persp_dist;
	float tilt_x_deg;
	float tilt_y_deg;
	float tilt_z1_deg;
	float tilt_z2_deg;
	float extrude_depth;
};

static const char *tilt3d_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "3D Tilt & Perspective";
}

static void tilt3d_update(void *data, obs_data_t *settings)
{
	struct encodetron_3d_tilt_data *filter = data;
	filter->tilt_x_deg = (float)obs_data_get_double(settings, "tilt_x");
	filter->tilt_y_deg = (float)obs_data_get_double(settings, "tilt_y");
	filter->tilt_z1_deg = (float)obs_data_get_double(settings, "tilt_z1");
	filter->tilt_z2_deg = (float)obs_data_get_double(settings, "tilt_z2");
	filter->extrude_depth = (float)obs_data_get_double(settings, "extrude_depth");
}

static void *tilt3d_create(obs_data_t *settings, obs_source_t *context)
{
	struct encodetron_3d_tilt_data *filter = bzalloc(sizeof(*filter));
	filter->context = context;

	char *effect_path = obs_module_file("encodetron_3d_tilt.effect");
	obs_enter_graphics();
	filter->effect = gs_effect_create_from_file(effect_path, NULL);
	if (filter->effect) {
		filter->param_rot_mat = gs_effect_get_param_by_name(filter->effect, "rot_mat");
		filter->param_out_size = gs_effect_get_param_by_name(filter->effect, "out_size");
		filter->param_in_size = gs_effect_get_param_by_name(filter->effect, "in_size");
		filter->param_height_z = gs_effect_get_param_by_name(filter->effect, "height_z");
		filter->param_persp_dist = gs_effect_get_param_by_name(filter->effect, "persp_dist");
	}
	obs_leave_graphics();
	bfree(effect_path);

	if (!filter->effect) {
		bfree(filter);
		return NULL;
	}

	tilt3d_update(filter, settings);
	return filter;
}

static void tilt3d_destroy(void *data)
{
	struct encodetron_3d_tilt_data *filter = data;
	obs_enter_graphics();
	if (filter->effect)
		gs_effect_destroy(filter->effect);
	obs_leave_graphics();
	bfree(filter);
}

static uint32_t tilt3d_calc_bound(struct encodetron_3d_tilt_data *filter, uint32_t min_dim)
{
	obs_source_t *target = obs_filter_get_target(filter->context);
	uint32_t w = target ? obs_source_get_base_width(target) : 0;
	uint32_t h = target ? obs_source_get_base_height(target) : 0;
	float hz = fmaxf(0.0f, filter->extrude_depth * 22.0f) + 32.0f;
	float fw = (float)w + 32.0f;
	float fh = (float)h + 32.0f;
	uint32_t diag3d = (uint32_t)ceilf(sqrtf(fw * fw + fh * fh + hz * hz) * 1.25f);
	uint32_t out = diag3d > min_dim ? diag3d : min_dim;
	return out > 4096 ? 4096 : out;
}

static uint32_t tilt3d_get_width(void *data)
{
	struct encodetron_3d_tilt_data *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	uint32_t w = target ? obs_source_get_base_width(target) : 0;
	return tilt3d_calc_bound(filter, w);
}

static uint32_t tilt3d_get_height(void *data)
{
	struct encodetron_3d_tilt_data *filter = data;
	obs_source_t *target = obs_filter_get_target(filter->context);
	uint32_t h = target ? obs_source_get_base_height(target) : 0;
	return tilt3d_calc_bound(filter, h);
}

static void tilt3d_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	struct encodetron_3d_tilt_data *filter = data;

	obs_source_t *target = obs_filter_get_target(filter->context);
	if (!target)
		return;

	uint32_t bw = obs_source_get_base_width(target);
	uint32_t bh = obs_source_get_base_height(target);
	uint32_t ow = tilt3d_get_width(data);
	uint32_t oh = tilt3d_get_height(data);
	if (bw == 0 || bh == 0 || ow == 0 || oh == 0)
		return;

	if (!obs_source_process_filter_begin(filter->context, GS_RGBA, OBS_NO_DIRECT_RENDERING))
		return;

	const float deg2rad = 3.14159265358979323846f / 180.0f;
	float rx = filter->tilt_x_deg * deg2rad;
	float ry = filter->tilt_y_deg * deg2rad;
	float rz1 = filter->tilt_z1_deg * deg2rad;
	float rz2 = filter->tilt_z2_deg * deg2rad;

	float fbw = (float)bw;
	float fbh = (float)bh;
	float fow = (float)ow;
	float foh = (float)oh;
	float diag_len = sqrtf(fbw * fbw + fbh * fbh);
	if (!(diag_len >= 1.0f))
		diag_len = 1.0f;
	float dx = fbw / diag_len;
	float dy = fbh / diag_len;

	struct matrix4 rot;
	matrix4_identity(&rot);
	matrix4_rotate_aa4f(&rot, &rot, 1.0f, 0.0f, 0.0f, rx);
	matrix4_rotate_aa4f(&rot, &rot, 0.0f, 1.0f, 0.0f, ry);
	matrix4_rotate_aa4f(&rot, &rot, dx, -dy, 0.0f, rz1);
	matrix4_rotate_aa4f(&rot, &rot, dx, dy, 0.0f, rz2);

	if (filter->param_rot_mat)
		gs_effect_set_matrix4(filter->param_rot_mat, &rot);

	struct vec2 osz;
	vec2_set(&osz, fow, foh);
	if (filter->param_out_size)
		gs_effect_set_vec2(filter->param_out_size, &osz);

	struct vec2 isz;
	vec2_set(&isz, fbw, fbh);
	if (filter->param_in_size)
		gs_effect_set_vec2(filter->param_in_size, &isz);

	float hz_val = fmaxf(0.0f, filter->extrude_depth * 22.0f);
	float diag3d_len = sqrtf(fbw * fbw + fbh * fbh + hz_val * hz_val);
	if (filter->param_height_z)
		gs_effect_set_float(filter->param_height_z, hz_val);
	if (filter->param_persp_dist)
		gs_effect_set_float(filter->param_persp_dist, diag3d_len * 2.6f);

	gs_set_cull_mode(GS_NEITHER);
	obs_source_process_filter_end(filter->context, filter->effect, ow, oh);
	gs_set_cull_mode(GS_BACK);
}

static obs_properties_t *tilt3d_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();
	obs_properties_add_float_slider(props, "tilt_x", "3D Tilt X (Pitch)", 0.0, 360.0, 0.5);
	obs_properties_add_float_slider(props, "tilt_y", "3D Tilt Y (Yaw)", 0.0, 360.0, 0.5);
	obs_properties_add_float_slider(props, "tilt_z1", "3D Z1 (Diagonal 1)", 0.0, 360.0, 0.5);
	obs_properties_add_float_slider(props, "tilt_z2", "3D Z2 (Diagonal 2)", 0.0, 360.0, 0.5);
	obs_properties_add_float_slider(props, "extrude_depth", "3D Extrude Depth", 0.0, 40.0, 1.0);
	return props;
}

static void tilt3d_defaults(obs_data_t *settings)
{
	obs_data_set_default_double(settings, "tilt_x", 0.0);
	obs_data_set_default_double(settings, "tilt_y", 0.0);
	obs_data_set_default_double(settings, "tilt_z1", 0.0);
	obs_data_set_default_double(settings, "tilt_z2", 0.0);
	obs_data_set_default_double(settings, "extrude_depth", 8.0);
}

struct obs_source_info encodetron_3d_tilt_filter = {
	.id = "encodetron_3d_tilt_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO,
	.get_name = tilt3d_get_name,
	.create = tilt3d_create,
	.destroy = tilt3d_destroy,
	.get_width = tilt3d_get_width,
	.get_height = tilt3d_get_height,
	.video_render = tilt3d_render,
	.update = tilt3d_update,
	.get_properties = tilt3d_properties,
	.get_defaults = tilt3d_defaults,
};
