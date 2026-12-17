#include <obs-module.h>
#include <graphics/math-defs.h>
#include <math.h>

struct encodetron_3d_cube_data {
	obs_source_t *context;
	gs_effect_t *effect;
	gs_eparam_t *param_yaw;
	gs_eparam_t *param_pitch;
	gs_eparam_t *param_roll;
	gs_eparam_t *param_cam_dist;
	gs_eparam_t *param_aspect;
	gs_eparam_t *param_light;
	gs_eparam_t *param_edge;
	gs_eparam_t *param_tex_right;
	gs_eparam_t *param_tex_back;
	gs_eparam_t *param_tex_left;
	gs_eparam_t *param_tex_top;
	gs_eparam_t *param_tex_bottom;
	gs_eparam_t *param_has_right;
	gs_eparam_t *param_has_back;
	gs_eparam_t *param_has_left;
	gs_eparam_t *param_has_top;
	gs_eparam_t *param_has_bottom;

	obs_weak_source_t *src_right;
	obs_weak_source_t *src_back;
	obs_weak_source_t *src_left;
	obs_weak_source_t *src_top;
	obs_weak_source_t *src_bottom;

	gs_texrender_t *rt_right;
	gs_texrender_t *rt_back;
	gs_texrender_t *rt_left;
	gs_texrender_t *rt_top;
	gs_texrender_t *rt_bottom;

	float yaw_deg;
	float pitch_deg;
	float roll_deg;
	float cam_dist;
	float light_strength;
	float edge_glow;
	float auto_spin_speed;

	bool animating;
	float target_yaw;
	float target_pitch;
};

static const char *cube3d_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "3D Cube (6-Sided Live Scene Cube)";
}

static void update_side_source(obs_weak_source_t **weak_dst, const char *name)
{
	if (*weak_dst) {
		obs_weak_source_release(*weak_dst);
		*weak_dst = NULL;
	}
	if (name && *name) {
		obs_source_t *s = obs_get_source_by_name(name);
		if (s) {
			*weak_dst = obs_source_get_weak_source(s);
			obs_source_release(s);
		}
	}
}

static void cube3d_update(void *data, obs_data_t *settings)
{
	struct encodetron_3d_cube_data *f = data;
	if (!f->animating) {
		f->yaw_deg = (float)obs_data_get_double(settings, "yaw");
		f->pitch_deg = (float)obs_data_get_double(settings, "pitch");
	}
	f->roll_deg = (float)obs_data_get_double(settings, "roll");
	f->cam_dist = (float)obs_data_get_double(settings, "cam_dist");
	if (f->cam_dist < 1.35f)
		f->cam_dist = 2.45f;
	f->light_strength = (float)obs_data_get_double(settings, "light_strength");
	f->edge_glow = (float)obs_data_get_double(settings, "edge_glow");
	f->auto_spin_speed = (float)obs_data_get_double(settings, "auto_spin");

	update_side_source(&f->src_right, obs_data_get_string(settings, "face_right"));
	update_side_source(&f->src_back, obs_data_get_string(settings, "face_back"));
	update_side_source(&f->src_left, obs_data_get_string(settings, "face_left"));
	update_side_source(&f->src_top, obs_data_get_string(settings, "face_top"));
	update_side_source(&f->src_bottom, obs_data_get_string(settings, "face_bottom"));
}

static void *cube3d_create(obs_data_t *settings, obs_source_t *context)
{
	struct encodetron_3d_cube_data *f = bzalloc(sizeof(*f));
	f->context = context;

	char *effect_path = obs_module_file("encodetron_3d_cube.effect");
	obs_enter_graphics();
	f->effect = gs_effect_create_from_file(effect_path, NULL);
	if (f->effect) {
		f->param_yaw = gs_effect_get_param_by_name(f->effect, "yaw");
		f->param_pitch = gs_effect_get_param_by_name(f->effect, "pitch");
		f->param_roll = gs_effect_get_param_by_name(f->effect, "roll");
		f->param_cam_dist = gs_effect_get_param_by_name(f->effect, "cam_dist");
		f->param_aspect = gs_effect_get_param_by_name(f->effect, "aspect");
		f->param_light = gs_effect_get_param_by_name(f->effect, "light_strength");
		f->param_edge = gs_effect_get_param_by_name(f->effect, "edge_glow");
		f->param_tex_right = gs_effect_get_param_by_name(f->effect, "tex_right");
		f->param_tex_back = gs_effect_get_param_by_name(f->effect, "tex_back");
		f->param_tex_left = gs_effect_get_param_by_name(f->effect, "tex_left");
		f->param_tex_top = gs_effect_get_param_by_name(f->effect, "tex_top");
		f->param_tex_bottom = gs_effect_get_param_by_name(f->effect, "tex_bottom");
		f->param_has_right = gs_effect_get_param_by_name(f->effect, "has_right");
		f->param_has_back = gs_effect_get_param_by_name(f->effect, "has_back");
		f->param_has_left = gs_effect_get_param_by_name(f->effect, "has_left");
		f->param_has_top = gs_effect_get_param_by_name(f->effect, "has_top");
		f->param_has_bottom = gs_effect_get_param_by_name(f->effect, "has_bottom");
	}

	obs_leave_graphics();
	bfree(effect_path);

	if (!f->effect) {
		bfree(f);
		return NULL;
	}

	cube3d_update(f, settings);
	return f;
}

static void cube3d_destroy(void *data)
{
	struct encodetron_3d_cube_data *f = data;
	if (f->src_right) obs_weak_source_release(f->src_right);
	if (f->src_back) obs_weak_source_release(f->src_back);
	if (f->src_left) obs_weak_source_release(f->src_left);
	if (f->src_top) obs_weak_source_release(f->src_top);
	if (f->src_bottom) obs_weak_source_release(f->src_bottom);

	obs_enter_graphics();
	if (f->rt_right) gs_texrender_destroy(f->rt_right);
	if (f->rt_back) gs_texrender_destroy(f->rt_back);
	if (f->rt_left) gs_texrender_destroy(f->rt_left);
	if (f->rt_top) gs_texrender_destroy(f->rt_top);
	if (f->rt_bottom) gs_texrender_destroy(f->rt_bottom);
	if (f->effect) gs_effect_destroy(f->effect);
	obs_leave_graphics();
	bfree(f);
}

static void cube_rotate_inverse(float x, float y, float z, float yaw, float pitch, float roll, float *ox, float *oy, float *oz)
{
	float cr = cosf(-roll), sr = sinf(-roll);
	float x1 = x * cr - y * sr;
	float y1 = x * sr + y * cr;
	float z1 = z;

	float cp = cosf(-pitch), sp = sinf(-pitch);
	float x2 = x1;
	float y2 = y1 * cp - z1 * sp;
	float z2 = y1 * sp + z1 * cp;

	float cy = cosf(-yaw), sy = sinf(-yaw);
	*ox = x2 * cy + z2 * sy;
	*oy = y2;
	*oz = -x2 * sy + z2 * cy;
}

static gs_texture_t *render_side_to_tex(obs_weak_source_t *weak, gs_texrender_t **prt, bool face_visible, enum gs_color_format cube_fmt, uint32_t target_w, uint32_t target_h, obs_source_t *self_parent)
{
	if (!weak || !face_visible) {
		if (!weak && *prt) {
			gs_texrender_destroy(*prt);
			*prt = NULL;
		}
		return NULL;
	}
	if (*prt && gs_texrender_get_format(*prt) != cube_fmt) {
		gs_texrender_destroy(*prt);
		*prt = NULL;
	}
	if (!*prt)
		*prt = gs_texrender_create(cube_fmt, GS_ZS_NONE);
	gs_texrender_t *rt = *prt;
	if (!rt)
		return NULL;
	obs_source_t *src = obs_weak_source_get_source(weak);
	if (!src)
		return NULL;
	if (src == self_parent) {
		obs_source_release(src);
		return NULL;
	}

	uint32_t sw = obs_source_get_width(src);
	uint32_t sh = obs_source_get_height(src);
	if (sw == 0 || sh == 0) {
		sw = target_w;
		sh = target_h;
	}

	gs_texrender_reset(rt);
	if (gs_texrender_begin(rt, sw, sh)) {
		struct vec4 clear_col;
		vec4_set(&clear_col, 0.0f, 0.0f, 0.0f, 1.0f);
		gs_clear(GS_CLEAR_COLOR, &clear_col, 0.0f, 0);
		gs_ortho(0.0f, (float)sw, 0.0f, (float)sh, -100.0f, 100.0f);
		obs_source_video_render(src);
		gs_texrender_end(rt);
	}
	obs_source_release(src);
	return gs_texrender_get_texture(rt);
}

static void cube3d_tick(void *data, float seconds)
{
	struct encodetron_3d_cube_data *f = data;
	if (f->animating) {
		float dy = f->target_yaw - f->yaw_deg;
		float dp = f->target_pitch - f->pitch_deg;
		float step = fminf(1.0f, seconds * 8.0f);
		if (fabsf(dy) < 0.4f && fabsf(dp) < 0.4f) {
			f->yaw_deg = f->target_yaw;
			f->pitch_deg = f->target_pitch;
			f->animating = false;
			obs_data_t *st = obs_source_get_settings(f->context);
			obs_data_set_double(st, "yaw", f->yaw_deg);
			obs_data_set_double(st, "pitch", f->pitch_deg);
			obs_data_release(st);
		} else {
			f->yaw_deg += dy * step;
			f->pitch_deg += dp * step;
		}
	} else if (fabsf(f->auto_spin_speed) > 0.01f) {
		f->yaw_deg += f->auto_spin_speed * seconds;
		if (f->yaw_deg > 180.0f) f->yaw_deg -= 360.0f;
		if (f->yaw_deg < -180.0f) f->yaw_deg += 360.0f;
	}
}

static void cube3d_render(void *data, gs_effect_t *effect)
{
	UNUSED_PARAMETER(effect);
	struct encodetron_3d_cube_data *f = data;
	obs_source_t *parent = obs_filter_get_parent(f->context);
	uint32_t w = obs_source_get_base_width(parent);
	uint32_t h = obs_source_get_base_height(parent);
	if (w == 0 || h == 0) {
		w = 1920;
		h = 1080;
	}

	const float deg2rad = 3.14159265358979323846f / 180.0f;
	const float yaw_r = f->yaw_deg * deg2rad;
	const float pitch_r = f->pitch_deg * deg2rad;
	const float roll_r = f->roll_deg * deg2rad;
	const float aspect = (float)w / (float)h;
	const float pitch_w = fabsf(sinf(pitch_r));
	const float ext_z = aspect + (1.0f - aspect) * pitch_w;
	const float dist = ext_z + 1.35f + (f->cam_dist - 2.45f);
	float ro_x = 0.0f, ro_y = 0.0f, ro_z = dist;
	cube_rotate_inverse(0.0f, 0.0f, dist, yaw_r, pitch_r, roll_r, &ro_x, &ro_y, &ro_z);

	const bool vis_right = ro_x > aspect;
	const bool vis_back = ro_z < -ext_z;
	const bool vis_left = ro_x < -aspect;
	const bool vis_top = ro_y < -1.0f;
	const bool vis_bottom = ro_y > 1.0f;

	struct obs_video_info ovi;
	enum gs_color_format cube_fmt = GS_RGBA16F;
	if (obs_get_video_info(&ovi)) {
		if (ovi.render_precision == 32)
			cube_fmt = GS_RGBA32F;
		else if (ovi.render_precision == 8)
			cube_fmt = GS_RGBA;
	}

	gs_texture_t *tr = render_side_to_tex(f->src_right, &f->rt_right, vis_right, cube_fmt, w, h, parent);
	gs_texture_t *tb = render_side_to_tex(f->src_back, &f->rt_back, vis_back, cube_fmt, w, h, parent);
	gs_texture_t *tl = render_side_to_tex(f->src_left, &f->rt_left, vis_left, cube_fmt, w, h, parent);
	gs_texture_t *tt = render_side_to_tex(f->src_top, &f->rt_top, vis_top, cube_fmt, w, h, parent);
	gs_texture_t *tbot = render_side_to_tex(f->src_bottom, &f->rt_bottom, vis_bottom, cube_fmt, w, h, parent);

	if (!obs_source_process_filter_begin(f->context, cube_fmt, OBS_ALLOW_DIRECT_RENDERING))
		return;
	gs_effect_set_float(f->param_yaw, f->yaw_deg * deg2rad);
	gs_effect_set_float(f->param_pitch, f->pitch_deg * deg2rad);
	gs_effect_set_float(f->param_roll, f->roll_deg * deg2rad);
	gs_effect_set_float(f->param_cam_dist, f->cam_dist);
	gs_effect_set_float(f->param_aspect, (float)w / (float)h);
	gs_effect_set_float(f->param_light, f->light_strength);
	gs_effect_set_float(f->param_edge, f->edge_glow);

	gs_effect_set_int(f->param_has_right, tr ? 1 : 0);
	gs_effect_set_int(f->param_has_back, tb ? 1 : 0);
	gs_effect_set_int(f->param_has_left, tl ? 1 : 0);
	gs_effect_set_int(f->param_has_top, tt ? 1 : 0);
	gs_effect_set_int(f->param_has_bottom, tbot ? 1 : 0);
	if (tr) gs_effect_set_texture(f->param_tex_right, tr);
	if (tb) gs_effect_set_texture(f->param_tex_back, tb);
	if (tl) gs_effect_set_texture(f->param_tex_left, tl);
	if (tt) gs_effect_set_texture(f->param_tex_top, tt);
	if (tbot) gs_effect_set_texture(f->param_tex_bottom, tbot);

	obs_source_process_filter_end(f->context, f->effect, 0, 0);
}

static bool turn_front_cb(obs_properties_t *p, obs_property_t *prop, void *data)
{
	UNUSED_PARAMETER(p); UNUSED_PARAMETER(prop);
	struct encodetron_3d_cube_data *f = data;
	f->target_yaw = 0.0f; f->target_pitch = 0.0f; f->animating = true;
	return true;
}
static bool turn_right_cb(obs_properties_t *p, obs_property_t *prop, void *data)
{
	UNUSED_PARAMETER(p); UNUSED_PARAMETER(prop);
	struct encodetron_3d_cube_data *f = data;
	f->target_yaw = -90.0f; f->target_pitch = 0.0f; f->animating = true;
	return true;
}
static bool turn_back_cb(obs_properties_t *p, obs_property_t *prop, void *data)
{
	UNUSED_PARAMETER(p); UNUSED_PARAMETER(prop);
	struct encodetron_3d_cube_data *f = data;
	f->target_yaw = 180.0f; f->target_pitch = 0.0f; f->animating = true;
	return true;
}
static bool turn_left_cb(obs_properties_t *p, obs_property_t *prop, void *data)
{
	UNUSED_PARAMETER(p); UNUSED_PARAMETER(prop);
	struct encodetron_3d_cube_data *f = data;
f->target_yaw = 90.0f; f->target_pitch = 0.0f; f->animating = true;
return true;
}
static bool turn_top_cb(obs_properties_t *p, obs_property_t *prop, void *data)
{
UNUSED_PARAMETER(p); UNUSED_PARAMETER(prop);
struct encodetron_3d_cube_data *f = data;
f->target_yaw = 0.0f; f->target_pitch = -90.0f; f->animating = true;
return true;
}
static bool turn_bottom_cb(obs_properties_t *p, obs_property_t *prop, void *data)
{
UNUSED_PARAMETER(p); UNUSED_PARAMETER(prop);
struct encodetron_3d_cube_data *f = data;
f->target_yaw = 0.0f; f->target_pitch = 90.0f; f->animating = true;
return true;
}
static bool add_sources_to_list(void *param, obs_source_t *src)
{
obs_property_t *p = param;
uint32_t flags = obs_source_get_output_flags(src);
if ((flags & OBS_SOURCE_VIDEO) != 0) {
const char *name = obs_source_get_name(src);
if (name && *name)
obs_property_list_add_string(p, name, name);
}
return true;
}
static obs_properties_t *cube3d_properties(void *data)
{
UNUSED_PARAMETER(data);
obs_properties_t *props = obs_properties_create();
obs_properties_add_button2(props, "btn_front", "Wenden: Front (0°)", turn_front_cb, NULL);
obs_properties_add_button2(props, "btn_right", "Wenden: Rechts (+90°)", turn_right_cb, NULL);
obs_properties_add_button2(props, "btn_back", "Wenden: Hinten (180°)", turn_back_cb, NULL);
obs_properties_add_button2(props, "btn_left", "Wenden: Links (-90°)", turn_left_cb, NULL);
obs_properties_add_button2(props, "btn_top", "Wenden: Oben (+90° Pitch)", turn_top_cb, NULL);
obs_properties_add_button2(props, "btn_bottom", "Wenden: Unten (-90° Pitch)", turn_bottom_cb, NULL);
obs_properties_add_float_slider(props, "yaw", "3D Cube Yaw (Turn Left/Right)", -180.0, 180.0, 0.5);
obs_properties_add_float_slider(props, "pitch", "3D Cube Pitch (Tilt Up/Down)", -90.0, 90.0, 0.5);
obs_properties_add_float_slider(props, "roll", "3D Cube Roll", -180.0, 180.0, 0.5);
obs_properties_add_float_slider(props, "cam_dist", "3D Camera Distance (Zoom)", 1.4, 5.0, 0.05);
obs_properties_add_float_slider(props, "light_strength", "3D Shading & Lighting", 0.0, 1.0, 0.05);
obs_properties_add_float_slider(props, "edge_glow", "3D Edge Highlight", 0.0, 1.0, 0.05);
obs_properties_add_float_slider(props, "auto_spin", "Auto-Spin Speed (deg/s)", -90.0, 90.0, 1.0);
const char *ids[5] = {"face_right", "face_back", "face_left", "face_top", "face_bottom"};
const char *labels[5] = {
"Right Face (+90° Scene/Source)",
"Back Face (180° Scene/Source)",
"Left Face (-90° Scene/Source)",
"Top Face (Oben Scene/Source)",
"Bottom Face (Unten Scene/Source)"
};
for (int i = 0; i < 5; i++) {
obs_property_t *p = obs_properties_add_list(props, ids[i], labels[i], OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_STRING);
obs_property_list_add_string(p, "(Same as Front)", "");
obs_enum_scenes(add_sources_to_list, p);
obs_enum_sources(add_sources_to_list, p);
}
return props;
}
static void cube3d_defaults(obs_data_t *settings)
{
obs_data_set_default_double(settings, "yaw", 0.0);
obs_data_set_default_double(settings, "pitch", 0.0);
obs_data_set_default_double(settings, "roll", 0.0);
obs_data_set_default_double(settings, "cam_dist", 2.45);
obs_data_set_default_double(settings, "light_strength", 0.75);
obs_data_set_default_double(settings, "edge_glow", 0.35);
obs_data_set_default_double(settings, "auto_spin", 0.0);
obs_data_set_default_string(settings, "face_right", "");
obs_data_set_default_string(settings, "face_back", "");
obs_data_set_default_string(settings, "face_left", "");
obs_data_set_default_string(settings, "face_top", "");
obs_data_set_default_string(settings, "face_bottom", "");
}
struct obs_source_info encodetron_3d_cube_filter = {
.id = "encodetron_3d_cube_filter",
.type = OBS_SOURCE_TYPE_FILTER,
.output_flags = OBS_SOURCE_VIDEO,
.get_name = cube3d_get_name,
.create = cube3d_create,
.destroy = cube3d_destroy,
.video_tick = cube3d_tick,
.video_render = cube3d_render,
.update = cube3d_update,
.get_properties = cube3d_properties,
.get_defaults = cube3d_defaults,
};
