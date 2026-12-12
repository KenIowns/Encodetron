#include <obs-module.h>
#include <graphics/graphics.h>
#include <graphics/vec2.h>
#include <graphics/vec4.h>
#include <util/platform.h>
#include <util/dstr.h>
#include <util/threading.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#ifdef _WIN32
#include <windows.h>
#endif
#include "onnxruntime_c_api.h"

typedef const OrtApiBase *(ORT_API_CALL *OrtGetApiBaseFn)(void);
typedef OrtStatus *(ORT_API_CALL *OrtAppendDmlFn)(OrtSessionOptions *options, int device_id);
typedef OrtStatus *(ORT_API_CALL *OrtAppendCoreMLFn)(OrtSessionOptions *options, uint32_t coreml_flags);

#define AI_W 192
#define AI_H 192

struct bg_removal_data {
	obs_source_t *context;
	gs_effect_t *effect;
	gs_texrender_t *texrender;
	gs_stagesurf_t *stagesurf;
	gs_texture_t *mask_tex;

	uint8_t *mask_curr;
	uint8_t *mask_prev;
	uint8_t *mask_shared;
	uint8_t *rgba_work;
	float *tensor_in;

	void *ort_lib;
	const OrtApi *ort;
	OrtEnv *ort_env;
	OrtSessionOptions *ort_opts;
	OrtSession *ort_session;
	OrtMemoryInfo *ort_mem;
	int model_w;
	int model_h;
	bool model_nhwc;
	char input_name[64];
	char output_name[64];
	char loaded_model[512];
	char active_backend[64];

	pthread_t ai_thread;
	pthread_mutex_t ai_mutex;
	os_event_t *ai_event;
        os_event_t *ai_done_event;
	volatile bool ai_stop;
	bool ai_thread_ok;
	bool frame_pending;
	bool mask_updated;

	char model_path[512];
	int gpu_backend;
	int bg_mode;
	float threshold;
	float feather;
	float temporal_smooth;
	float blur_radius;
	float spill_reduce;
	float low_light_boost;
	float mask_expand;
	uint32_t bg_color;
	bool initialized_prev;
};

static const char *bg_removal_get_name(void *unused)
{
	UNUSED_PARAMETER(unused);
	return "AI Background Removal (All GPUs)";
}

static void unload_ort_session(struct bg_removal_data *d)
{
	if (!d->ort)
		return;
	if (d->ort_session) {
		d->ort->ReleaseSession(d->ort_session);
		d->ort_session = NULL;
	}
	if (d->ort_opts) {
		d->ort->ReleaseSessionOptions(d->ort_opts);
		d->ort_opts = NULL;
	}
	d->loaded_model[0] = 0;
}

static void find_default_model_path(char *out, size_t out_sz)
{
        out[0] = 0;
#ifdef _WIN32
        char exe_dir[512] = {0};
        GetModuleFileNameA(NULL, exe_dir, sizeof(exe_dir));
        char *sl = strrchr(exe_dir, 92);
        if (sl) {
                *sl = 0;
                snprintf(out, out_sz, "%s\\modnet_photographic_portrait_matting.onnx", exe_dir);
                if (os_file_exists(out)) return;
                snprintf(out, out_sz, "%s\\..\\..\\data\\obs-plugins\\obs-filters\\modnet_photographic_portrait_matting.onnx", exe_dir);
                if (os_file_exists(out)) return;
                out[0] = 0;
        }
#endif
	char *mod_file = obs_module_file("modnet_photographic_portrait_matting.onnx");
	if (mod_file) {
		if (os_file_exists(mod_file)) {
			snprintf(out, out_sz, "%s", mod_file);
			bfree(mod_file);
			return;
		}
		bfree(mod_file);
	}
	char *cfg_dir = obs_module_config_path("modnet_photographic_portrait_matting.onnx");
	if (cfg_dir) {
		if (os_file_exists(cfg_dir)) {
			snprintf(out, out_sz, "%s", cfg_dir);
			bfree(cfg_dir);
			return;
		}
		bfree(cfg_dir);
	}
#ifndef _WIN32
	const char *cands[4] = {
		"/opt/encodetron/share/obs/obs-plugins/obs-filters/modnet_photographic_portrait_matting.onnx",
		"/usr/share/obs/obs-plugins/obs-filters/modnet_photographic_portrait_matting.onnx",
		"/opt/homebrew/share/encodetron/modnet_photographic_portrait_matting.onnx",
		NULL
	};
	for (int i = 0; cands[i]; i++) {
		if (os_file_exists(cands[i])) {
			snprintf(out, out_sz, "%s", cands[i]);
			return;
		}
	}
#endif
}

static void init_ort_runtime(struct bg_removal_data *d)
{
	if (d->ort)
		return;
#ifdef _WIN32
	char exe_ort[512] = {0}; GetModuleFileNameA(NULL, exe_ort, sizeof(exe_ort)); char *sl = strrchr(exe_ort, 92); if (sl) snprintf(sl + 1, sizeof(exe_ort) - (size_t)(sl + 1 - exe_ort), "onnxruntime.dll"); char *bin_ort = bstrdup(exe_ort);
	char *mod_ort = obs_module_file("onnxruntime.dll");
	const char *libs[4] = {bin_ort, mod_ort, "onnxruntime.dll", NULL};
#elif defined(__APPLE__)
	const char *libs[4] = {"@executable_path/../Frameworks/libonnxruntime.dylib", "libonnxruntime.dylib", "/opt/homebrew/lib/libonnxruntime.dylib", "/usr/local/lib/libonnxruntime.dylib", NULL};
#else
	const char *libs[4] = {"libonnxruntime.so", "/opt/encodetron/lib/libonnxruntime.so", "/usr/lib/libonnxruntime.so", NULL};
#endif
	for (int i = 0; libs[i]; i++) {
		d->ort_lib = os_dlopen(libs[i]);
		if (d->ort_lib)
			break;
	}
#ifdef _WIN32
	bfree(bin_ort);
	bfree(mod_ort);
#endif
	if (!d->ort_lib) {
		snprintf(d->active_backend, sizeof(d->active_backend), "GPU Guided Shader (Built-in)");
		return;
	}
	OrtGetApiBaseFn get_base = (OrtGetApiBaseFn)os_dlsym(d->ort_lib, "OrtGetApiBase");
	if (!get_base)
		return;
	const OrtApiBase *base = get_base();
	if (!base)
		return;
	d->ort = base->GetApi(ORT_API_VERSION);
	if (!d->ort)
		d->ort = base->GetApi(14);
	if (!d->ort)
		return;
	OrtStatus *st = d->ort->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "EncodetronBGRemoval", &d->ort_env);
	if (st) {
		d->ort->ReleaseStatus(st);
		d->ort = NULL;
		return;
	}
	st = d->ort->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &d->ort_mem);
	if (st) {
		d->ort->ReleaseStatus(st);
		d->ort = NULL;
	}
}

static void try_load_ort_model(struct bg_removal_data *d)
{
	char path[512] = {0};
	if (d->model_path[0] && os_file_exists(d->model_path))
		snprintf(path, sizeof(path), "%s", d->model_path);
	else
		find_default_model_path(path, sizeof(path));

	if (!path[0]) {
		unload_ort_session(d);
		snprintf(d->active_backend, sizeof(d->active_backend), "GPU Guided Matting (No ONNX file)");
		return;
	}
	init_ort_runtime(d);
	if (!d->ort || !d->ort_env) {
		snprintf(d->active_backend, sizeof(d->active_backend), "GPU Guided Matting (No ORT lib)");
		return;
	}
	if (d->ort_session && strcmp(d->loaded_model, path) == 0)
		return;

	unload_ort_session(d);
	OrtStatus *st = d->ort->CreateSessionOptions(&d->ort_opts);
	if (st) {
		d->ort->ReleaseStatus(st);
		return;
	}
	if (d->ort->SetIntraOpNumThreads) {
		OrtStatus *s1 = d->ort->SetIntraOpNumThreads(d->ort_opts, 8);
		if (s1)
			d->ort->ReleaseStatus(s1);
	}
	if (d->ort->DisableMemPattern) { OrtStatus *sm = d->ort->DisableMemPattern(d->ort_opts); if (sm) d->ort->ReleaseStatus(sm); }
	if (d->ort->SetSessionGraphOptimizationLevel) {
		OrtStatus *s2 = d->ort->SetSessionGraphOptimizationLevel(d->ort_opts, 99);
		if (s2)
			d->ort->ReleaseStatus(s2);
	}

	bool gpu_attached = false;
#ifdef __APPLE__
	if (d->gpu_backend == 0 || d->gpu_backend == 5) {
		OrtAppendCoreMLFn cm_fn = (OrtAppendCoreMLFn)os_dlsym(d->ort_lib, "OrtSessionOptionsAppendExecutionProvider_CoreML");
		if (cm_fn) {
			st = cm_fn(d->ort_opts, 0);
			if (!st) {
				gpu_attached = true;
				snprintf(d->active_backend, sizeof(d->active_backend), "Apple CoreML / Metal GPU");
			} else {
				d->ort->ReleaseStatus(st);
			}
		}
	}
#endif
	if (!gpu_attached && (d->gpu_backend == 0 || d->gpu_backend == 1) && d->ort->SessionOptionsAppendExecutionProvider_CUDA) {
		OrtCUDAProviderOptions cuda_o;
		memset(&cuda_o, 0, sizeof(cuda_o));
		st = d->ort->SessionOptionsAppendExecutionProvider_CUDA(d->ort_opts, &cuda_o);
		if (!st) {
			gpu_attached = true;
			snprintf(d->active_backend, sizeof(d->active_backend), "NVIDIA CUDA GPU");
		} else {
			d->ort->ReleaseStatus(st);
		}
	}
#ifdef _WIN32
	if (!gpu_attached && (d->gpu_backend == 0 || d->gpu_backend == 2)) {
		OrtAppendDmlFn dml_fn = (OrtAppendDmlFn)os_dlsym(d->ort_lib, "OrtSessionOptionsAppendExecutionProvider_DML");
		if (dml_fn) {
			st = dml_fn(d->ort_opts, 0);
			if (!st) {
				gpu_attached = true;
				snprintf(d->active_backend, sizeof(d->active_backend), "DirectML GPU (AMD/Intel/NVIDIA)");
			} else {
				d->ort->ReleaseStatus(st);
			}
		}
	}
#endif
	if (!gpu_attached && (d->gpu_backend == 0 || d->gpu_backend == 3) && d->ort->SessionOptionsAppendExecutionProvider_ROCM) {
		OrtROCMProviderOptions rocm_o;
		memset(&rocm_o, 0, sizeof(rocm_o));
		st = d->ort->SessionOptionsAppendExecutionProvider_ROCM(d->ort_opts, &rocm_o);
		if (!st) {
			gpu_attached = true;
			snprintf(d->active_backend, sizeof(d->active_backend), "AMD ROCm GPU");
		} else {
			d->ort->ReleaseStatus(st);
		}
	}
	if (!gpu_attached && (d->gpu_backend == 0 || d->gpu_backend == 4) && d->ort->SessionOptionsAppendExecutionProvider_OpenVINO) {
		OrtOpenVINOProviderOptions ov_o;
		memset(&ov_o, 0, sizeof(ov_o));
		st = d->ort->SessionOptionsAppendExecutionProvider_OpenVINO(d->ort_opts, &ov_o);
		if (!st) {
			gpu_attached = true;
			snprintf(d->active_backend, sizeof(d->active_backend), "Intel OpenVINO GPU");
		} else {
			d->ort->ReleaseStatus(st);
		}
	}
	if (!gpu_attached)
		snprintf(d->active_backend, sizeof(d->active_backend), "ONNX Real-Time Engine (Async 60+ FPS)");

#ifdef _WIN32
	wchar_t wpath[512] = {0};
	os_utf8_to_wcs(path, 0, wpath, 512);
	st = d->ort->CreateSession(d->ort_env, wpath, d->ort_opts, &d->ort_session);
#else
	st = d->ort->CreateSession(d->ort_env, path, d->ort_opts, &d->ort_session);
#endif
	if (st) {
		d->ort->ReleaseStatus(st);
		unload_ort_session(d);
		snprintf(d->active_backend, sizeof(d->active_backend), "GPU Guided Matting (Fallback)");
		return;
	}

	snprintf(d->input_name, sizeof(d->input_name), "input");
	snprintf(d->output_name, sizeof(d->output_name), "output");
	OrtAllocator *alloc = NULL;
	if (d->ort->GetAllocatorWithDefaultOptions && d->ort->SessionGetInputName && d->ort->SessionGetOutputName) {
		if (!d->ort->GetAllocatorWithDefaultOptions(&alloc) && alloc) {
			char *in_n = NULL;
			char *out_n = NULL;
			if (!d->ort->SessionGetInputName(d->ort_session, 0, alloc, &in_n) && in_n)
snprintf(d->input_name, sizeof(d->input_name), "%s", in_n);
if (!d->ort->SessionGetOutputName(d->ort_session, 0, alloc, &out_n) && out_n)
snprintf(d->output_name, sizeof(d->output_name), "%s", out_n);
}
}
d->model_w = AI_W;
d->model_h = AI_H;
d->model_nhwc = false;
if (d->ort->SessionGetInputTypeInfo && d->ort->CastTypeInfoToTensorInfo && d->ort->GetDimensionsCount && d->ort->GetDimensions) {
OrtTypeInfo *tinfo = NULL;
if (!d->ort->SessionGetInputTypeInfo(d->ort_session, 0, &tinfo) && tinfo) {
const OrtTensorTypeAndShapeInfo *sinfo = NULL;
if (!d->ort->CastTypeInfoToTensorInfo(tinfo, &sinfo) && sinfo) {
size_t ndims = 0;
OrtStatus *sd1 = d->ort->GetDimensionsCount(sinfo, &ndims); if (sd1) d->ort->ReleaseStatus(sd1);
if (ndims == 4) {
int64_t dims[4] = {0};
OrtStatus *sd2 = d->ort->GetDimensions(sinfo, dims, 4); if (sd2) d->ort->ReleaseStatus(sd2);
if (dims[3] == 3) {
d->model_nhwc = true;
if (dims[1] > 32 && dims[1] <= 1024)
d->model_h = (int)dims[1];
if (dims[2] > 32 && dims[2] <= 1024)
d->model_w = (int)dims[2];
} else {
d->model_nhwc = false;
if (dims[2] > 32 && dims[2] <= 1024)
d->model_h = (int)dims[2];
if (dims[3] > 32 && dims[3] <= 1024)
d->model_w = (int)dims[3];
}
}
}
if (d->ort->ReleaseTypeInfo)
d->ort->ReleaseTypeInfo(tinfo);
}
}
snprintf(d->loaded_model, sizeof(d->loaded_model), "%s", path);
}
static void compute_builtin_portrait_mask(const uint8_t *rgba, uint32_t linesize, uint8_t *out_mask)
{
float bg_r = 0.0f, bg_g = 0.0f, bg_b = 0.0f;
int border_cnt = 0;
for (int y = 0; y < AI_H; y++) {
const uint8_t *row = rgba + (size_t)y * linesize;
for (int x = 0; x < AI_W; x++) {
if (x < 10 || x >= AI_W - 10 || y < 8) {
bg_r += row[x * 4 + 0];
bg_g += row[x * 4 + 1];
bg_b += row[x * 4 + 2];
border_cnt++;
}
}
}
if (border_cnt > 0) {
bg_r /= (float)border_cnt;
bg_g /= (float)border_cnt;
bg_b /= (float)border_cnt;
}
for (int y = 0; y < AI_H; y++) {
const uint8_t *row = rgba + (size_t)y * linesize;
float ny = (float)y / (float)(AI_H - 1);
for (int x = 0; x < AI_W; x++) {
float nx = ((float)x / (float)(AI_W - 1)) * 2.0f - 1.0f;
float r = (float)row[x * 4 + 0];
float g = (float)row[x * 4 + 1];
float b = (float)row[x * 4 + 2];
float head_d = (nx * nx) / 0.16f + ((ny - 0.34f) * (ny - 0.34f)) / 0.14f;
float torso_d = (nx * nx) / 0.48f + ((ny - 0.85f) * (ny - 0.85f)) / 0.28f;
float prior = fmaxf(expf(-head_d * 0.80f), expf(-torso_d * 0.80f));
float dr = (r - bg_r) / 255.0f;
float dg = (g - bg_g) / 255.0f;
float db = (b - bg_b) / 255.0f;
float diff = sqrtf(dr * dr + dg * dg + db * db);
float score = prior * 0.60f + fminf(1.0f, diff * 1.85f) * 0.40f;
if (score < 0.0f) score = 0.0f;
if (score > 1.0f) score = 1.0f;
out_mask[y * AI_W + x] = (uint8_t)(score * 255.0f);
}
}
}
static void run_onnx_inference(struct bg_removal_data *d, const uint8_t *rgba, uint32_t linesize)
{
const int mw = (d->model_w > 0) ? d->model_w : AI_W;
const int mh = (d->model_h > 0) ? d->model_h : AI_H;
const size_t plane = (size_t)mw * (size_t)mh;
float gamma_lift = 1.0f - 0.28f * d->low_light_boost;
if (gamma_lift < 0.68f)
gamma_lift = 0.68f;
for (int y = 0; y < mh; y++) {
int sy = (y * AI_H) / mh;
const uint8_t *row = rgba + (size_t)sy * linesize;
for (int x = 0; x < mw; x++) {
int sx = (x * AI_W) / mw;
float b = (float)row[sx * 4 + 0] / 255.0f;
float g = (float)row[sx * 4 + 1] / 255.0f;
float r = (float)row[sx * 4 + 2] / 255.0f;
if (d->low_light_boost > 0.01f) {
r = powf(fminf(1.0f, fmaxf(0.0f, r)), gamma_lift);
g = powf(fminf(1.0f, fmaxf(0.0f, g)), gamma_lift);
b = powf(fminf(1.0f, fmaxf(0.0f, b)), gamma_lift);
}
size_t pix = (size_t)y * (size_t)mw + (size_t)x;
if (d->model_nhwc) {
d->tensor_in[pix * 3 + 0] = r;
d->tensor_in[pix * 3 + 1] = g;
d->tensor_in[pix * 3 + 2] = b;
} else {
d->tensor_in[0 * plane + pix] = r * 2.0f - 1.0f;
d->tensor_in[1 * plane + pix] = g * 2.0f - 1.0f;
d->tensor_in[2 * plane + pix] = b * 2.0f - 1.0f;
}
}
}
int64_t shape[4];
if (d->model_nhwc) {
shape[0] = 1;
shape[1] = mh;
shape[2] = mw;
shape[3] = 3;
} else {
shape[0] = 1;
shape[1] = 3;
shape[2] = mh;
shape[3] = mw;
}
OrtValue *in_val = NULL;
OrtValue *out_val = NULL;
OrtStatus *st = d->ort->CreateTensorWithDataAsOrtValue(
d->ort_mem, d->tensor_in, 3 * plane * sizeof(float),
shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &in_val);
if (st || !in_val) {
if (st)
d->ort->ReleaseStatus(st);
compute_builtin_portrait_mask(rgba, linesize, d->mask_curr);
return;
}
const char *in_names[1] = {d->input_name};
const char *out_names[1] = {d->output_name};
const OrtValue *inputs[1] = {in_val};
st = d->ort->Run(d->ort_session, NULL, in_names, inputs, 1, out_names, 1, &out_val);
if (st || !out_val) {
if (st)
d->ort->ReleaseStatus(st);
d->ort->ReleaseValue(in_val);
compute_builtin_portrait_mask(rgba, linesize, d->mask_curr);
return;
}
float *out_ptr = NULL;
if (!d->ort->GetTensorMutableData(out_val, (void **)&out_ptr) && out_ptr) {
		int rad = (d->mask_expand > 0.55f) ? 2 : ((d->mask_expand > 0.10f) ? 1 : 0);
		for (int y = 0; y < AI_H; y++) {
			int my = (y * mh) / AI_H;
			for (int x = 0; x < AI_W; x++) {
				int mx = (x * mw) / AI_W;
				float v = out_ptr[(size_t)my * (size_t)mw + (size_t)mx];
				if (rad > 0) {
					float vmax = v;
					for (int dy = -rad; dy <= rad; dy++) {
						int yy = my + dy;
						if (yy < 0 || yy >= mh) continue;
						for (int dx = -rad; dx <= rad; dx++) {
							int xx = mx + dx;
							if (xx < 0 || xx >= mw) continue;
							float nv = out_ptr[(size_t)yy * (size_t)mw + (size_t)xx];
							if (nv > vmax) vmax = nv;
						}
					}
					v = v * (1.0f - d->mask_expand) + vmax * d->mask_expand;
				}
				if (v < 0.95f && my > 8 && my < mh - 8 && mx > 8 && mx < mw - 8) {
					float top_m = 0.0f, bot_m = 0.0f, left_m = 0.0f, right_m = 0.0f;
					int span_y = (mh * 14) / 256;
					int span_x = (mw * 14) / 256;
					for (int k = 1; k <= span_y; k++) {
						if (my - k >= 0) top_m = fmaxf(top_m, out_ptr[(size_t)(my - k) * (size_t)mw + (size_t)mx]);
						if (my + k < mh) bot_m = fmaxf(bot_m, out_ptr[(size_t)(my + k) * (size_t)mw + (size_t)mx]);
					}
					for (int k = 1; k <= span_x; k++) {
						if (mx - k >= 0) left_m = fmaxf(left_m, out_ptr[(size_t)my * (size_t)mw + (size_t)(mx - k)]);
						if (mx + k < mw) right_m = fmaxf(right_m, out_ptr[(size_t)my * (size_t)mw + (size_t)(mx + k)]);
					}
					float enclosed = fminf(fminf(top_m, bot_m), fminf(left_m, right_m));
					if (enclosed > 0.55f && v < enclosed)
						v = enclosed;
				}
				if (v < 0.0f) v = 0.0f;
				if (v > 1.0f) v = 1.0f;
				d->mask_curr[(size_t)y * AI_W + (size_t)x] = (uint8_t)(v * 255.0f);
			}
		}
	}
d->ort->ReleaseValue(out_val);
d->ort->ReleaseValue(in_val);
}
static void *ai_worker_thread(void *param)
{
struct bg_removal_data *d = param;
while (!d->ai_stop) {
os_event_wait(d->ai_event);
if (d->ai_stop)
break;
pthread_mutex_lock(&d->ai_mutex);
bool has_frame = d->frame_pending;
pthread_mutex_unlock(&d->ai_mutex);
if (!has_frame)
continue;
if (d->ort_session && d->gpu_backend != 6)
run_onnx_inference(d, d->rgba_work, AI_W * 4);
else
compute_builtin_portrait_mask(d->rgba_work, AI_W * 4, d->mask_curr);
pthread_mutex_lock(&d->ai_mutex);
memcpy(d->mask_shared, d->mask_curr, AI_W * AI_H);
d->frame_pending = false;
d->mask_updated = true;
pthread_mutex_unlock(&d->ai_mutex);
}
return NULL;
}
static void bg_removal_update(void *data, obs_data_t *settings)
{
struct bg_removal_data *d = data;
pthread_mutex_lock(&d->ai_mutex);
const char *mp = obs_data_get_string(settings, "model_path");
snprintf(d->model_path, sizeof(d->model_path), "%s", mp ? mp : "");
d->gpu_backend = (int)obs_data_get_int(settings, "gpu_backend");
d->bg_mode = (int)obs_data_get_int(settings, "bg_mode");
d->threshold = (float)obs_data_get_double(settings, "threshold");
d->feather = (float)obs_data_get_double(settings, "feather");
d->temporal_smooth = (float)obs_data_get_double(settings, "temporal_smooth");
d->blur_radius = (float)obs_data_get_double(settings, "blur_radius");
d->spill_reduce = (float)obs_data_get_double(settings, "spill_reduce");
d->low_light_boost = (float)obs_data_get_double(settings, "low_light_boost");
d->mask_expand = (float)obs_data_get_double(settings, "mask_expand");
d->bg_color = (uint32_t)obs_data_get_int(settings, "bg_color");
try_load_ort_model(d);
pthread_mutex_unlock(&d->ai_mutex);
}
static void bg_removal_defaults(obs_data_t *settings)
{
obs_data_set_default_int(settings, "gpu_backend", 0);
obs_data_set_default_int(settings, "bg_mode", 0);
obs_data_set_default_double(settings, "threshold", 0.48);
obs_data_set_default_double(settings, "feather", 0.16);
obs_data_set_default_double(settings, "temporal_smooth", 0.0);
obs_data_set_default_double(settings, "blur_radius", 18.0);
obs_data_set_default_double(settings, "spill_reduce", 0.45);
obs_data_set_default_double(settings, "low_light_boost", 0.65);
obs_data_set_default_double(settings, "mask_expand", 0.20);
obs_data_set_default_int(settings, "bg_color", 0xFF00FF00);
}
static obs_properties_t *bg_removal_properties(void *data)
{
struct bg_removal_data *d = data;
obs_properties_t *props = obs_properties_create();
obs_property_t *p_gpu = obs_properties_add_list(props, "gpu_backend", "GPU Acceleration", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
obs_property_list_add_int(p_gpu, "Auto (All GPUs: CUDA / DirectML / CoreML / ROCm / OpenVINO)", 0);
obs_property_list_add_int(p_gpu, "NVIDIA CUDA", 1);
obs_property_list_add_int(p_gpu, "DirectML (Windows: AMD / Intel / NVIDIA)", 2);
obs_property_list_add_int(p_gpu, "AMD ROCm (Linux)", 3);
obs_property_list_add_int(p_gpu, "Intel OpenVINO (Arc / Iris Xe)", 4);
obs_property_list_add_int(p_gpu, "Apple CoreML / Metal (macOS)", 5);
obs_property_list_add_int(p_gpu, "CPU / Built-in GPU Shader", 6);
obs_property_t *p_mode = obs_properties_add_list(props, "bg_mode", "Background Mode", OBS_COMBO_TYPE_LIST, OBS_COMBO_FORMAT_INT);
obs_property_list_add_int(p_mode, "Transparent (Alpha Cutout)", 0);
obs_property_list_add_int(p_mode, "DSLR Bokeh Blur", 1);
obs_property_list_add_int(p_mode, "Solid Studio Color", 2);
obs_properties_add_float_slider(props, "threshold", "Segmentation Threshold", 0.05, 0.95, 0.01);
obs_properties_add_float_slider(props, "feather", "Hair Edge Feathering", 0.01, 0.60, 0.01);
obs_properties_add_float_slider(props, "temporal_smooth", "Temporal Stabilization (Anti-Flicker)", 0.0, 0.85, 0.01);
obs_properties_add_float_slider(props, "blur_radius", "Bokeh Blur Strength", 2.0, 40.0, 0.5);
obs_properties_add_float_slider(props, "low_light_boost", "Dark Room / Low-Light AI Boost", 0.0, 1.0, 0.05);
obs_properties_add_float_slider(props, "mask_expand", "Hair & Forehead Contour Recovery", 0.0, 1.0, 0.05);
obs_properties_add_float_slider(props, "spill_reduce", "Edge Decontamination", 0.0, 1.0, 0.05);
obs_properties_add_color_alpha(props, "bg_color", "Solid Background Color");
obs_properties_add_path(props, "model_path", "ONNX Portrait Model (.onnx)", OBS_PATH_FILE, "ONNX Model (.onnx);;All Files (.*)", NULL);
if (d && d->active_backend[0])
obs_properties_add_text(props, "backend_info", d->active_backend, OBS_TEXT_INFO);
return props;
}
static void *bg_removal_create(obs_data_t *settings, obs_source_t *context)
{
struct bg_removal_data *d = bzalloc(sizeof(struct bg_removal_data));
d->context = context;
d->mask_curr = bzalloc(AI_W * AI_H);
d->mask_prev = bzalloc(AI_W * AI_H);
d->mask_shared = bzalloc(AI_W * AI_H);
d->rgba_work = bzalloc(AI_W * AI_H * 4);
d->tensor_in = bzalloc(3 * 1024 * 1024 * sizeof(float));
pthread_mutex_init(&d->ai_mutex, NULL);
os_event_init(&d->ai_event, OS_EVENT_TYPE_AUTO);
        os_event_init(&d->ai_done_event, OS_EVENT_TYPE_AUTO);
char *effect_path = obs_module_file("background_removal.effect");
obs_enter_graphics();
if (effect_path)
d->effect = gs_effect_create_from_file(effect_path, NULL);
d->texrender = gs_texrender_create(GS_BGRA, GS_ZS_NONE);
d->stagesurf = gs_stagesurface_create(AI_W, AI_H, GS_BGRA);
d->mask_tex = gs_texture_create(AI_W, AI_H, GS_R8, 1, NULL, GS_DYNAMIC);
obs_leave_graphics();
bfree(effect_path);
bg_removal_update(d, settings);
if (pthread_create(&d->ai_thread, NULL, ai_worker_thread, d) == 0)
d->ai_thread_ok = true;
return d;
}
static void bg_removal_destroy(void *data)
{
struct bg_removal_data *d = data;
if (!d)
return;
d->ai_stop = true;
if (d->ai_event)
os_event_signal(d->ai_event);
if (d->ai_thread_ok)
pthread_join(d->ai_thread, NULL);
if (d->ai_event)
os_event_destroy(d->ai_event);
pthread_mutex_destroy(&d->ai_mutex);
unload_ort_session(d);
if (d->ort) {
if (d->ort_mem)
d->ort->ReleaseMemoryInfo(d->ort_mem);
if (d->ort_env)
d->ort->ReleaseEnv(d->ort_env);
}
if (d->ort_lib)
os_dlclose(d->ort_lib);
obs_enter_graphics();
if (d->mask_tex)
gs_texture_destroy(d->mask_tex);
if (d->stagesurf)
gs_stagesurface_destroy(d->stagesurf);
if (d->texrender)
gs_texrender_destroy(d->texrender);
if (d->effect)
gs_effect_destroy(d->effect);
obs_leave_graphics();
bfree(d->mask_curr);
bfree(d->mask_prev);
bfree(d->mask_shared);
bfree(d->rgba_work);
bfree(d->tensor_in);
bfree(d);
}
static void bg_removal_video_render(void *data, gs_effect_t *effect)
{
UNUSED_PARAMETER(effect);
struct bg_removal_data *d = data;
obs_source_t *target = obs_filter_get_target(d->context);
obs_source_t *parent = obs_filter_get_parent(d->context);
if (!target || !parent || !d->effect) {
obs_source_skip_video_filter(d->context);
return;
}
uint32_t cx = obs_source_get_base_width(target);
uint32_t cy = obs_source_get_base_height(target);
if (cx == 0 || cy == 0) {
obs_source_skip_video_filter(d->context);
return;
}
gs_texrender_reset(d->texrender);
if (gs_texrender_begin(d->texrender, AI_W, AI_H)) {
struct vec4 clear_color;
vec4_zero(&clear_color);
gs_clear(GS_CLEAR_COLOR, &clear_color, 0.0f, 0);
gs_ortho(0.0f, (float)cx, 0.0f, (float)cy, -100.0f, 100.0f);
if (obs_source_process_filter_begin(d->context, GS_RGBA, OBS_NO_DIRECT_RENDERING)) {
obs_source_process_filter_end(d->context, obs_get_base_effect(OBS_EFFECT_DEFAULT), cx, cy);
}
gs_texrender_end(d->texrender);
}
gs_texture_t *small_tex = gs_texrender_get_texture(d->texrender);
if (small_tex && d->stagesurf) {
gs_stage_texture(d->stagesurf, small_tex);
uint8_t *mapped = NULL;
uint32_t linesize = 0;
if (gs_stagesurface_map(d->stagesurf, &mapped, &linesize)) {
pthread_mutex_lock(&d->ai_mutex);
for (int y = 0; y < AI_H; y++) {
memcpy(d->rgba_work + (size_t)y * AI_W * 4, mapped + (size_t)y * linesize, AI_W * 4);
}
d->frame_pending = true;
os_event_signal(d->ai_event);
pthread_mutex_unlock(&d->ai_mutex);
if (d->ai_done_event)
os_event_timedwait(d->ai_done_event, 25);
gs_stagesurface_unmap(d->stagesurf);
}
pthread_mutex_lock(&d->ai_mutex);
if (d->mask_updated) {
if (!d->initialized_prev) {
memcpy(d->mask_prev, d->mask_shared, AI_W * AI_H);
d->initialized_prev = true;
} else {
for (size_t i = 0; i < AI_W * AI_H; i++) {
float curr = (float)d->mask_shared[i];
float prev = (float)d->mask_prev[i];
if (curr <= prev || d->temporal_smooth <= 0.001f) {
d->mask_prev[i] = (uint8_t)curr;
} else {
float delta = (curr - prev) * (1.0f / 255.0f);
float motion_keep = 1.0f - delta * 12.0f;
if (motion_keep < 0.0f) motion_keep = 0.0f;
float eff_smooth = d->temporal_smooth * motion_keep;
d->mask_prev[i] = (uint8_t)((1.0f - eff_smooth) * curr + eff_smooth * prev + 0.5f);
}
}
}
d->mask_updated = false;
if (d->mask_tex)
gs_texture_set_image(d->mask_tex, d->mask_prev, AI_W, false);
}
pthread_mutex_unlock(&d->ai_mutex);
}
if (!obs_source_process_filter_begin(d->context, GS_RGBA, OBS_NO_DIRECT_RENDERING))
return;
struct vec2 tsize = {1.0f / (float)cx, 1.0f / (float)cy};
struct vec4 bg_v4;
vec4_from_rgba(&bg_v4, d->bg_color);
gs_effect_set_texture(gs_effect_get_param_by_name(d->effect, "mask_tex"), d->mask_tex);
gs_effect_set_vec2(gs_effect_get_param_by_name(d->effect, "texel_size"), &tsize);
gs_effect_set_float(gs_effect_get_param_by_name(d->effect, "threshold"), d->threshold);
gs_effect_set_float(gs_effect_get_param_by_name(d->effect, "feather"), d->feather);
gs_effect_set_float(gs_effect_get_param_by_name(d->effect, "blur_radius"), d->blur_radius);
gs_effect_set_float(gs_effect_get_param_by_name(d->effect, "spill_reduce"), d->spill_reduce);
gs_effect_set_vec4(gs_effect_get_param_by_name(d->effect, "bg_color"), &bg_v4);
gs_effect_set_int(gs_effect_get_param_by_name(d->effect, "bg_mode"), d->bg_mode);
obs_source_process_filter_end(d->context, d->effect, cx, cy);
}
struct obs_source_info background_removal_filter = {
.id = "encodetron_background_removal",
.type = OBS_SOURCE_TYPE_FILTER,
.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_SRGB,
.get_name = bg_removal_get_name,
.create = bg_removal_create,
.destroy = bg_removal_destroy,
.update = bg_removal_update,
.get_defaults = bg_removal_defaults,
.get_properties = bg_removal_properties,
.video_render = bg_removal_video_render,
};

