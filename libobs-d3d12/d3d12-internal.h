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
void d3d12_present_to_window(void *win_ptr, uint32_t win_id, uint8_t *buf, uint32_t w, uint32_t h);
