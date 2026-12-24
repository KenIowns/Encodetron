#pragma once
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <stdbool.h>
#include <stdint.h>
#include <util/bmem.h>
#include <util/platform.h>
#include <util/darray.h>
#include <util/dstr.h>
#include <graphics/graphics.h>
#include <graphics/graphics-internal.h>
#include <graphics/effect-parser.h>
#include <graphics/matrix3.h>
#include <graphics/matrix4.h>
#include <graphics/vec2.h>
#include <graphics/vec3.h>
#include <graphics/vec4.h>

#ifdef _WIN32
#define VK_CALL __stdcall
#else
#define VK_CALL
#endif

typedef uint32_t VkFlags;
typedef uint64_t VkDeviceSize;
typedef uint32_t VkBool32;
typedef struct VkInstance_T *VkInstance;
typedef struct VkPhysicalDevice_T *VkPhysicalDevice;
typedef struct VkDevice_T *VkDevice;
typedef struct VkQueue_T *VkQueue;
typedef struct VkCommandPool_T *VkCommandPool;
typedef struct VkCommandBuffer_T *VkCommandBuffer;
typedef uint64_t VkDeviceMemory;
typedef uint64_t VkBuffer;
typedef uint64_t VkImage;
typedef uint64_t VkImageView;
typedef uint64_t VkSampler;
typedef uint64_t VkShaderModule;
typedef uint64_t VkDescriptorSetLayout;
typedef uint64_t VkDescriptorPool;
typedef uint64_t VkDescriptorSet;
typedef uint64_t VkPipelineLayout;
typedef uint64_t VkRenderPass;
typedef uint64_t VkFramebuffer;
typedef uint64_t VkPipeline;
typedef uint64_t VkFence;
typedef uint64_t VkSemaphore;
typedef uint64_t VkSurfaceKHR;
typedef uint64_t VkSwapchainKHR;
typedef void (VK_CALL *PFN_vkVoidFunction)(void);
bool vk_init_shaderc(void);
uint32_t *vk_compile_glsl_to_spv(const char *glsl, bool is_fragment, size_t *out_bytes);
bool vk_gpu_init_pipeline(PFN_vkVoidFunction (*gipa)(VkInstance, const char *), VkInstance inst, VkDevice dev);
uint64_t vk_gpu_create_image(VkDevice dev, uint32_t w, uint32_t h, int vk_fmt);
void vk_gpu_destroy_image(VkDevice dev, uint64_t img);
uint64_t vk_gpu_create_sampler(VkDevice dev, bool linear, float max_aniso);
void vk_gpu_destroy_sampler(VkDevice dev, uint64_t smp);
void vk_gpu_submit_frame(VkDevice dev, VkQueue queue);
void vk_gpu_destroy_pipeline(VkDevice dev);
void vk_gpu_blit_convert(uint8_t *dst, uint32_t dw, uint32_t dh, uint32_t dls, enum gs_color_format dfmt, const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sls, enum gs_color_format sfmt);
void vk_present_to_window(void *disp_in, uint32_t win_id, uint8_t *buf, uint32_t w, uint32_t h);
bool vk_present_wayland(void *surf_ptr, uint8_t *buf, uint32_t w, uint32_t h);

void vk_destroy_wayland_surface(void *surf_ptr);
