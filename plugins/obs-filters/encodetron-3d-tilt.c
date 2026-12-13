#include <obs-module.h>
#include <graphics/math-defs.h>
#include <math.h>

struct encodetron_3d_tilt_data {
	obs_source_t *context;
	gs_effect_t *effect;
	gs_eparam_t *param_tilt_x;
	gs_eparam_t *param_tilt_y;
	gs_eparam_t *param_fov;
	float tilt_x_deg;
	float tilt_y_deg;
	float fov;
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
	filter->fov = (float)obs_data_get_double(settings, "fov");
	if (filter->fov < 1.1f)
		filter->fov = 2.2f;
}

static void *tilt3d_create(obs_data_t *settings, obs_source_t *context)
{
	struct encodetron_3d_tilt_data *filter = bzalloc(sizeof(*filter));
	filter->context = context;

	char *effect_path = obs_module_file("encodetron_3d_tilt.effect");
	obs_enter_graphics();
	filter->effect = gs_effect_create_from_file(effect_path, NULL);
	if (filter->effect) {
		filter->param_tilt_x = gs_effect_get_param_by_name(filter->effect, "tilt_x");
		filter->param_tilt_y = gs_effect_get_param_by_name(filter->effect, "tilt_y");
		filter->param_fov = gs_effect_get_param_by_name(filter->effect, "fov_dist");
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
	gs_effect_destroy(filter->effect);
	obs_leave_graphics();
	bfree(filter);
}

static void tilt3d_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	struct encodetron_3d_tilt_data *filter = data;

	if (!obs_source_process_filter_begin(filter->context, GS_RGBA, OBS_ALLOW_DIRECT_RENDERING))
		return;

	const float deg2rad = 3.14159265358979323846f / 180.0f;
	gs_effect_set_float(filter->param_tilt_x, filter->tilt_x_deg * deg2rad);
	gs_effect_set_float(filter->param_tilt_y, filter->tilt_y_deg * deg2rad);
	gs_effect_set_float(filter->param_fov, filter->fov);

	obs_source_process_filter_end(filter->context, filter->effect, 0, 0);
}

static obs_properties_t *tilt3d_properties(void *data)
{
	UNUSED_PARAMETER(data);
	obs_properties_t *props = obs_properties_create();
	obs_properties_add_float_slider(props, "tilt_x", "3D Tilt X (Pitch)", -75.0, 75.0, 0.5);
	obs_properties_add_float_slider(props, "tilt_y", "3D Tilt Y (Yaw)", -75.0, 75.0, 0.5);
	obs_properties_add_float_slider(props, "fov", "Perspective Depth", 1.2, 6.0, 0.1);
	return props;
}

static void tilt3d_defaults(obs_data_t *settings)
{
	obs_data_set_default_double(settings, "tilt_x", 0.0);
	obs_data_set_default_double(settings, "tilt_y", 0.0);
	obs_data_set_default_double(settings, "fov", 2.2);
}

struct obs_source_info encodetron_3d_tilt_filter = {
	.id = "encodetron_3d_tilt_filter",
	.type = OBS_SOURCE_TYPE_FILTER,
	.output_flags = OBS_SOURCE_VIDEO,
	.get_name = tilt3d_get_name,
	.create = tilt3d_create,
	.destroy = tilt3d_destroy,
	.video_render = tilt3d_render,
	.update = tilt3d_update,
	.get_properties = tilt3d_properties,
	.get_defaults = tilt3d_defaults,
};
