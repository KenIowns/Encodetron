#include <obs-module.h>
#include <util/platform.h>
#include <libavutil/avutil.h>
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>

#ifdef _WIN32
#define INITGUID
#include <dxgi.h>
#endif

#if !defined(_WIN32) && !defined(__APPLE__)
#include "vaapi-utils.h"

#define LIBAVUTIL_VAAPI_AVAILABLE
#endif

OBS_DECLARE_MODULE()
OBS_MODULE_USE_DEFAULT_LOCALE("obs-ffmpeg", "en-US")
MODULE_EXPORT const char *obs_module_description(void)
{
	return "FFmpeg based sources/outputs/encoders";
}

extern struct obs_source_info ffmpeg_source;
extern struct obs_output_info ffmpeg_output;
extern struct obs_output_info ffmpeg_muxer;
extern struct obs_output_info ffmpeg_mpegts_muxer;
extern struct obs_output_info replay_buffer;
extern struct obs_output_info ffmpeg_hls_muxer;
extern struct obs_encoder_info aac_encoder_info;
extern struct obs_encoder_info opus_encoder_info;
extern struct obs_encoder_info pcm_encoder_info;
extern struct obs_encoder_info pcm24_encoder_info;
extern struct obs_encoder_info pcm32_encoder_info;
extern struct obs_encoder_info alac_encoder_info;
extern struct obs_encoder_info flac_encoder_info;
extern struct obs_encoder_info openh264_encoder_info;
#ifdef ENABLE_FFMPEG_NVENC
extern struct obs_encoder_info h264_nvenc_encoder_info;
#ifdef ENABLE_HEVC
extern struct obs_encoder_info hevc_nvenc_encoder_info;
#endif
#endif
extern struct obs_encoder_info svt_av1_encoder_info;
extern struct obs_encoder_info aom_av1_encoder_info;
extern struct obs_encoder_info x265_encoder_info;
extern struct obs_encoder_info ffv1_encoder_info;
extern struct obs_encoder_info prores_encoder_info;
extern struct obs_encoder_info vvenc_encoder_info;
extern struct obs_encoder_info av1_vulkan_encoder_info;
extern struct obs_encoder_info hevc_vulkan_encoder_info;
extern struct obs_encoder_info h264_vulkan_encoder_info;


#ifdef LIBAVUTIL_VAAPI_AVAILABLE
extern struct obs_encoder_info h264_vaapi_encoder_info;
extern struct obs_encoder_info h264_vaapi_encoder_tex_info;
extern struct obs_encoder_info av1_vaapi_encoder_info;
extern struct obs_encoder_info av1_vaapi_encoder_tex_info;
#ifdef ENABLE_HEVC
extern struct obs_encoder_info hevc_vaapi_encoder_info;
extern struct obs_encoder_info hevc_vaapi_encoder_tex_info;
#endif
#endif

#ifdef ENABLE_FFMPEG_NVENC

static const char *nvenc_check_name = "nvenc_check";

static const int blacklisted_adapters[] = {
	0x1298, // GK208M [GeForce GT 720M]
	0x1140, // GF117M [GeForce 610M/710M/810M/820M / GT 620M/625M/630M/720M]
	0x1293, // GK208M [GeForce GT 730M]
	0x1290, // GK208M [GeForce GT 730M]
	0x0fe1, // GK107M [GeForce GT 730M]
	0x0fdf, // GK107M [GeForce GT 740M]
	0x1294, // GK208M [GeForce GT 740M]
	0x1292, // GK208M [GeForce GT 740M]
	0x0fe2, // GK107M [GeForce GT 745M]
	0x0fe3, // GK107M [GeForce GT 745M]
	0x1140, // GF117M [GeForce 610M/710M/810M/820M / GT 620M/625M/630M/720M]
	0x0fed, // GK107M [GeForce 820M]
	0x1340, // GM108M [GeForce 830M]
	0x1393, // GM107M [GeForce 840M]
	0x1341, // GM108M [GeForce 840M]
	0x1398, // GM107M [GeForce 845M]
	0x1390, // GM107M [GeForce 845M]
	0x1344, // GM108M [GeForce 845M]
	0x1299, // GK208BM [GeForce 920M]
	0x134f, // GM108M [GeForce 920MX]
	0x134e, // GM108M [GeForce 930MX]
	0x1349, // GM108M [GeForce 930M]
	0x1346, // GM108M [GeForce 930M]
	0x179c, // GM107 [GeForce 940MX]
	0x139c, // GM107M [GeForce 940M]
	0x1347, // GM108M [GeForce 940M]
	0x134d, // GM108M [GeForce 940MX]
	0x134b, // GM108M [GeForce 940MX]
	0x1399, // GM107M [GeForce 945M]
	0x1348, // GM108M [GeForce 945M / 945A]
	0x1d01, // GP108 [GeForce GT 1030]
	0x0fc5, // GK107 [GeForce GT 1030]
	0x174e, // GM108M [GeForce MX110]
	0x174d, // GM108M [GeForce MX130]
	0x1d10, // GP108M [GeForce MX150]
	0x1d12, // GP108M [GeForce MX150]
	0x1d11, // GP108M [GeForce MX230]
	0x1d13, // GP108M [GeForce MX250]
	0x1d52, // GP108BM [GeForce MX250]
	0x1c94, // GP107 [GeForce MX350]
	0x1c96, // GP107 [GeForce MX350]
	0x1f97, // TU117 [GeForce MX450]
	0x1f98, // TU117 [GeForce MX450]
	0x137b, // GM108GLM [Quadro M520 Mobile]
	0x1d33, // GP108GLM [Quadro P500 Mobile]
	0x137a, // GM108GLM [Quadro K620M / Quadro M500M]
};

static const size_t num_blacklisted = sizeof(blacklisted_adapters) / sizeof(blacklisted_adapters[0]);

static bool is_blacklisted(const int device_id)
{
	for (size_t i = 0; i < num_blacklisted; i++) {
		const int blacklisted_adapter = blacklisted_adapters[i];
		if (device_id == blacklisted_adapter) {
			return true;
		}
	}

	return false;
}

#ifdef _WIN32
typedef HRESULT(WINAPI *create_dxgi_proc)(const IID *, IDXGIFactory1 **);

static bool nvenc_device_available(void)
{
	static HMODULE dxgi = NULL;
	static create_dxgi_proc create = NULL;
	IDXGIFactory1 *factory;
	IDXGIAdapter1 *adapter;
	bool available = false;
	HRESULT hr;
	UINT i = 0;

	if (!dxgi) {
		dxgi = GetModuleHandleW(L"dxgi");
		if (!dxgi) {
			dxgi = LoadLibraryW(L"dxgi");
			if (!dxgi) {
				return true;
			}
		}
	}

	if (!create) {
		create = (create_dxgi_proc)GetProcAddress(dxgi, "CreateDXGIFactory1");
		if (!create) {
			return true;
		}
	}

	hr = create(&IID_IDXGIFactory1, &factory);
	if (FAILED(hr)) {
		return true;
	}

	while (factory->lpVtbl->EnumAdapters1(factory, i++, &adapter) == S_OK) {
		DXGI_ADAPTER_DESC desc;

		hr = adapter->lpVtbl->GetDesc(adapter, &desc);
		adapter->lpVtbl->Release(adapter);

		if (FAILED(hr)) {
			continue;
		}

		// 0x10de = NVIDIA Corporation
		if (desc.VendorId == 0x10de && !is_blacklisted(desc.DeviceId)) {
			available = true;
			goto finish;
		}
	}

finish:
	factory->lpVtbl->Release(factory);
	return available;
}
#endif

#if defined(__linux__)
static int get_id_from_sys(char *d_name, char *type)
{
	char file_name[1024];
	char *c;
	int id;

	snprintf(file_name, sizeof(file_name), "/sys/bus/pci/devices/%s/%s", d_name, type);
	if ((c = os_quick_read_utf8_file(file_name)) == NULL) {
		return -1;
	}
	id = strtol(c, NULL, 16);
	bfree(c);

	return id;
}

static bool nvenc_device_available(void)
{
	os_dir_t *dir;
	struct os_dirent *dirent;
	bool available = false;

	if ((dir = os_opendir("/sys/bus/pci/devices")) == NULL) {
		return true;
	}

	while ((dirent = os_readdir(dir)) != NULL) {
		int id;

		if (get_id_from_sys(dirent->d_name, "class") != 0x030000 &&
		    get_id_from_sys(dirent->d_name, "class") != 0x030200) { // 0x030000 = VGA compatible controller
									    // 0x030200 = 3D controller
			continue;
		}

		if (get_id_from_sys(dirent->d_name, "vendor") != 0x10de) { // 0x10de = NVIDIA Corporation
			continue;
		}

		if ((id = get_id_from_sys(dirent->d_name, "device")) > 0 && !is_blacklisted(id)) {
			available = true;
			break;
		}
	}

	os_closedir(dir);
	return available;
}
#endif

static bool nvenc_codec_exists(const char *name, const char *fallback)
{
	const AVCodec *nvenc = avcodec_find_encoder_by_name(name);
	if (!nvenc)
		nvenc = avcodec_find_encoder_by_name(fallback);

	return nvenc != NULL;
}

static bool nvenc_supported(bool *out_h264, bool *out_hevc)
{
	profile_start(nvenc_check_name);

	const bool h264 = nvenc_codec_exists("h264_nvenc", "nvenc_h264");
#ifdef ENABLE_HEVC
	const bool hevc = nvenc_codec_exists("hevc_nvenc", "nvenc_hevc");
#else
	const bool hevc = false;
#endif

	bool success = h264 || hevc;
	if (success) {
#ifdef _WIN32
		success = nvenc_device_available();
#elif defined(__linux__)
		success = nvenc_device_available();
		if (success) {
			void *const lib = os_dlopen("libnvidia-encode.so.1");
			success = lib != NULL;
			if (success)
				os_dlclose(lib);
		}
#else
		void *const lib = os_dlopen("libnvidia-encode.so.1");
		success = lib != NULL;
		if (success)
			os_dlclose(lib);
#endif

		if (success) {
			*out_h264 = h264;
			*out_hevc = hevc;
		}
	}

	profile_end(nvenc_check_name);
	return success;
}

#endif

#ifdef LIBAVUTIL_VAAPI_AVAILABLE
static bool h264_vaapi_supported(void)
{
	const AVCodec *vaenc = avcodec_find_encoder_by_name("h264_vaapi");

	if (!vaenc)
		return false;

	/* NOTE: If default device is NULL, it means there is no device
	 * that support H264. */
	return vaapi_get_h264_default_device() != NULL;
}

static bool av1_vaapi_supported(void)
{
	const AVCodec *vaenc = avcodec_find_encoder_by_name("av1_vaapi");

	if (!vaenc)
		return false;

	/* NOTE: If default device is NULL, it means there is no device
	 * that support AV1. */
	return vaapi_get_av1_default_device() != NULL;
}

#ifdef ENABLE_HEVC
static bool hevc_vaapi_supported(void)
{
	const AVCodec *vaenc = avcodec_find_encoder_by_name("hevc_vaapi");

	if (!vaenc)
		return false;

	/* NOTE: If default device is NULL, it means there is no device
	 * that support HEVC. */
	return vaapi_get_hevc_default_device() != NULL;
}
#endif
#endif

#if defined(_WIN32) && !defined(_M_ARM64)
extern void amf_load(void);
extern void amf_unload(void);
#endif

#if ENABLE_FFMPEG_LOGGING
extern void obs_ffmpeg_load_logging(void);
extern void obs_ffmpeg_unload_logging(void);
#endif

static void register_encoder_if_available(struct obs_encoder_info *info, const char *id)
{
	const AVCodec *c = avcodec_find_encoder_by_name(id);
	if (c) {
		obs_register_encoder(info);
	}
}


static const char *stub_amf_h264_name(void *u) { UNUSED_PARAMETER(u); return "AMD HW H.264 (AVC)"; }
static const char *stub_amf_hevc_name(void *u) { UNUSED_PARAMETER(u); return "AMD HW H.265 (HEVC)"; }
static const char *stub_amf_av1_name(void *u) { UNUSED_PARAMETER(u); return "AMD HW AV1"; }
static const char *stub_vaapi_h264_name(void *u) { UNUSED_PARAMETER(u); return "FFmpeg VAAPI H.264"; }
static const char *stub_vaapi_hevc_name(void *u) { UNUSED_PARAMETER(u); return "FFmpeg VAAPI HEVC"; }
static const char *stub_vaapi_av1_name(void *u) { UNUSED_PARAMETER(u); return "FFmpeg VAAPI AV1"; }
static const char *stub_vt_h264_name(void *u) { UNUSED_PARAMETER(u); return "Apple VT H264 Hardware Encoder"; }
static const char *stub_vt_hevc_name(void *u) { UNUSED_PARAMETER(u); return "Apple VT HEVC Hardware Encoder"; }
static const char *stub_vt_prores_name(void *u) { UNUSED_PARAMETER(u); return "Apple VT ProRes Hardware Encoder"; }

static void *stub_gpu_create(obs_data_t *settings, obs_encoder_t *encoder)
{
        UNUSED_PARAMETER(settings);
        obs_encoder_set_last_error(encoder, "No work possible as there is no compatible gpu");
        return NULL;
}
static void stub_gpu_destroy(void *data) { UNUSED_PARAMETER(data); }
static bool stub_gpu_encode(void *data, struct encoder_frame *frame, struct encoder_packet *packet, bool *received_packet)
{
        UNUSED_PARAMETER(data); UNUSED_PARAMETER(frame); UNUSED_PARAMETER(packet); UNUSED_PARAMETER(received_packet);
        return false;
}
static void stub_gpu_defaults(obs_data_t *settings)
{
        obs_data_set_default_int(settings, "bitrate", 6000);
        obs_data_set_default_int(settings, "gpu_target_qp", -1);
        obs_data_set_default_int(settings, "gpu_min_qp", -1);
        obs_data_set_default_int(settings, "gpu_max_qp", -1);
	obs_data_set_default_int(settings, "luma_qp_offset", 0);
	obs_data_set_default_int(settings, "chroma_qp_offset", 0);
}
static obs_properties_t *stub_gpu_properties(void *unused)
{
        UNUSED_PARAMETER(unused);
        obs_properties_t *props = obs_properties_create();
        obs_properties_add_int(props, "bitrate", "Bitrate", 50, 300000, 50);
        obs_property_t *p_tqp = obs_properties_add_int(props, "gpu_target_qp", "Target / Average QP (-1 = Default)", -1, 255, 1);
        obs_property_set_long_description(p_tqp, "Target / Average QP. Leave at -1 for encoder default.");
        obs_property_t *p_minqp = obs_properties_add_int(props, "gpu_min_qp", "Minimum QP (-1 = Default — Warning: Do not change unless needed)", -1, 255, 1);
        obs_property_set_long_description(p_minqp, "WARNING: Leave Minimum QP at -1 (Default). Changing Min/Max QP can cause severe bitrate spikes or artifacts — only adjust Target QP.");
        obs_property_t *p_maxqp = obs_properties_add_int(props, "gpu_max_qp", "Maximum QP (-1 = Default — Warning: Do not change unless needed)", -1, 255, 1);
        obs_property_set_long_description(p_maxqp, "WARNING: Leave Maximum QP at -1 (Default). Changing Min/Max QP can cause severe bitrate spikes or blockiness — only adjust Target QP.");
	obs_properties_add_int(props, "luma_qp_offset", "Luma QP Offset (0 = Default)", -12, 12, 1);
	obs_properties_add_int(props, "chroma_qp_offset", "Chroma QP Offset (0 = Default)", -12, 12, 1);
        return props;
}

#if !defined(_WIN32) || defined(_M_ARM64)
static struct obs_encoder_info stub_amf_h264_info = {
        .id = "h264_texture_amf", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_amf_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_amf_hevc_info = {
        .id = "h265_texture_amf", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_amf_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_amf_av1_info = {
        .id = "av1_texture_amf", .type = OBS_ENCODER_VIDEO, .codec = "av1",
        .get_name = stub_amf_av1_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
#endif

#ifndef LIBAVUTIL_VAAPI_AVAILABLE
static struct obs_encoder_info stub_vaapi_h264_info = {
        .id = "ffmpeg_vaapi", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_vaapi_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_vaapi_hevc_info = {
        .id = "hevc_ffmpeg_vaapi", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_vaapi_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_vaapi_av1_info = {
        .id = "av1_ffmpeg_vaapi", .type = OBS_ENCODER_VIDEO, .codec = "av1",
        .get_name = stub_vaapi_av1_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
#endif

#ifndef __APPLE__
static struct obs_encoder_info stub_vt_h264_info = {
        .id = "com.apple.videotoolbox.videoencoder.ave.avc", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_vt_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_vt_hevc_info = {
        .id = "com.apple.videotoolbox.videoencoder.ave.hevc", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_vt_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_vt_prores_info = {
        .id = "com.apple.videotoolbox.videoencoder.prores", .type = OBS_ENCODER_VIDEO, .codec = "prores",
        .get_name = stub_vt_prores_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
#endif


static const char *stub_nvenc_h264_name(void *u) { UNUSED_PARAMETER(u); return "NVIDIA NVENC H.264"; }
static const char *stub_nvenc_hevc_name(void *u) { UNUSED_PARAMETER(u); return "NVIDIA NVENC HEVC"; }
static const char *stub_nvenc_av1_name(void *u) { UNUSED_PARAMETER(u); return "NVIDIA NVENC AV1"; }
static const char *stub_qsv_h264_name(void *u) { UNUSED_PARAMETER(u); return "QuickSync H.264"; }
static const char *stub_qsv_hevc_name(void *u) { UNUSED_PARAMETER(u); return "QuickSync HEVC"; }
static const char *stub_qsv_av1_name(void *u) { UNUSED_PARAMETER(u); return "QuickSync AV1"; }
static const char *stub_v4l2_h264_name(void *u) { UNUSED_PARAMETER(u); return "V4L2 M2M H.264 Hardware"; }
static const char *stub_v4l2_hevc_name(void *u) { UNUSED_PARAMETER(u); return "V4L2 M2M HEVC Hardware"; }
static const char *stub_rkmpp_h264_name(void *u) { UNUSED_PARAMETER(u); return "Rockchip MPP H.264 Hardware"; }
static const char *stub_rkmpp_hevc_name(void *u) { UNUSED_PARAMETER(u); return "Rockchip MPP HEVC Hardware"; }
static const char *stub_mc_h264_name(void *u) { UNUSED_PARAMETER(u); return "MediaCodec H.264 Hardware"; }
static const char *stub_mc_hevc_name(void *u) { UNUSED_PARAMETER(u); return "MediaCodec HEVC Hardware"; }
static const char *stub_mc_av1_name(void *u) { UNUSED_PARAMETER(u); return "MediaCodec AV1 Hardware"; }

#ifdef __APPLE__
static struct obs_encoder_info stub_nvenc_h264_info = {
        .id = "obs_nvenc_h264_tex", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_nvenc_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_nvenc_hevc_info = {
        .id = "obs_nvenc_hevc_tex", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_nvenc_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_nvenc_av1_info = {
        .id = "obs_nvenc_av1_tex", .type = OBS_ENCODER_VIDEO, .codec = "av1",
        .get_name = stub_nvenc_av1_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_qsv_h264_info = {
        .id = "obs_qsv11_v2", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_qsv_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_qsv_hevc_info = {
        .id = "obs_qsv11_hevc", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_qsv_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_qsv_av1_info = {
        .id = "obs_qsv11_av1", .type = OBS_ENCODER_VIDEO, .codec = "av1",
        .get_name = stub_qsv_av1_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
#endif

static struct obs_encoder_info stub_v4l2_h264_info = {
        .id = "ffmpeg_h264_v4l2m2m", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_v4l2_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_v4l2_hevc_info = {
        .id = "ffmpeg_hevc_v4l2m2m", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_v4l2_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_rkmpp_h264_info = {
        .id = "ffmpeg_h264_rkmpp", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_rkmpp_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_rkmpp_hevc_info = {
        .id = "ffmpeg_hevc_rkmpp", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_rkmpp_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_mc_h264_info = {
        .id = "ffmpeg_h264_mediacodec", .type = OBS_ENCODER_VIDEO, .codec = "h264",
        .get_name = stub_mc_h264_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_mc_hevc_info = {
        .id = "ffmpeg_hevc_mediacodec", .type = OBS_ENCODER_VIDEO, .codec = "hevc",
        .get_name = stub_mc_hevc_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};
static struct obs_encoder_info stub_mc_av1_info = {
        .id = "ffmpeg_av1_mediacodec", .type = OBS_ENCODER_VIDEO, .codec = "av1",
        .get_name = stub_mc_av1_name, .create = stub_gpu_create, .destroy = stub_gpu_destroy,
        .encode = stub_gpu_encode, .get_defaults = stub_gpu_defaults, .get_properties = stub_gpu_properties,
};

bool obs_module_load(void)
{
	obs_register_source(&ffmpeg_source);
	obs_register_output(&ffmpeg_output);
	obs_register_output(&ffmpeg_muxer);
	obs_register_output(&ffmpeg_mpegts_muxer);
	obs_register_output(&ffmpeg_hls_muxer);
	obs_register_output(&replay_buffer);
	obs_register_encoder(&aac_encoder_info);
	register_encoder_if_available(&openh264_encoder_info, "libopenh264");
	register_encoder_if_available(&svt_av1_encoder_info, "libsvtav1");
	register_encoder_if_available(&aom_av1_encoder_info, "libaom-av1");
	register_encoder_if_available(&x265_encoder_info, "libx265");
	register_encoder_if_available(&ffv1_encoder_info, "ffv1");
	register_encoder_if_available(&prores_encoder_info, "prores_ks");
	obs_register_encoder(&vvenc_encoder_info);
	register_encoder_if_available(&av1_vulkan_encoder_info, "av1_vulkan");
	register_encoder_if_available(&hevc_vulkan_encoder_info, "hevc_vulkan");
	register_encoder_if_available(&h264_vulkan_encoder_info, "h264_vulkan");

	obs_register_encoder(&opus_encoder_info);
	obs_register_encoder(&pcm_encoder_info);
	obs_register_encoder(&pcm24_encoder_info);
	obs_register_encoder(&pcm32_encoder_info);
	obs_register_encoder(&alac_encoder_info);
	obs_register_encoder(&flac_encoder_info);
#ifdef ENABLE_FFMPEG_NVENC
	bool h264 = false;
	bool hevc = false;
	if (nvenc_supported(&h264, &hevc)) {
		blog(LOG_INFO, "NVENC supported");

		if (h264)
			obs_register_encoder(&h264_nvenc_encoder_info);
#ifdef ENABLE_HEVC
		if (hevc)
			obs_register_encoder(&hevc_nvenc_encoder_info);
#endif
	}
#endif

#if defined(_WIN32) && !defined(_M_ARM64)
        amf_load();
#else
        obs_register_encoder(&stub_amf_h264_info);
        obs_register_encoder(&stub_amf_hevc_info);
        obs_register_encoder(&stub_amf_av1_info);
#endif

#ifndef LIBAVUTIL_VAAPI_AVAILABLE
        obs_register_encoder(&stub_vaapi_h264_info);
        obs_register_encoder(&stub_vaapi_hevc_info);
        obs_register_encoder(&stub_vaapi_av1_info);
#endif

#ifndef __APPLE__
        obs_register_encoder(&stub_vt_h264_info);
        obs_register_encoder(&stub_vt_hevc_info);
        obs_register_encoder(&stub_vt_prores_info);
#else
        obs_register_encoder(&stub_nvenc_h264_info);
        obs_register_encoder(&stub_nvenc_hevc_info);
        obs_register_encoder(&stub_nvenc_av1_info);
        obs_register_encoder(&stub_qsv_h264_info);
        obs_register_encoder(&stub_qsv_hevc_info);
        obs_register_encoder(&stub_qsv_av1_info);
#endif
        obs_register_encoder(&stub_v4l2_h264_info);
        obs_register_encoder(&stub_v4l2_hevc_info);
        obs_register_encoder(&stub_rkmpp_h264_info);
        obs_register_encoder(&stub_rkmpp_hevc_info);
        obs_register_encoder(&stub_mc_h264_info);
        obs_register_encoder(&stub_mc_hevc_info);
        obs_register_encoder(&stub_mc_av1_info);

#ifdef LIBAVUTIL_VAAPI_AVAILABLE
	const char *libva_env = getenv("LIBVA_DRIVER_NAME");
	if (!!libva_env)
		blog(LOG_WARNING, "LIBVA_DRIVER_NAME variable is set,"
				  " this could prevent FFmpeg VAAPI from working correctly");

	if (true) {
		blog(LOG_INFO, "FFmpeg VAAPI H264 encoding supported");
		obs_register_encoder(&h264_vaapi_encoder_info);
		obs_register_encoder(&h264_vaapi_encoder_tex_info);
	} else {
		blog(LOG_INFO, "FFmpeg VAAPI H264 encoding not supported");
	}

	if (true) {
		blog(LOG_INFO, "FFmpeg VAAPI AV1 encoding supported");
		obs_register_encoder(&av1_vaapi_encoder_info);
		obs_register_encoder(&av1_vaapi_encoder_tex_info);
	} else {
		blog(LOG_INFO, "FFmpeg VAAPI AV1 encoding not supported");
	}

#ifdef ENABLE_HEVC
	if (true) {
		blog(LOG_INFO, "FFmpeg VAAPI HEVC encoding supported");
		obs_register_encoder(&hevc_vaapi_encoder_info);
		obs_register_encoder(&hevc_vaapi_encoder_tex_info);
	} else {
		blog(LOG_INFO, "FFmpeg VAAPI HEVC encoding not supported");
	}
#endif
#endif

#if ENABLE_FFMPEG_LOGGING
	obs_ffmpeg_load_logging();
#endif
	return true;
}

void obs_module_unload(void)
{
#if ENABLE_FFMPEG_LOGGING
	obs_ffmpeg_unload_logging();
#endif

#if defined(_WIN32) && !defined(_M_ARM64)
	amf_unload();
#endif
}
