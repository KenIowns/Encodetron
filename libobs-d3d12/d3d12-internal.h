#pragma once
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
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

bool d3d12_init_runtime(void **out_dev, void **out_queue, char *gpu_name, size_t name_sz);
void d3d12_shutdown_runtime(void);
void *d3d12_compile_hlsl(const char *src, const char *entry, const char *target, size_t *out_sz);
void d3d12_gpu_blit_convert(uint8_t *dst, uint32_t dw, uint32_t dh, uint32_t dls, enum gs_color_format dfmt, const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sls, enum gs_color_format sfmt);
void d3d12_gpu_blit_rect(uint8_t *dst, uint32_t dw, uint32_t dh, uint32_t dls, enum gs_color_format dfmt, int dst_x, int dst_y, int dst_w, int dst_h, bool blend, const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sls, enum gs_color_format sfmt, const uint8_t *uv_src, uint32_t uv_w, uint32_t uv_h, uint32_t uv_ls);
void d3d12_present_to_window(void *win_ptr, uint32_t win_id, uint8_t *buf, uint32_t w, uint32_t h);
bool d3d12_dxgi_enum_monitor(int idx, struct gs_monitor_info *info);
void *d3d12_dxgi_dup_create(int monitor_idx, uint32_t *out_w, uint32_t *out_h);
void d3d12_dxgi_dup_destroy(void *dup);
bool d3d12_dxgi_dup_acquire(void *dup, uint8_t *dst_bgra, uint32_t w, uint32_t h, uint32_t ls);
bool d3d12_dxgi_read_shared(uint32_t handle, bool nt_handle, uint8_t **out_buf, uint32_t *out_w, uint32_t *out_h, uint32_t *out_ls);
