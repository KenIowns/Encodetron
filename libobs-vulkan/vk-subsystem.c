#include "vk-internal.h"

#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <util/darray.h>
#include <graphics/graphics.h>
#include <graphics/graphics-internal.h>
#include <graphics/matrix3.h>
#include <graphics/matrix4.h>
#include <graphics/vec2.h>
#include <graphics/vec3.h>
#include <graphics/vec4.h>
#include <graphics/effect-parser.h>

#ifdef _WIN32
#define VK_CALL __stdcall
#else
#define VK_CALL
#endif

typedef uint32_t VkFlags;
typedef uint64_t VkDeviceSize;
typedef struct VkInstance_T *VkInstance;
typedef struct VkPhysicalDevice_T *VkPhysicalDevice;
typedef struct VkDevice_T *VkDevice;
typedef struct VkQueue_T *VkQueue;
typedef uint64_t VkDeviceMemory;
typedef uint64_t VkBuffer;
typedef uint64_t VkShaderModule;
typedef void (VK_CALL *PFN_vkVoidFunction)(void);

typedef struct { int sType; const void *pNext; const char *pApplicationName; uint32_t applicationVersion; const char *pEngineName; uint32_t engineVersion; uint32_t apiVersion; } VkApplicationInfo;
typedef struct { int sType; const void *pNext; VkFlags flags; const VkApplicationInfo *pApplicationInfo; uint32_t enabledLayerCount; const char *const *ppEnabledLayerNames; uint32_t enabledExtensionCount; const char *const *ppEnabledExtensionNames; } VkInstanceCreateInfo;
typedef struct { uint32_t apiVersion; uint32_t driverVersion; uint32_t vendorID; uint32_t deviceID; int deviceType; char deviceName[256]; uint8_t pipelineCacheUUID[16]; uint8_t limits[504]; uint8_t sparseProperties[20]; } VkPhysicalDeviceProperties;
typedef struct { VkFlags propertyFlags; uint32_t heapIndex; } VkMemoryType;
typedef struct { VkDeviceSize size; VkFlags flags; } VkMemoryHeap;
typedef struct { uint32_t memoryTypeCount; VkMemoryType memoryTypes[32]; uint32_t memoryHeapCount; VkMemoryHeap memoryHeaps[16]; } VkPhysicalDeviceMemoryProperties;
typedef struct { int sType; const void *pNext; VkFlags flags; uint32_t queueFamilyIndex; uint32_t queueCount; const float *pQueuePriorities; } VkDeviceQueueCreateInfo;
typedef struct { int sType; const void *pNext; VkFlags flags; uint32_t queueCreateInfoCount; const VkDeviceQueueCreateInfo *pQueueCreateInfos; uint32_t enabledLayerCount; const char *const *ppEnabledLayerNames; uint32_t enabledExtensionCount; const char *const *ppEnabledExtensionNames; const void *pEnabledFeatures; } VkDeviceCreateInfo;
typedef struct { int sType; const void *pNext; VkFlags flags; VkDeviceSize size; VkFlags usage; int sharingMode; uint32_t queueFamilyIndexCount; const uint32_t *pQueueFamilyIndices; } VkBufferCreateInfo;
typedef struct { int sType; const void *pNext; VkDeviceSize allocationSize; uint32_t memoryTypeIndex; } VkMemoryAllocateInfo;
typedef struct { VkDeviceSize size; VkDeviceSize alignment; uint32_t memoryTypeBits; } VkMemoryRequirements;

typedef PFN_vkVoidFunction (VK_CALL *PFN_vkGetInstanceProcAddr)(VkInstance, const char *);
typedef int (VK_CALL *PFN_vkCreateInstance)(const VkInstanceCreateInfo *, const void *, VkInstance *);
typedef void (VK_CALL *PFN_vkDestroyInstance)(VkInstance, const void *);
typedef int (VK_CALL *PFN_vkEnumeratePhysicalDevices)(VkInstance, uint32_t *, VkPhysicalDevice *);
typedef void (VK_CALL *PFN_vkGetPhysicalDeviceProperties)(VkPhysicalDevice, VkPhysicalDeviceProperties *);
typedef void (VK_CALL *PFN_vkGetPhysicalDeviceMemoryProperties)(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *);
typedef int (VK_CALL *PFN_vkCreateDevice)(VkPhysicalDevice, const VkDeviceCreateInfo *, const void *, VkDevice *);
typedef void (VK_CALL *PFN_vkDestroyDevice)(VkDevice, const void *);
typedef void (VK_CALL *PFN_vkGetDeviceQueue)(VkDevice, uint32_t, uint32_t, VkQueue *);
typedef int (VK_CALL *PFN_vkCreateBuffer)(VkDevice, const VkBufferCreateInfo *, const void *, VkBuffer *);
typedef void (VK_CALL *PFN_vkDestroyBuffer)(VkDevice, VkBuffer, const void *);
typedef void (VK_CALL *PFN_vkGetBufferMemoryRequirements)(VkDevice, VkBuffer, VkMemoryRequirements *);
typedef int (VK_CALL *PFN_vkAllocateMemory)(VkDevice, const VkMemoryAllocateInfo *, const void *, VkDeviceMemory *);
typedef void (VK_CALL *PFN_vkFreeMemory)(VkDevice, VkDeviceMemory, const void *);
typedef int (VK_CALL *PFN_vkBindBufferMemory)(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize);
typedef int (VK_CALL *PFN_vkMapMemory)(VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkFlags, void **);
typedef void (VK_CALL *PFN_vkUnmapMemory)(VkDevice, VkDeviceMemory);
typedef int (VK_CALL *PFN_vkDeviceWaitIdle)(VkDevice);

static void *vk_lib = NULL;
static PFN_vkGetInstanceProcAddr pfn_vkGetInstanceProcAddr = NULL;
static char vk_gpu_name[256] = "Vulkan GPU";
static char vk_driver_ver[64] = "Vulkan 1.3";
static uint64_t vk_dmem_kb = 0, vk_smem_kb = 0;

struct gs_device {
        VkInstance instance; VkPhysicalDevice phys; VkDevice dev; VkQueue queue;
        VkPhysicalDeviceMemoryProperties mem_props;
        PFN_vkDestroyInstance vkDestroyInstance; PFN_vkCreateBuffer vkCreateBuffer; PFN_vkDestroyBuffer vkDestroyBuffer;
        PFN_vkGetBufferMemoryRequirements vkGetBufferMemoryRequirements; PFN_vkAllocateMemory vkAllocateMemory;
        PFN_vkFreeMemory vkFreeMemory; PFN_vkBindBufferMemory vkBindBufferMemory;
        PFN_vkMapMemory vkMapMemory; PFN_vkUnmapMemory vkUnmapMemory;
        PFN_vkDeviceWaitIdle vkDeviceWaitIdle; PFN_vkDestroyDevice vkDestroyDevice;
        uint32_t width, height; enum gs_color_space color_space; struct gs_rect viewport, scissor;
        bool scissor_enabled, srgb_enabled; enum gs_cull_mode cull_mode;
        struct gs_texture *cur_textures[GS_MAX_TEXTURES]; struct gs_sampler_state *cur_samplers[GS_MAX_TEXTURES];
        struct gs_vertex_buffer *cur_vb; struct gs_index_buffer *cur_ib;
        struct gs_shader *cur_vs, *cur_ps; struct gs_texture *cur_rt;
        struct gs_zstencil_buffer *cur_zs; struct gs_swap_chain *cur_swap;
        struct matrix4 cur_proj; DARRAY(struct matrix4) proj_stack;
};

struct gs_swap_chain { gs_device_t *device; struct gs_init_data info; uint8_t *fb_buf; size_t fb_size; };
struct gs_texture { gs_device_t *device; enum gs_texture_type type; enum gs_color_format format; uint32_t width, height, depth, levels, flags, linesize; size_t size; uint8_t *host_buf; VkBuffer vk_buf; VkDeviceMemory vk_mem; };
struct gs_stage_surface { gs_device_t *device; enum gs_color_format format; uint32_t width, height, linesize; size_t size; uint8_t *host_buf; VkBuffer vk_buf; VkDeviceMemory vk_mem; };
struct gs_zstencil_buffer { gs_device_t *device; enum gs_zstencil_format format; uint32_t width, height; };
struct gs_sampler_state { gs_device_t *device; struct gs_sampler_info info; };
struct gs_shader_param { gs_device_t *device; char *name; enum gs_shader_param_type type; int texture_id; void *cur_val; size_t cur_size; void *def_val; size_t def_size; };
struct gs_shader { gs_device_t *device; enum gs_shader_type type; DARRAY(struct gs_shader_param *) params; gs_sparam_t *viewproj, *world; int next_tex; };
struct gs_vertex_buffer { gs_device_t *device; struct gs_vb_data *data; uint32_t flags; };
struct gs_index_buffer { gs_device_t *device; enum gs_index_type type; void *data; size_t num; uint32_t flags; };
struct gs_timer { uint64_t start_ns, end_ns; };
struct gs_timer_range { uint64_t start_ns, end_ns; };
static uint32_t vk_bpp(enum gs_color_format fmt)
{
        switch (fmt) {
        case GS_A8: case GS_R8: return 1;
        case GS_R8G8: case GS_R16: return 2;
        case GS_RGBA16: case GS_RGBA16F: case GS_RG32F: return 8;
        case GS_RGBA32F: return 16;
        default: return 4;
        }
}
static bool vk_alloc_host_buffer(gs_device_t *dev, size_t size, VkBuffer *out_buf, VkDeviceMemory *out_mem, uint8_t **out_ptr)
{
        *out_buf = 0; *out_mem = 0; if (size == 0) size = 64;
        *out_ptr = bzalloc(size);
        if (!dev || !dev->dev || !dev->vkCreateBuffer || !dev->vkAllocateMemory || !dev->vkMapMemory) return *out_ptr != NULL;
        VkBufferCreateInfo bci = {12, NULL, 0, (VkDeviceSize)size, 0x3, 0, 0, NULL};
        if (dev->vkCreateBuffer(dev->dev, &bci, NULL, out_buf) != 0) return *out_ptr != NULL;
        VkMemoryRequirements req = {0}; dev->vkGetBufferMemoryRequirements(dev->dev, *out_buf, &req);
        uint32_t mem_idx = UINT32_MAX;
        for (uint32_t i = 0; i < dev->mem_props.memoryTypeCount; i++)
                if ((req.memoryTypeBits & (1u << i)) && (dev->mem_props.memoryTypes[i].propertyFlags & 0x6) == 0x6) { mem_idx = i; break; }
        if (mem_idx == UINT32_MAX) { dev->vkDestroyBuffer(dev->dev, *out_buf, NULL); *out_buf = 0; return *out_ptr != NULL; }
        VkMemoryAllocateInfo mai = {5, NULL, req.size, mem_idx};
        if (dev->vkAllocateMemory(dev->dev, &mai, NULL, out_mem) != 0) { dev->vkDestroyBuffer(dev->dev, *out_buf, NULL); *out_buf = 0; return *out_ptr != NULL; }
        dev->vkBindBufferMemory(dev->dev, *out_buf, *out_mem, 0);
        void *mapped = NULL;
        if (dev->vkMapMemory(dev->dev, *out_mem, 0, req.size, 0, &mapped) == 0 && mapped) { bfree(*out_ptr); *out_ptr = (uint8_t *)mapped; }
        return *out_ptr != NULL;
}
static void vk_free_host_buffer(gs_device_t *dev, VkBuffer buf, VkDeviceMemory mem, uint8_t *ptr)
{
        if (dev && dev->dev && mem) { if (dev->vkUnmapMemory) dev->vkUnmapMemory(dev->dev, mem); if (dev->vkFreeMemory) dev->vkFreeMemory(dev->dev, mem, NULL); }
        else if (ptr) { bfree(ptr); }
        if (dev && dev->dev && buf && dev->vkDestroyBuffer) dev->vkDestroyBuffer(dev->dev, buf, NULL);
}
static bool vk_ensure_loader(void)
{
        if (pfn_vkGetInstanceProcAddr) return true;
#if defined(_WIN32)
        const char *cands[] = {"vulkan-1.dll", NULL};
#elif defined(__APPLE__)
        const char *cands[] = {"libMoltenVK.dylib", "libvulkan.1.dylib", "libvulkan.dylib", NULL};
#else
        const char *cands[] = {"libvulkan.so.1", "libvulkan.so", NULL};
#endif
        for (int i = 0; *(cands + i); i++) { vk_lib = os_dlopen(*(cands + i)); if (vk_lib) break; }
        if (!vk_lib) return false;
        pfn_vkGetInstanceProcAddr = (PFN_vkGetInstanceProcAddr)os_dlsym(vk_lib, "vkGetInstanceProcAddr");
        return pfn_vkGetInstanceProcAddr != NULL;
}
EXPORT bool device_is_supported(void)
{
        void *lib = NULL;
#if defined(_WIN32)
        lib = os_dlopen("vulkan-1.dll");
#elif defined(__APPLE__)
        lib = os_dlopen("libMoltenVK.dylib");
        if (!lib) lib = os_dlopen("libvulkan.1.dylib");
        if (!lib) lib = os_dlopen("libvulkan.dylib");
#else
        lib = os_dlopen("libvulkan.so.1");
        if (!lib) lib = os_dlopen("libvulkan.so");
#endif
        if (!lib) return false;
        typedef int (*PFN_vkCreateInstance)(const void *, const void *, void **);
        typedef int (*PFN_vkEnumeratePhysicalDevices)(void *, uint32_t *, void **);
        typedef void (*PFN_vkDestroyInstance)(void *, const void *);
        PFN_vkCreateInstance pCreate = (PFN_vkCreateInstance)os_dlsym(lib, "vkCreateInstance");
        PFN_vkEnumeratePhysicalDevices pEnum = (PFN_vkEnumeratePhysicalDevices)os_dlsym(lib, "vkEnumeratePhysicalDevices");
        PFN_vkDestroyInstance pDestroy = (PFN_vkDestroyInstance)os_dlsym(lib, "vkDestroyInstance");
        if (!pCreate || !pEnum || !pDestroy) { os_dlclose(lib); return false; }
        struct { int sType; const void *pNext; uint32_t flags; const void *pApp; uint32_t lc; const char *const *ln; uint32_t ec; const char *const *en; } ici = {1, NULL, 0, NULL, 0, NULL, 0, NULL};
        void *inst = NULL; uint32_t cnt = 0;
        bool ok = (pCreate(&ici, NULL, &inst) == 0 && inst && pEnum(inst, &cnt, NULL) == 0 && cnt > 0);
        if (inst) pDestroy(inst, NULL);
        os_dlclose(lib);
        return ok;
}
EXPORT const char *device_get_name(void) { return "Vulkan"; }
EXPORT int device_get_type(void) { return GS_DEVICE_VULKAN; }
EXPORT const char *device_preprocessor_name(void) { return "_VULKAN"; }
EXPORT const char *gpu_get_driver_version(void) { return vk_driver_ver; }
EXPORT const char *gpu_get_renderer(void) { return vk_gpu_name; }
EXPORT uint64_t gpu_get_dmem(void) { return vk_dmem_kb; }
EXPORT uint64_t gpu_get_smem(void) { return vk_smem_kb; }
EXPORT bool device_enum_adapters(gs_device_t *device, bool (*cb)(void *, const char *, uint32_t), void *p) { UNUSED_PARAMETER(device); if (cb) cb(p, vk_gpu_name, 0); return true; }
EXPORT uint32_t gs_get_adapter_count(void) { return 1; }

EXPORT int device_create(gs_device_t **p_device, uint32_t adapter)
{
        if (!vk_ensure_loader()) return GS_ERROR_FAIL;
        PFN_vkCreateInstance pCI = (PFN_vkCreateInstance)pfn_vkGetInstanceProcAddr(NULL, "vkCreateInstance");
        if (!pCI) return GS_ERROR_FAIL;
        VkApplicationInfo app = {0, NULL, "Encodetron", 1, "libobs-vulkan", 1, (1u << 22) | (3u << 12)};
        VkInstanceCreateInfo ici = {1, NULL, 0, &app, 0, NULL, 0, NULL};
        VkInstance inst = NULL;
        if (pCI(&ici, NULL, &inst) != 0 || !inst) return GS_ERROR_FAIL;
        PFN_vkEnumeratePhysicalDevices pEP = (PFN_vkEnumeratePhysicalDevices)pfn_vkGetInstanceProcAddr(inst, "vkEnumeratePhysicalDevices");
        PFN_vkGetPhysicalDeviceProperties pGP = (PFN_vkGetPhysicalDeviceProperties)pfn_vkGetInstanceProcAddr(inst, "vkGetPhysicalDeviceProperties");
        PFN_vkGetPhysicalDeviceMemoryProperties pGM = (PFN_vkGetPhysicalDeviceMemoryProperties)pfn_vkGetInstanceProcAddr(inst, "vkGetPhysicalDeviceMemoryProperties");
        PFN_vkCreateDevice pCD = (PFN_vkCreateDevice)pfn_vkGetInstanceProcAddr(inst, "vkCreateDevice");
        PFN_vkGetDeviceQueue pGQ = (PFN_vkGetDeviceQueue)pfn_vkGetInstanceProcAddr(inst, "vkGetDeviceQueue");
        PFN_vkDestroyInstance pDI = (PFN_vkDestroyInstance)pfn_vkGetInstanceProcAddr(inst, "vkDestroyInstance");
        uint32_t cnt = 0;
        if (!pEP || pEP(inst, &cnt, NULL) != 0 || cnt == 0) { if (pDI) pDI(inst, NULL); return GS_ERROR_FAIL; }
        VkPhysicalDevice *pl = bzalloc(sizeof(VkPhysicalDevice) * cnt); pEP(inst, &cnt, pl);
        const char *sw = getenv("LIBGL_ALWAYS_SOFTWARE"); bool want_cpu = (sw && *sw == '1');
        uint32_t ch = (adapter < cnt) ? adapter : 0;
        for (uint32_t i = 0; i < cnt; i++) {
                VkPhysicalDeviceProperties pr = {0}; if (pGP) pGP(*(pl + i), &pr);
                if (want_cpu && pr.deviceType == 4) { ch = i; break; }
                if (!want_cpu && (pr.deviceType == 2 || pr.deviceType == 1)) { ch = i; break; }
        }
        VkPhysicalDevice phys = *(pl + ch); bfree(pl);
        VkPhysicalDeviceProperties pr = {0};
        if (pGP) { pGP(phys, &pr); snprintf(vk_gpu_name, 256, "%s", pr.deviceName); snprintf(vk_driver_ver, 64, "Vulkan %u.%u.%u", (pr.apiVersion >> 22) & 0x7fu, (pr.apiVersion >> 12) & 0x3ffu, pr.apiVersion & 0xfffu); }
        gs_device_t *dev = bzalloc(sizeof(struct gs_device)); dev->instance = inst; dev->phys = phys; dev->vkDestroyInstance = pDI;
        if (pGM) pGM(phys, &dev->mem_props);
        for (uint32_t i = 0; i < dev->mem_props.memoryHeapCount; i++) { if (dev->mem_props.memoryHeaps[i].flags & 1u) vk_dmem_kb += dev->mem_props.memoryHeaps[i].size / 1024ULL; else vk_smem_kb += dev->mem_props.memoryHeaps[i].size / 1024ULL; }
        float prio = 1.0f; VkDeviceQueueCreateInfo qci = {2, NULL, 0, 0, 1, &prio}; VkDeviceCreateInfo dci = {3, NULL, 0, 1, &qci, 0, NULL, 0, NULL, NULL};
        if (!pCD || pCD(phys, &dci, NULL, &dev->dev) != 0 || !dev->dev) { if (pDI) pDI(inst, NULL); bfree(dev); return GS_ERROR_FAIL; }
        if (pGQ) pGQ(dev->dev, 0, 0, &dev->queue);
        dev->vkCreateBuffer = (PFN_vkCreateBuffer)pfn_vkGetInstanceProcAddr(inst, "vkCreateBuffer"); dev->vkDestroyBuffer = (PFN_vkDestroyBuffer)pfn_vkGetInstanceProcAddr(inst, "vkDestroyBuffer");
        dev->vkGetBufferMemoryRequirements = (PFN_vkGetBufferMemoryRequirements)pfn_vkGetInstanceProcAddr(inst, "vkGetBufferMemoryRequirements"); dev->vkAllocateMemory = (PFN_vkAllocateMemory)pfn_vkGetInstanceProcAddr(inst, "vkAllocateMemory");
        dev->vkFreeMemory = (PFN_vkFreeMemory)pfn_vkGetInstanceProcAddr(inst, "vkFreeMemory"); dev->vkBindBufferMemory = (PFN_vkBindBufferMemory)pfn_vkGetInstanceProcAddr(inst, "vkBindBufferMemory");
        dev->vkMapMemory = (PFN_vkMapMemory)pfn_vkGetInstanceProcAddr(inst, "vkMapMemory"); dev->vkUnmapMemory = (PFN_vkUnmapMemory)pfn_vkGetInstanceProcAddr(inst, "vkUnmapMemory");
        dev->vkDeviceWaitIdle = (PFN_vkDeviceWaitIdle)pfn_vkGetInstanceProcAddr(inst, "vkDeviceWaitIdle"); dev->vkDestroyDevice = (PFN_vkDestroyDevice)pfn_vkGetInstanceProcAddr(inst, "vkDestroyDevice");
        dev->cull_mode = GS_BACK; dev->color_space = GS_CS_SRGB; matrix4_identity(&dev->cur_proj); da_init(dev->proj_stack);
        vk_gpu_init_pipeline(pfn_vkGetInstanceProcAddr, inst, dev->dev); vk_init_shaderc(); blog(LOG_INFO, "[Vulkan] Initialized GPU pipeline + SPIR-V compiler on %s (%s)", vk_gpu_name, vk_driver_ver); *p_device = dev; return GS_SUCCESS;
}
EXPORT void device_destroy(gs_device_t *device)
{
        if (!device) return;
        if (device->dev && device->vkDeviceWaitIdle) device->vkDeviceWaitIdle(device->dev);
        vk_gpu_destroy_pipeline(device->dev);
        if (device->dev && device->vkDestroyDevice) device->vkDestroyDevice(device->dev, NULL);
        if (device->instance && device->vkDestroyInstance) device->vkDestroyInstance(device->instance, NULL);
        da_free(device->proj_stack); bfree(device);
}
EXPORT void device_enter_context(gs_device_t *device) { UNUSED_PARAMETER(device); }
EXPORT void device_leave_context(gs_device_t *device) { UNUSED_PARAMETER(device); }
EXPORT void *device_get_device_obj(gs_device_t *device) { return device ? device->dev : NULL; }
EXPORT gs_swapchain_t *device_swapchain_create(gs_device_t *device, const struct gs_init_data *data) { struct gs_swap_chain *sc = bzalloc(sizeof(struct gs_swap_chain)); sc->device = device; if (data) { sc->info = *data; sc->fb_size = (size_t)data->cx * (size_t)data->cy * 4; if (sc->fb_size) sc->fb_buf = bzalloc(sc->fb_size); if (device) { device->width = data->cx; device->height = data->cy; } } return sc; }
EXPORT void gs_swapchain_destroy(gs_swapchain_t *swapchain) { if (swapchain) bfree(swapchain->fb_buf); bfree(swapchain); }
EXPORT void device_resize(gs_device_t *device, uint32_t x, uint32_t y) { if (device) { device->width = x; device->height = y; } }
EXPORT enum gs_color_space device_get_color_space(gs_device_t *device) { return device ? device->color_space : GS_CS_SRGB; }
EXPORT void device_update_color_space(gs_device_t *device) { UNUSED_PARAMETER(device); }
EXPORT void device_get_size(const gs_device_t *device, uint32_t *x, uint32_t *y) { if (x) *x = device ? device->width : 0; if (y) *y = device ? device->height : 0; }
EXPORT uint32_t device_get_width(const gs_device_t *device) { return device ? device->width : 0; }
EXPORT uint32_t device_get_height(const gs_device_t *device) { return device ? device->height : 0; }

EXPORT gs_texture_t *device_texture_create(gs_device_t *device, uint32_t width, uint32_t height, enum gs_color_format color_format, uint32_t levels, const uint8_t **data, uint32_t flags)
{
        struct gs_texture *tex = bzalloc(sizeof(struct gs_texture));
        tex->device = device; tex->type = GS_TEXTURE_2D; tex->format = color_format; tex->width = width; tex->height = height; tex->depth = 1; tex->levels = levels ? levels : 1; tex->flags = flags;
        tex->linesize = width * vk_bpp(color_format); tex->size = (size_t)tex->linesize * (size_t)height;
        vk_alloc_host_buffer(device, tex->size, &tex->vk_buf, &tex->vk_mem, &tex->host_buf);
        if (data && *data && tex->host_buf && tex->size > 0) memcpy(tex->host_buf, *data, tex->size);
        return tex;
}
EXPORT gs_texture_t *device_cubetexture_create(gs_device_t *device, uint32_t size, enum gs_color_format color_format, uint32_t levels, const uint8_t **data, uint32_t flags) { UNUSED_PARAMETER(data); gs_texture_t *t = device_texture_create(device, size, size, color_format, levels, NULL, flags); if (t) t->type = GS_TEXTURE_CUBE; return t; }
EXPORT gs_texture_t *device_voltexture_create(gs_device_t *device, uint32_t width, uint32_t height, uint32_t depth, enum gs_color_format color_format, uint32_t levels, const uint8_t *const *data, uint32_t flags) { UNUSED_PARAMETER(data); gs_texture_t *t = device_texture_create(device, width, height * (depth ? depth : 1), color_format, levels, NULL, flags); if (t) { t->type = GS_TEXTURE_3D; t->height = height; t->depth = depth; } return t; }
EXPORT void gs_texture_destroy(gs_texture_t *tex) { if (!tex) return; vk_free_host_buffer(tex->device, tex->vk_buf, tex->vk_mem, tex->host_buf); bfree(tex); }
EXPORT uint32_t gs_texture_get_width(const gs_texture_t *tex) { return tex ? tex->width : 0; }
EXPORT uint32_t gs_texture_get_height(const gs_texture_t *tex) { return tex ? tex->height : 0; }
EXPORT enum gs_color_format gs_texture_get_color_format(const gs_texture_t *tex) { return tex ? tex->format : GS_UNKNOWN; }
EXPORT bool gs_texture_map(gs_texture_t *tex, uint8_t **ptr, uint32_t *linesize) { if (!tex || !tex->host_buf) return false; if (ptr) *ptr = tex->host_buf; if (linesize) *linesize = tex->linesize; return true; }
EXPORT void gs_texture_unmap(gs_texture_t *tex) { UNUSED_PARAMETER(tex); }
EXPORT bool gs_texture_is_rect(const gs_texture_t *tex) { UNUSED_PARAMETER(tex); return false; }
EXPORT void *gs_texture_get_obj(gs_texture_t *tex) { return tex ? (void *)(uintptr_t)tex->vk_buf : NULL; }
EXPORT void gs_cubetexture_destroy(gs_texture_t *cubetex) { gs_texture_destroy(cubetex); }
EXPORT uint32_t gs_cubetexture_get_size(const gs_texture_t *cubetex) { return cubetex ? cubetex->width : 0; }
EXPORT enum gs_color_format gs_cubetexture_get_color_format(const gs_texture_t *cubetex) { return cubetex ? cubetex->format : GS_UNKNOWN; }
EXPORT void gs_voltexture_destroy(gs_texture_t *voltex) { gs_texture_destroy(voltex); }
EXPORT uint32_t gs_voltexture_get_width(const gs_texture_t *voltex) { return voltex ? voltex->width : 0; }
EXPORT uint32_t gs_voltexture_get_height(const gs_texture_t *voltex) { return voltex ? voltex->height : 0; }
EXPORT uint32_t gs_voltexture_get_depth(const gs_texture_t *voltex) { return voltex ? voltex->depth : 0; }
EXPORT enum gs_color_format gs_voltexture_get_color_format(const gs_texture_t *voltex) { return voltex ? voltex->format : GS_UNKNOWN; }
EXPORT gs_zstencil_t *device_zstencil_create(gs_device_t *device, uint32_t width, uint32_t height, enum gs_zstencil_format format) { struct gs_zstencil_buffer *zs = bzalloc(sizeof(struct gs_zstencil_buffer)); zs->device = device; zs->width = width; zs->height = height; zs->format = format; return zs; }
EXPORT void gs_zstencil_destroy(gs_zstencil_t *zstencil) { bfree(zstencil); }
EXPORT gs_stagesurf_t *device_stagesurface_create(gs_device_t *device, uint32_t width, uint32_t height, enum gs_color_format color_format) { struct gs_stage_surface *ss = bzalloc(sizeof(struct gs_stage_surface)); ss->device = device; ss->format = color_format; ss->width = width; ss->height = height; ss->linesize = width * vk_bpp(color_format); ss->size = (size_t)ss->linesize * (size_t)height; vk_alloc_host_buffer(device, ss->size, &ss->vk_buf, &ss->vk_mem, &ss->host_buf); return ss; }
EXPORT void gs_stagesurface_destroy(gs_stagesurf_t *stagesurf) { if (!stagesurf) return; vk_free_host_buffer(stagesurf->device, stagesurf->vk_buf, stagesurf->vk_mem, stagesurf->host_buf); bfree(stagesurf); }
EXPORT uint32_t gs_stagesurface_get_width(const gs_stagesurf_t *stagesurf) { return stagesurf ? stagesurf->width : 0; }
EXPORT uint32_t gs_stagesurface_get_height(const gs_stagesurf_t *stagesurf) { return stagesurf ? stagesurf->height : 0; }
EXPORT enum gs_color_format gs_stagesurface_get_color_format(const gs_stagesurf_t *stagesurf) { return stagesurf ? stagesurf->format : GS_UNKNOWN; }
EXPORT bool gs_stagesurface_map(gs_stagesurf_t *stagesurf, uint8_t **data, uint32_t *linesize) { if (!stagesurf || !stagesurf->host_buf) return false; if (data) *data = stagesurf->host_buf; if (linesize) *linesize = stagesurf->linesize; return true; }
EXPORT void gs_stagesurface_unmap(gs_stagesurf_t *stagesurf) { UNUSED_PARAMETER(stagesurf); }
EXPORT gs_samplerstate_t *device_samplerstate_create(gs_device_t *device, const struct gs_sampler_info *info) { struct gs_sampler_state *ss = bzalloc(sizeof(struct gs_sampler_state)); ss->device = device; if (info) ss->info = *info; return ss; }
EXPORT void gs_samplerstate_destroy(gs_samplerstate_t *samplerstate) { bfree(samplerstate); }
static gs_shader_t *vk_create_shader_common(gs_device_t *device, enum gs_shader_type type, const char *shader, const char *file, char **error_string)
{
        struct shader_parser parser; shader_parser_init(&parser);
        if (!shader_parse(&parser, shader, file)) { if (error_string) *error_string = bstrdup("Vulkan shader parse error"); shader_parser_free(&parser); return NULL; }
        struct gs_shader *sh = bzalloc(sizeof(struct gs_shader)); sh->device = device; sh->type = type; da_init(sh->params);
        for (size_t i = 0; i < parser.params.num; i++) {
                struct shader_var *v = parser.params.array + i; struct gs_shader_param *p = bzalloc(sizeof(struct gs_shader_param));
                p->device = device; p->name = bstrdup(v->name); p->type = get_shader_param_type(v->type); if (strncmp(v->type, "texture", 7) == 0 || strcmp(v->name, "image") == 0) p->type = GS_SHADER_PARAM_TEXTURE; if (p->type == GS_SHADER_PARAM_TEXTURE) p->texture_id = sh->next_tex++;
                if (v->default_val.num) { p->def_size = v->default_val.num; p->def_val = bmemdup(v->default_val.array, p->def_size); p->cur_size = p->def_size; p->cur_val = bmemdup(p->def_val, p->cur_size); }
                da_push_back(sh->params, &p);
        }
        for (size_t i = 0; i < sh->params.num; i++) {
                struct gs_shader_param *sp = *(sh->params.array + i);
                if (strcmp(sp->name, "ViewProj") == 0) sh->viewproj = sp;
                else if (strcmp(sp->name, "World") == 0) sh->world = sp;
        }
        shader_parser_free(&parser); return sh;
}
EXPORT gs_shader_t *device_vertexshader_create(gs_device_t *d, const char *s, const char *f, char **e) { return vk_create_shader_common(d, GS_SHADER_VERTEX, s, f, e); }
EXPORT gs_shader_t *device_pixelshader_create(gs_device_t *d, const char *s, const char *f, char **e) { return vk_create_shader_common(d, GS_SHADER_PIXEL, s, f, e); }
EXPORT void gs_shader_destroy(gs_shader_t *sh) { if (!sh) return; for (size_t i = 0; i < sh->params.num; i++) { struct gs_shader_param *sp = *(sh->params.array + i); bfree(sp->name); bfree(sp->cur_val); bfree(sp->def_val); bfree(sp); } da_free(sh->params); bfree(sh); }
EXPORT int gs_shader_get_num_params(const gs_shader_t *sh) { return sh ? (int)sh->params.num : 0; }
EXPORT gs_sparam_t *gs_shader_get_param_by_idx(gs_shader_t *sh, uint32_t p) { return (sh && p < sh->params.num) ? *(sh->params.array + p) : NULL; }
EXPORT gs_sparam_t *gs_shader_get_param_by_name(gs_shader_t *sh, const char *n)
{
        if (!sh || !n) return NULL;
        for (size_t i = 0; i < sh->params.num; i++)
                if (strcmp((*(sh->params.array + i))->name, n) == 0) return *(sh->params.array + i);
        struct gs_shader_param *p = bzalloc(sizeof(struct gs_shader_param));
        p->device = sh->device;
        p->name = bstrdup(n);
        if (strcmp(n, "image") == 0 || strstr(n, "tex") || strstr(n, "lut") || strstr(n, "mask")) { p->type = GS_SHADER_PARAM_TEXTURE; p->texture_id = sh->next_tex++; } else { p->type = GS_SHADER_PARAM_UNKNOWN; }
        da_push_back(sh->params, &p);
        return p;
}
EXPORT gs_sparam_t *gs_shader_get_viewproj_matrix(const gs_shader_t *sh) { return sh ? sh->viewproj : NULL; }
EXPORT gs_sparam_t *gs_shader_get_world_matrix(const gs_shader_t *sh) { return sh ? sh->world : NULL; }
EXPORT void gs_shader_get_param_info(const gs_sparam_t *p, struct gs_shader_param_info *info) { if (p && info) { info->name = p->name; info->type = p->type; } }
EXPORT void device_load_texture(gs_device_t *d, gs_texture_t *t, int u);
EXPORT void gs_shader_set_val(gs_sparam_t *p, const void *v, size_t sz)
{
        if (!p || !v || !sz) return;
        if (p->cur_size != sz) { bfree(p->cur_val); p->cur_val = bmalloc(sz); p->cur_size = sz; }
        memcpy(p->cur_val, v, sz);
        if (p->type == GS_SHADER_PARAM_TEXTURE && sz >= sizeof(gs_texture_t *) && p->device) {
                gs_texture_t *tex = *(gs_texture_t *const *)v;
                device_load_texture(p->device, tex, p->texture_id);
        }
}
EXPORT void gs_shader_set_bool(gs_sparam_t *p, bool v) { int i = v ? 1 : 0; gs_shader_set_val(p, &i, sizeof(i)); }
EXPORT void gs_shader_set_float(gs_sparam_t *p, float v) { gs_shader_set_val(p, &v, sizeof(v)); }
EXPORT void gs_shader_set_int(gs_sparam_t *p, int v) { gs_shader_set_val(p, &v, sizeof(v)); }
EXPORT void gs_shader_set_matrix3(gs_sparam_t *p, const struct matrix3 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_matrix4(gs_sparam_t *p, const struct matrix4 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_vec2(gs_sparam_t *p, const struct vec2 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_vec3(gs_sparam_t *p, const struct vec3 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_vec4(gs_sparam_t *p, const struct vec4 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void device_load_texture(gs_device_t *d, gs_texture_t *t, int u);
EXPORT void gs_shader_set_texture(gs_sparam_t *p, gs_texture_t *v) { gs_shader_set_val(p, &v, sizeof(v)); if (p && p->device) device_load_texture(p->device, v, p->texture_id); }
EXPORT void gs_shader_set_default(gs_sparam_t *p) { if (p && p->def_val) gs_shader_set_val(p, p->def_val, p->def_size); }
EXPORT void gs_shader_set_next_sampler(gs_sparam_t *p, gs_samplerstate_t *s) { UNUSED_PARAMETER(p); UNUSED_PARAMETER(s); }

EXPORT gs_vertbuffer_t *device_vertexbuffer_create(gs_device_t *d, struct gs_vb_data *data, uint32_t f) { struct gs_vertex_buffer *vb = bzalloc(sizeof(struct gs_vertex_buffer)); vb->device = d; vb->data = data; vb->flags = f; return vb; }
EXPORT void gs_vertexbuffer_destroy(gs_vertbuffer_t *vb) { if (!vb) return; gs_vbdata_destroy(vb->data); bfree(vb); }
EXPORT void gs_vertexbuffer_flush(gs_vertbuffer_t *vb) { UNUSED_PARAMETER(vb); }
EXPORT void gs_vertexbuffer_flush_direct(gs_vertbuffer_t *vb, const struct gs_vb_data *data) { UNUSED_PARAMETER(vb); UNUSED_PARAMETER(data); }
EXPORT struct gs_vb_data *gs_vertexbuffer_get_data(const gs_vertbuffer_t *vb) { return vb ? vb->data : NULL; }
EXPORT gs_indexbuffer_t *device_indexbuffer_create(gs_device_t *d, enum gs_index_type t, void *idx, size_t n, uint32_t f) { struct gs_index_buffer *ib = bzalloc(sizeof(struct gs_index_buffer)); ib->device = d; ib->type = t; ib->data = idx; ib->num = n; ib->flags = f; return ib; }
EXPORT void gs_indexbuffer_destroy(gs_indexbuffer_t *ib) { if (!ib) return; bfree(ib->data); bfree(ib); }
EXPORT void gs_indexbuffer_flush(gs_indexbuffer_t *ib) { UNUSED_PARAMETER(ib); }
EXPORT void gs_indexbuffer_flush_direct(gs_indexbuffer_t *ib, const void *d) { UNUSED_PARAMETER(ib); UNUSED_PARAMETER(d); }
EXPORT void *gs_indexbuffer_get_data(const gs_indexbuffer_t *ib) { return ib ? ib->data : NULL; }
EXPORT size_t gs_indexbuffer_get_num_indices(const gs_indexbuffer_t *ib) { return ib ? ib->num : 0; }
EXPORT enum gs_index_type gs_indexbuffer_get_type(const gs_indexbuffer_t *ib) { return ib ? ib->type : GS_UNSIGNED_SHORT; }
EXPORT gs_timer_t *device_timer_create(gs_device_t *d) { UNUSED_PARAMETER(d); return bzalloc(sizeof(struct gs_timer)); }
EXPORT void gs_timer_destroy(gs_timer_t *t) { bfree(t); }
EXPORT void gs_timer_begin(gs_timer_t *t) { if (t) t->start_ns = os_gettime_ns(); }
EXPORT void gs_timer_end(gs_timer_t *t) { if (t) t->end_ns = os_gettime_ns(); }
EXPORT bool gs_timer_get_data(gs_timer_t *t, uint64_t *ticks) { if (!t || !ticks) return false; *ticks = (t->end_ns >= t->start_ns) ? (t->end_ns - t->start_ns) : 0; return true; }
EXPORT gs_timer_range_t *device_timer_range_create(gs_device_t *d) { UNUSED_PARAMETER(d); return bzalloc(sizeof(struct gs_timer_range)); }
EXPORT void gs_timer_range_destroy(gs_timer_range_t *r) { bfree(r); }
EXPORT void gs_timer_range_begin(gs_timer_range_t *r) { if (r) r->start_ns = os_gettime_ns(); }
EXPORT void gs_timer_range_end(gs_timer_range_t *r) { if (r) r->end_ns = os_gettime_ns(); }
EXPORT bool gs_timer_range_get_data(gs_timer_range_t *r, bool *disjoint, uint64_t *freq) { UNUSED_PARAMETER(r); if (disjoint) *disjoint = false; if (freq) *freq = 1000000000ULL; return true; }

EXPORT enum gs_texture_type device_get_texture_type(const gs_texture_t *t) { return t ? t->type : GS_TEXTURE_2D; }
EXPORT void device_load_vertexbuffer(gs_device_t *d, gs_vertbuffer_t *vb) { if (d) d->cur_vb = vb; }
EXPORT void device_load_indexbuffer(gs_device_t *d, gs_indexbuffer_t *ib) { if (d) d->cur_ib = ib; }
EXPORT void device_load_texture(gs_device_t *d, gs_texture_t *t, int u) { if (d && u >= 0 && u < GS_MAX_TEXTURES) *(d->cur_textures + u) = t; }
EXPORT void device_load_samplerstate(gs_device_t *d, gs_samplerstate_t *s, int u) { if (d && u >= 0 && u < GS_MAX_TEXTURES) *(d->cur_samplers + u) = s; }
EXPORT void device_load_vertexshader(gs_device_t *d, gs_shader_t *vs) { if (d) d->cur_vs = vs; }
EXPORT void device_load_pixelshader(gs_device_t *d, gs_shader_t *ps) { if (d) d->cur_ps = ps; }
EXPORT void device_load_default_samplerstate(gs_device_t *d, bool b3d, int u) { UNUSED_PARAMETER(b3d); device_load_samplerstate(d, NULL, u); }
EXPORT gs_shader_t *device_get_vertex_shader(const gs_device_t *d) { return d ? d->cur_vs : NULL; }
EXPORT gs_shader_t *device_get_pixel_shader(const gs_device_t *d) { return d ? d->cur_ps : NULL; }
EXPORT gs_texture_t *device_get_render_target(const gs_device_t *d) { return d ? d->cur_rt : NULL; }
EXPORT gs_zstencil_t *device_get_zstencil_target(const gs_device_t *d) { return d ? d->cur_zs : NULL; }
EXPORT void device_set_render_target(gs_device_t *d, gs_texture_t *t, gs_zstencil_t *zs) { if (d) { d->cur_rt = t; d->cur_zs = zs; } }
EXPORT void device_set_render_target_with_color_space(gs_device_t *d, gs_texture_t *t, gs_zstencil_t *zs, enum gs_color_space sp) { if (d) { d->cur_rt = t; d->cur_zs = zs; d->color_space = sp; } }
EXPORT void device_set_cube_render_target(gs_device_t *d, gs_texture_t *ct, int side, gs_zstencil_t *zs) { UNUSED_PARAMETER(side); device_set_render_target(d, ct, zs); }
EXPORT void device_enable_framebuffer_srgb(gs_device_t *d, bool en) { if (d) d->srgb_enabled = en; }
EXPORT bool device_framebuffer_srgb_enabled(gs_device_t *d) { return d ? d->srgb_enabled : false; }

EXPORT void device_copy_texture_region(gs_device_t *d, gs_texture_t *dst, uint32_t dx, uint32_t dy, gs_texture_t *src, uint32_t sx, uint32_t sy, uint32_t sw, uint32_t sh)
{
        UNUSED_PARAMETER(d); if (!dst || !src || !dst->host_buf || !src->host_buf) return;
        uint32_t w = sw ? sw : src->width, h = sh ? sh : src->height, bpp = vk_bpp(src->format);
        for (uint32_t y = 0; y < h && (sy + y) < src->height && (dy + y) < dst->height; y++)
                memcpy(dst->host_buf + (size_t)(dy + y) * dst->linesize + (size_t)dx * bpp, src->host_buf + (size_t)(sy + y) * src->linesize + (size_t)sx * bpp, (size_t)w * bpp);
}
EXPORT void device_copy_texture(gs_device_t *d, gs_texture_t *dst, gs_texture_t *src) { device_copy_texture_region(d, dst, 0, 0, src, 0, 0, 0, 0); }
EXPORT void device_stage_texture(gs_device_t *d, gs_stagesurf_t *dst, gs_texture_t *src) { UNUSED_PARAMETER(d); if (!dst || !src || !dst->host_buf || !src->host_buf) return; memcpy(dst->host_buf, src->host_buf, dst->size < src->size ? dst->size : src->size); }
EXPORT void device_begin_frame(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_begin_scene(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_draw(gs_device_t *d, enum gs_draw_mode m, uint32_t sv, uint32_t nv)
{
        UNUSED_PARAMETER(m); UNUSED_PARAMETER(sv); UNUSED_PARAMETER(nv);
        if (!d) return;
        gs_texture_t *tx = NULL;
        for (int u = 0; u < GS_MAX_TEXTURES; u++) {
                if (*(d->cur_textures + u) && (*(d->cur_textures + u))->host_buf) { tx = *(d->cur_textures + u); break; }
        }
        if (tx) {
                if (d->cur_rt && d->cur_rt->host_buf)
                        vk_gpu_blit_convert(d->cur_rt->host_buf, d->cur_rt->width, d->cur_rt->height, d->cur_rt->linesize, d->cur_rt->format, tx->host_buf, tx->width, tx->height, tx->linesize, tx->format);
                else if (d->cur_swap && d->cur_swap->fb_buf && tx->width >= 32 && tx->height >= 32)
                        vk_gpu_blit_convert(d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy, d->cur_swap->info.cx * 4, GS_BGRA, tx->host_buf, tx->width, tx->height, tx->linesize, tx->format);
        }
}
EXPORT void device_end_scene(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_load_swapchain(gs_device_t *d, gs_swapchain_t *sc) { if (d) d->cur_swap = sc; }
EXPORT void device_clear(gs_device_t *d, uint32_t cf, const struct vec4 *c, float dp, uint8_t st) { UNUSED_PARAMETER(cf); UNUSED_PARAMETER(c); UNUSED_PARAMETER(dp); UNUSED_PARAMETER(st); if (d && d->cur_rt && d->cur_rt->host_buf) memset(d->cur_rt->host_buf, 0, d->cur_rt->size); }
EXPORT bool device_is_present_ready(gs_device_t *d) { UNUSED_PARAMETER(d); return true; }
EXPORT void device_present(gs_device_t *d)
{
        if (!d) return;
        vk_gpu_submit_frame(d->dev, d->queue);
        if (d->cur_swap && d->cur_swap->fb_buf) {
#if defined(_WIN32)
                vk_present_to_window(d->cur_swap->info.window.hwnd, 0, d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy);
#elif defined(__APPLE__)
                vk_present_to_window((__bridge void *)d->cur_swap->info.window.view, 0, d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy);
#else
                vk_present_to_window(d->cur_swap->info.window.display, d->cur_swap->info.window.id, d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy);
#endif
        }
}
EXPORT void device_flush(gs_device_t *d) { if (d && d->dev && d->vkDeviceWaitIdle) d->vkDeviceWaitIdle(d->dev); }
EXPORT void device_set_cull_mode(gs_device_t *d, enum gs_cull_mode m) { if (d) d->cull_mode = m; }
EXPORT enum gs_cull_mode device_get_cull_mode(const gs_device_t *d) { return d ? d->cull_mode : GS_BACK; }
EXPORT void device_enable_blending(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_enable_depth_test(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_enable_stencil_test(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_enable_stencil_write(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_enable_color(gs_device_t *d, bool r, bool g, bool b, bool a) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(r); UNUSED_PARAMETER(g); UNUSED_PARAMETER(b); UNUSED_PARAMETER(a); }
EXPORT void device_blend_function(gs_device_t *d, enum gs_blend_type s, enum gs_blend_type dst) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(dst); }
EXPORT void device_blend_function_separate(gs_device_t *d, enum gs_blend_type sc, enum gs_blend_type dc, enum gs_blend_type sa, enum gs_blend_type da) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(sc); UNUSED_PARAMETER(dc); UNUSED_PARAMETER(sa); UNUSED_PARAMETER(da); }
EXPORT void device_blend_op(gs_device_t *d, enum gs_blend_op_type op) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(op); }
EXPORT void device_depth_function(gs_device_t *d, enum gs_depth_test t) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(t); }
EXPORT void device_stencil_function(gs_device_t *d, enum gs_stencil_side s, enum gs_depth_test t) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(t); }
EXPORT void device_stencil_op(gs_device_t *d, enum gs_stencil_side s, enum gs_stencil_op_type f, enum gs_stencil_op_type zf, enum gs_stencil_op_type zp) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(f); UNUSED_PARAMETER(zf); UNUSED_PARAMETER(zp); }
EXPORT void device_set_viewport(gs_device_t *d, int x, int y, int w, int h) { if (d) { d->viewport.x = x; d->viewport.y = y; d->viewport.cx = w; d->viewport.cy = h; } }
EXPORT void device_get_viewport(const gs_device_t *d, struct gs_rect *r) { if (d && r) *r = d->viewport; }
EXPORT void device_set_scissor_rect(gs_device_t *d, const struct gs_rect *r) { if (d) { if (r) { d->scissor = *r; d->scissor_enabled = true; } else d->scissor_enabled = false; } }
EXPORT void device_ortho(gs_device_t *d, float l, float r, float t, float b, float zn, float zf) { if (!d) return; matrix4_identity(&d->cur_proj); d->cur_proj.x.x = 2.0f / (r - l); d->cur_proj.y.y = 2.0f / (t - b); d->cur_proj.z.z = 1.0f / (zf - zn); d->cur_proj.t.x = -(r + l) / (r - l); d->cur_proj.t.y = -(t + b) / (t - b); d->cur_proj.t.z = -zn / (zf - zn); }
EXPORT void device_frustum(gs_device_t *d, float l, float r, float t, float b, float zn, float zf) { device_ortho(d, l, r, t, b, zn, zf); }
EXPORT void device_projection_push(gs_device_t *d) { if (d) da_push_back(d->proj_stack, &d->cur_proj); }
EXPORT void device_projection_pop(gs_device_t *d) { if (d && d->proj_stack.num > 0) { d->cur_proj = *(d->proj_stack.array + d->proj_stack.num - 1); da_pop_back(d->proj_stack); } }
EXPORT bool device_nv12_available(gs_device_t *d) { UNUSED_PARAMETER(d); return false; }
EXPORT bool device_p010_available(gs_device_t *d) { UNUSED_PARAMETER(d); return true; }
EXPORT bool device_texture_create_nv12(gs_device_t *d, gs_texture_t **ty, gs_texture_t **tuv, uint32_t w, uint32_t h, uint32_t f) { if (ty) *ty = device_texture_create(d, w, h, GS_R8, 1, NULL, f); if (tuv) *tuv = device_texture_create(d, w / 2, h / 2, GS_R8G8, 1, NULL, f); return ty && *ty && tuv && *tuv; }
EXPORT bool device_texture_create_p010(gs_device_t *d, gs_texture_t **ty, gs_texture_t **tuv, uint32_t w, uint32_t h, uint32_t f) { if (ty) *ty = device_texture_create(d, w, h, GS_R16, 1, NULL, f); if (tuv) *tuv = device_texture_create(d, w / 2, h / 2, GS_RG16, 1, NULL, f); return ty && *ty && tuv && *tuv; }
EXPORT bool device_is_monitor_hdr(gs_device_t *d, void *m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(m); return false; }
EXPORT void device_debug_marker_begin(gs_device_t *d, const char *n, const float c[4]) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(n); UNUSED_PARAMETER(c); }
EXPORT void device_debug_marker_end(gs_device_t *d) { UNUSED_PARAMETER(d); }
#ifdef __APPLE__
EXPORT gs_texture_t *device_texture_create_from_iosurface(gs_device_t *d, void *io) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(io); return NULL; }
EXPORT gs_texture_t *device_texture_open_shared(gs_device_t *d, uint32_t h) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(h); return NULL; }
EXPORT bool gs_texture_rebind_iosurface(gs_texture_t *t, void *io) { UNUSED_PARAMETER(t); UNUSED_PARAMETER(io); return false; }
EXPORT bool device_shared_texture_available(void) { return false; }
#elif defined(_WIN32)
EXPORT bool device_gdi_texture_available(void) { return false; }
EXPORT bool device_shared_texture_available(void) { return false; }
EXPORT bool device_get_duplicator_monitor_info(gs_device_t *d, int i, struct gs_monitor_info *m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(i); UNUSED_PARAMETER(m); return false; }
EXPORT int device_duplicator_get_monitor_index(gs_device_t *d, void *m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(m); return -1; }
EXPORT gs_duplicator_t *device_duplicator_create(gs_device_t *d, int i) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(i); return NULL; }
EXPORT void gs_duplicator_destroy(gs_duplicator_t *dup) { UNUSED_PARAMETER(dup); }
EXPORT bool gs_duplicator_update_frame(gs_duplicator_t *dup) { UNUSED_PARAMETER(dup); return false; }
EXPORT gs_texture_t *gs_duplicator_get_texture(gs_duplicator_t *dup) { UNUSED_PARAMETER(dup); return NULL; }
EXPORT enum gs_color_space gs_duplicator_get_color_space(gs_duplicator_t *dup) { UNUSED_PARAMETER(dup); return GS_CS_SRGB; }
EXPORT float gs_duplicator_get_sdr_white_level(gs_duplicator_t *dup) { UNUSED_PARAMETER(dup); return 80.0f; }
EXPORT bool device_can_adapter_fast_clear(gs_device_t *d) { UNUSED_PARAMETER(d); return true; }
EXPORT gs_texture_t *device_texture_create_gdi(gs_device_t *d, uint32_t w, uint32_t h) { return device_texture_create(d, w, h, GS_BGRA, 1, NULL, 0); }
EXPORT void *gs_texture_get_dc(gs_texture_t *t) { UNUSED_PARAMETER(t); return NULL; }
EXPORT void gs_texture_release_dc(gs_texture_t *t) { UNUSED_PARAMETER(t); }
EXPORT gs_texture_t *device_texture_open_shared(gs_device_t *d, uint32_t h) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(h); return NULL; }
EXPORT gs_texture_t *device_texture_open_nt_shared(gs_device_t *d, uint32_t h) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(h); return NULL; }
EXPORT uint32_t device_texture_get_shared_handle(gs_texture_t *t) { UNUSED_PARAMETER(t); return 0; }
EXPORT gs_texture_t *device_texture_wrap_obj(gs_device_t *d, void *o) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(o); return NULL; }
EXPORT int device_texture_acquire_sync(gs_texture_t *t, uint64_t k, uint32_t ms) { UNUSED_PARAMETER(t); UNUSED_PARAMETER(k); UNUSED_PARAMETER(ms); return 0; }
EXPORT int device_texture_release_sync(gs_texture_t *t, uint64_t k) { UNUSED_PARAMETER(t); UNUSED_PARAMETER(k); return 0; }
EXPORT gs_stagesurf_t *device_stagesurface_create_nv12(gs_device_t *d, uint32_t w, uint32_t h) { return device_stagesurface_create(d, w, h + h / 2, GS_R8); }
EXPORT gs_stagesurf_t *device_stagesurface_create_p010(gs_device_t *d, uint32_t w, uint32_t h) { return device_stagesurface_create(d, w, h + h / 2, GS_R16); }
EXPORT void device_register_loss_callbacks(gs_device_t *d, const struct gs_device_loss *cb) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(cb); }
EXPORT void device_unregister_loss_callbacks(gs_device_t *d, void *data) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(data); }
#elif defined(__linux__) || defined(__FreeBSD__) || defined(__DragonFly__)
EXPORT struct gs_texture *device_texture_create_from_dmabuf(gs_device_t *d, unsigned int w, unsigned int h, uint32_t df, enum gs_color_format cf, uint32_t np, const int *fds, const uint32_t *st, const uint32_t *of, const uint64_t *mod) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(w); UNUSED_PARAMETER(h); UNUSED_PARAMETER(df); UNUSED_PARAMETER(cf); UNUSED_PARAMETER(np); UNUSED_PARAMETER(fds); UNUSED_PARAMETER(st); UNUSED_PARAMETER(of); UNUSED_PARAMETER(mod); return NULL; }
EXPORT bool device_query_dmabuf_capabilities(gs_device_t *d, enum gs_dmabuf_flags *fl, uint32_t **df, size_t *nf) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(fl); UNUSED_PARAMETER(df); UNUSED_PARAMETER(nf); return false; }
EXPORT bool device_query_dmabuf_modifiers_for_format(gs_device_t *d, uint32_t df, uint64_t **mod, size_t *nm) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(df); UNUSED_PARAMETER(mod); UNUSED_PARAMETER(nm); return false; }
EXPORT struct gs_texture *device_texture_create_from_pixmap(gs_device_t *d, uint32_t w, uint32_t h, enum gs_color_format cf, uint32_t t, void *px) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(w); UNUSED_PARAMETER(h); UNUSED_PARAMETER(cf); UNUSED_PARAMETER(t); UNUSED_PARAMETER(px); return NULL; }
EXPORT bool device_query_sync_capabilities(gs_device_t *d) { UNUSED_PARAMETER(d); return false; }
EXPORT gs_sync_t *device_sync_create(gs_device_t *d) { UNUSED_PARAMETER(d); return NULL; }
EXPORT gs_sync_t *device_sync_create_from_syncobj_timeline_point(gs_device_t *d, int fd, uint64_t pt) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(fd); UNUSED_PARAMETER(pt); return NULL; }
EXPORT void device_sync_destroy(gs_device_t *d, gs_sync_t *s) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); }
EXPORT bool device_sync_export_syncobj_timeline_point(gs_device_t *d, gs_sync_t *s, int fd, uint64_t pt) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(fd); UNUSED_PARAMETER(pt); return false; }
EXPORT bool device_sync_signal_syncobj_timeline_point(gs_device_t *d, int fd, uint64_t pt) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(fd); UNUSED_PARAMETER(pt); return false; }
EXPORT bool device_sync_wait(gs_device_t *d, gs_sync_t *s) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); return false; }
#endif
