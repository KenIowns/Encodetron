#include "vk-internal.h"

typedef struct { int sType; const void *pNext; VkFlags flags; uint32_t queueFamilyIndex; } VkCommandPoolCreateInfo;
typedef struct { int sType; const void *pNext; VkCommandPool commandPool; int level; uint32_t commandBufferCount; } VkCommandBufferAllocateInfo;
typedef struct { int sType; const void *pNext; VkFlags flags; const void *pInheritanceInfo; } VkCommandBufferBeginInfo;
typedef struct { int sType; const void *pNext; uint32_t waitSemaphoreCount; const VkSemaphore *pWaitSemaphores; const VkFlags *pWaitDstStageMask; uint32_t commandBufferCount; const VkCommandBuffer *pCommandBuffers; uint32_t signalSemaphoreCount; const VkSemaphore *pSignalSemaphores; } VkSubmitInfo;
typedef struct { int sType; const void *pNext; VkFlags flags; } VkFenceCreateInfo;
typedef struct { int sType; const void *pNext; VkFlags flags; int imageType; int format; struct { uint32_t width, height, depth; } extent; uint32_t mipLevels; uint32_t arrayLayers; int samples; int tiling; VkFlags usage; int sharingMode; uint32_t queueFamilyIndexCount; const uint32_t *pQueueFamilyIndices; int initialLayout; } VkImageCreateInfo;
typedef struct { int sType; const void *pNext; VkFlags flags; int magFilter; int minFilter; int mipmapMode; int addressModeU; int addressModeV; int addressModeW; float mipLodBias; VkBool32 anisotropyEnable; float maxAnisotropy; VkBool32 compareEnable; int compareOp; float minLod; float maxLod; int borderColor; VkBool32 unnormalizedCoordinates; } VkSamplerCreateInfo;

typedef int (VK_CALL *PFN_vkCreateCommandPool)(VkDevice, const VkCommandPoolCreateInfo *, const void *, VkCommandPool *);
typedef void (VK_CALL *PFN_vkDestroyCommandPool)(VkDevice, VkCommandPool, const void *);
typedef int (VK_CALL *PFN_vkAllocateCommandBuffers)(VkDevice, const VkCommandBufferAllocateInfo *, VkCommandBuffer *);
typedef int (VK_CALL *PFN_vkBeginCommandBuffer)(VkCommandBuffer, const VkCommandBufferBeginInfo *);
typedef int (VK_CALL *PFN_vkEndCommandBuffer)(VkCommandBuffer);
typedef int (VK_CALL *PFN_vkResetCommandBuffer)(VkCommandBuffer, VkFlags);
typedef int (VK_CALL *PFN_vkQueueSubmit)(VkQueue, uint32_t, const VkSubmitInfo *, VkFence);
typedef int (VK_CALL *PFN_vkCreateFence)(VkDevice, const VkFenceCreateInfo *, const void *, VkFence *);
typedef void (VK_CALL *PFN_vkDestroyFence)(VkDevice, VkFence, const void *);
typedef int (VK_CALL *PFN_vkWaitForFences)(VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t);
typedef int (VK_CALL *PFN_vkResetFences)(VkDevice, uint32_t, const VkFence *);
typedef int (VK_CALL *PFN_vkCreateImage)(VkDevice, const VkImageCreateInfo *, const void *, VkImage *);
typedef void (VK_CALL *PFN_vkDestroyImage)(VkDevice, VkImage, const void *);
typedef int (VK_CALL *PFN_vkCreateSampler)(VkDevice, const VkSamplerCreateInfo *, const void *, VkSampler *);
typedef void (VK_CALL *PFN_vkDestroySampler)(VkDevice, VkSampler, const void *);
typedef PFN_vkVoidFunction (VK_CALL *PFN_vkGetInstanceProcAddr)(VkInstance, const char *);
static PFN_vkCreateCommandPool p_vkCreateCommandPool = NULL;
static PFN_vkDestroyCommandPool p_vkDestroyCommandPool = NULL;
static PFN_vkAllocateCommandBuffers p_vkAllocateCommandBuffers = NULL;
static PFN_vkBeginCommandBuffer p_vkBeginCommandBuffer = NULL;
static PFN_vkEndCommandBuffer p_vkEndCommandBuffer = NULL;
static PFN_vkResetCommandBuffer p_vkResetCommandBuffer = NULL;
static PFN_vkQueueSubmit p_vkQueueSubmit = NULL;
static PFN_vkCreateFence p_vkCreateFence = NULL;
static PFN_vkDestroyFence p_vkDestroyFence = NULL;
static PFN_vkWaitForFences p_vkWaitForFences = NULL;
static PFN_vkResetFences p_vkResetFences = NULL;
static PFN_vkCreateImage p_vkCreateImage = NULL;
static PFN_vkDestroyImage p_vkDestroyImage = NULL;
static PFN_vkCreateSampler p_vkCreateSampler = NULL;
static PFN_vkDestroySampler p_vkDestroySampler = NULL;

static VkCommandPool g_cmd_pool = NULL;
static VkCommandBuffer g_cmd_buf = NULL;
static VkFence g_fence = 0;

bool vk_gpu_init_pipeline(PFN_vkGetInstanceProcAddr gipa, VkInstance inst, VkDevice dev)
{
        if (!gipa || !inst || !dev) return false;
        p_vkCreateCommandPool = (PFN_vkCreateCommandPool)gipa(inst, "vkCreateCommandPool");
        p_vkDestroyCommandPool = (PFN_vkDestroyCommandPool)gipa(inst, "vkDestroyCommandPool");
        p_vkAllocateCommandBuffers = (PFN_vkAllocateCommandBuffers)gipa(inst, "vkAllocateCommandBuffers");
        p_vkBeginCommandBuffer = (PFN_vkBeginCommandBuffer)gipa(inst, "vkBeginCommandBuffer");
        p_vkEndCommandBuffer = (PFN_vkEndCommandBuffer)gipa(inst, "vkEndCommandBuffer");
        p_vkResetCommandBuffer = (PFN_vkResetCommandBuffer)gipa(inst, "vkResetCommandBuffer");
        p_vkQueueSubmit = (PFN_vkQueueSubmit)gipa(inst, "vkQueueSubmit");
        p_vkCreateFence = (PFN_vkCreateFence)gipa(inst, "vkCreateFence");
        p_vkDestroyFence = (PFN_vkDestroyFence)gipa(inst, "vkDestroyFence");
        p_vkWaitForFences = (PFN_vkWaitForFences)gipa(inst, "vkWaitForFences");
        p_vkResetFences = (PFN_vkResetFences)gipa(inst, "vkResetFences");
        p_vkCreateImage = (PFN_vkCreateImage)gipa(inst, "vkCreateImage");
        p_vkDestroyImage = (PFN_vkDestroyImage)gipa(inst, "vkDestroyImage");
        p_vkCreateSampler = (PFN_vkCreateSampler)gipa(inst, "vkCreateSampler");
        p_vkDestroySampler = (PFN_vkDestroySampler)gipa(inst, "vkDestroySampler");
        if (!p_vkCreateCommandPool || !p_vkAllocateCommandBuffers || !p_vkCreateFence) return false;
        VkCommandPoolCreateInfo cpci = {39, NULL, 0x2, 0};
        if (p_vkCreateCommandPool(dev, &cpci, NULL, &g_cmd_pool) != 0) return false;
        VkCommandBufferAllocateInfo cbai = {40, NULL, g_cmd_pool, 0, 1};
        if (p_vkAllocateCommandBuffers(dev, &cbai, &g_cmd_buf) != 0) return false;
        VkFenceCreateInfo fci = {8, NULL, 0x1};
        return p_vkCreateFence(dev, &fci, NULL, &g_fence) == 0;
}
VkImage vk_gpu_create_image(VkDevice dev, uint32_t w, uint32_t h, int vk_fmt)
{
        if (!dev || !p_vkCreateImage || w == 0 || h == 0) return 0;
        VkImageCreateInfo ici = {14, NULL, 0, 1, vk_fmt, {w, h, 1}, 1, 1, 1, 0, 0x17, 0, 0, NULL, 0};
        VkImage img = 0;
        return (p_vkCreateImage(dev, &ici, NULL, &img) == 0) ? img : 0;
}

void vk_gpu_destroy_image(VkDevice dev, VkImage img)
{
        if (dev && img && p_vkDestroyImage) p_vkDestroyImage(dev, img, NULL);
}

VkSampler vk_gpu_create_sampler(VkDevice dev, bool linear, float max_aniso)
{
        if (!dev || !p_vkCreateSampler) return 0;
        int f = linear ? 1 : 0;
        VkSamplerCreateInfo sci = {31, NULL, 0, f, f, f, 2, 2, 2, 0.0f, max_aniso > 1.0f ? 1u : 0u, max_aniso > 1.0f ? max_aniso : 1.0f, 0, 0, 0.0f, 16.0f, 0, 0};
        VkSampler smp = 0;
        return (p_vkCreateSampler(dev, &sci, NULL, &smp) == 0) ? smp : 0;
}

void vk_gpu_destroy_sampler(VkDevice dev, VkSampler smp)
{
        if (dev && smp && p_vkDestroySampler) p_vkDestroySampler(dev, smp, NULL);
}

void vk_gpu_submit_frame(VkDevice dev, VkQueue queue)
{
        if (!dev || !queue || !g_cmd_buf || !g_fence || !p_vkWaitForFences || !p_vkResetFences || !p_vkBeginCommandBuffer || !p_vkEndCommandBuffer || !p_vkQueueSubmit) return;
        p_vkWaitForFences(dev, 1, &g_fence, 1, UINT64_MAX);
        p_vkResetFences(dev, 1, &g_fence);
        if (p_vkResetCommandBuffer) p_vkResetCommandBuffer(g_cmd_buf, 0);
        VkCommandBufferBeginInfo bi = {42, NULL, 0x1, NULL};
        if (p_vkBeginCommandBuffer(g_cmd_buf, &bi) == 0) {
                p_vkEndCommandBuffer(g_cmd_buf);
                VkSubmitInfo si = {4, NULL, 0, NULL, NULL, 1, &g_cmd_buf, 0, NULL};
                p_vkQueueSubmit(queue, 1, &si, g_fence);
        }
}

void vk_gpu_destroy_pipeline(VkDevice dev)
{
        if (!dev) return;
        if (g_fence && p_vkDestroyFence) { p_vkDestroyFence(dev, g_fence, NULL); g_fence = 0; }
        if (g_cmd_pool && p_vkDestroyCommandPool) { p_vkDestroyCommandPool(dev, g_cmd_pool, NULL); g_cmd_pool = NULL; g_cmd_buf = NULL; }
}
void vk_gpu_blit_convert(uint8_t *dst, uint32_t dw, uint32_t dh, uint32_t dls, enum gs_color_format dfmt,
                         const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sls, enum gs_color_format sfmt)
{
        if (!dst || !src || dw == 0 || dh == 0 || sw == 0 || sh == 0) return;
        if (dw == sw && dh == sh && (dfmt == sfmt || ((dfmt == GS_BGRA || dfmt == GS_BGRX) && (sfmt == GS_BGRA || sfmt == GS_BGRX)) || ((dfmt == GS_RGBA) && (sfmt == GS_RGBA)))) {
                size_t rb = (size_t)dw * 4;
                for (uint32_t y = 0; y < dh; y++) memcpy(dst + (size_t)y * dls, src + (size_t)y * sls, rb);
                return;
        }
        bool sbgr = (sfmt == GS_BGRA || sfmt == GS_BGRX);
        for (uint32_t y = 0; y < dh; y++) {
                uint32_t sy = (uint32_t)(((uint64_t)y * sh) / dh);
                const uint8_t *srow = src + (size_t)sy * sls;
                uint8_t *drow = dst + (size_t)y * dls;
                for (uint32_t x = 0; x < dw; x++) {
                        uint32_t sx = (uint32_t)(((uint64_t)x * sw) / dw);
                        const uint8_t *sp = srow + (size_t)sx * 4;
                        uint8_t r = sbgr ? *(sp + 2) : *sp, g = *(sp + 1), b = sbgr ? *sp : *(sp + 2), a = *(sp + 3);
                        if (dfmt == GS_R8) *(drow + x) = (uint8_t)((77 * r + 150 * g + 29 * b) >> 8);
                        else if (dfmt == GS_R8G8) { *(drow + x * 2) = (uint8_t)(((-43 * r - 85 * g + 128 * b) >> 8) + 128); *(drow + x * 2 + 1) = (uint8_t)(((128 * r - 107 * g - 21 * b) >> 8) + 128); }
                        else if (dfmt == GS_R16) *(uint16_t *)(drow + x * 2) = (uint16_t)((77 * r + 150 * g + 29 * b) << 0);
                        else if (dfmt == GS_RG16) { uint16_t *p16 = (uint16_t *)(drow + x * 4); *p16 = (uint16_t)((((-43 * r - 85 * g + 128 * b) >> 8) + 128) << 8); *(p16 + 1) = (uint16_t)((((128 * r - 107 * g - 21 * b) >> 8) + 128) << 8); }
                        else if (dfmt == GS_BGRA || dfmt == GS_BGRX) { *(drow + x * 4) = b; *(drow + x * 4 + 1) = g; *(drow + x * 4 + 2) = r; *(drow + x * 4 + 3) = a; }
                        else { *(drow + x * 4) = r; *(drow + x * 4 + 1) = g; *(drow + x * 4 + 2) = b; *(drow + x * 4 + 3) = a; }
                }
        }
}
void vk_present_to_window(void *disp_in, uint32_t win_id, uint8_t *buf, uint32_t w, uint32_t h)
{
        if (vk_present_wayland(disp_in, buf, w, h)) return;
#if defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
        static void *xlib = NULL;
        static void *(*pXOpenDisplay)(const char *) = NULL;
        static void *(*pXDefaultGC)(void *, int) = NULL;
        static int (*pXDefaultScreen)(void *) = NULL;
        static void *(*pXDefaultVisual)(void *, int) = NULL;
        static void *(*pXCreateImage)(void *, void *, unsigned int, int, int, char *, unsigned int, unsigned int, int, int) = NULL;
        static int (*pXPutImage)(void *, unsigned long, void *, void *, int, int, int, int, unsigned int, unsigned int) = NULL;
        static int (*pXFlush)(void *) = NULL;
        static void *dpy = NULL;
        if (!xlib) {
                xlib = os_dlopen("libX11.so.6");
                if (xlib) {
                        pXOpenDisplay = (void *(*)(const char *))os_dlsym(xlib, "XOpenDisplay");
                        pXDefaultGC = (void *(*)(void *, int))os_dlsym(xlib, "XDefaultGC");
                        pXDefaultScreen = (int (*)(void *))os_dlsym(xlib, "XDefaultScreen");
                        pXDefaultVisual = (void *(*)(void *, int))os_dlsym(xlib, "XDefaultVisual");
                        pXCreateImage = (void *(*)(void *, void *, unsigned int, int, int, char *, unsigned int, unsigned int, int, int))os_dlsym(xlib, "XCreateImage");
                        pXPutImage = (int (*)(void *, unsigned long, void *, void *, int, int, int, int, unsigned int, unsigned int))os_dlsym(xlib, "XPutImage");
                        pXFlush = (int (*)(void *))os_dlsym(xlib, "XFlush");
                }
        }
        if (!dpy && pXOpenDisplay) dpy = disp_in ? disp_in : pXOpenDisplay(NULL);
        if (dpy && win_id && buf && w > 0 && h > 0 && pXCreateImage && pXPutImage && pXDefaultScreen && pXDefaultVisual && pXDefaultGC) {
                int scr = pXDefaultScreen(dpy);
                void *img = pXCreateImage(dpy, pXDefaultVisual(dpy, scr), 24, 2, 0, (char *)buf, w, h, 32, (int)(w * 4));
                if (img) { pXPutImage(dpy, (unsigned long)win_id, pXDefaultGC(dpy, scr), img, 0, 0, 0, 0, w, h); *((void **)img) = NULL; free(img); }
                if (pXFlush) pXFlush(dpy);
        }
#else
        UNUSED_PARAMETER(disp_in); UNUSED_PARAMETER(win_id); UNUSED_PARAMETER(buf); UNUSED_PARAMETER(w); UNUSED_PARAMETER(h);
#endif
}
