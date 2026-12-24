#include "vk-internal.h"

static inline uint8_t f16_to_u8(uint16_t h)
{
        uint32_t s = (h >> 15) & 1u, e = (h >> 10) & 0x1fu, m = h & 0x3ffu;
        if (s || e == 0) return 0;
        if (e >= 15) return 255;
        int v = (int)(((float)(1024u + m) / (float)(1u << (25 - e))) * 255.0f + 0.5f);
        return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}

static inline uint16_t u8_to_f16(uint8_t v)
{
        if (v == 0) return 0;
        if (v == 255) return 0x3c00u;
        float f = (float)v / 255.0f;
        uint32_t x; memcpy(&x, &f, 4);
        int e = (int)((x >> 23) & 0xffu) - 127 + 15;
        return e <= 0 ? 0 : (e >= 31 ? 0x7c00u : (uint16_t)((e << 10) | ((x >> 13) & 0x3ffu)));
}

void vk_gpu_blit_convert(uint8_t *dst, uint32_t dw, uint32_t dh, uint32_t dls, enum gs_color_format dfmt,
                         const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sls, enum gs_color_format sfmt)
{
        if (!dst || !src || dw == 0 || dh == 0 || sw == 0 || sh == 0) return;
        bool sbgr = (sfmt == GS_BGRA || sfmt == GS_BGRX), sf16 = (sfmt == GS_RGBA16F), has_a = (sfmt == GS_BGRA || sfmt == GS_RGBA || sfmt == GS_RGBA16F);
        for (uint32_t y = 0; y < dh; y++) {
                uint32_t sy = (uint32_t)(((uint64_t)y * sh) / dh);
                const uint8_t *srow = src + (size_t)sy * sls; uint8_t *drow = dst + (size_t)y * dls;
                for (uint32_t x = 0; x < dw; x++) {
                        uint32_t sx = (uint32_t)(((uint64_t)x * sw) / dw);
                        uint8_t r, g, b, a;
                        if (sf16) { const uint16_t *p = (const uint16_t *)(srow + (size_t)sx * 8); r = f16_to_u8(p[0]); g = f16_to_u8(p[1]); b = f16_to_u8(p[2]); a = f16_to_u8(p[3]); }
                        else { const uint8_t *p = srow + (size_t)sx * 4; r = sbgr ? p[2] : p[0]; g = p[1]; b = sbgr ? p[0] : p[2]; a = (sfmt == GS_BGRX) ? 255 : p[3]; }
                        if (has_a && a == 0 && (dfmt == GS_RGBA16F || dfmt == GS_RGBA || dfmt == GS_BGRA)) continue;
                        if (has_a && a < 255 && dfmt == GS_RGBA16F) {
                                uint16_t *dp = (uint16_t *)(drow + (size_t)x * 8);
                                uint32_t ia = 255u - a;
                                r = (uint8_t)((r * a + f16_to_u8(dp[0]) * ia) / 255u);
                                g = (uint8_t)((g * a + f16_to_u8(dp[1]) * ia) / 255u);
                                b = (uint8_t)((b * a + f16_to_u8(dp[2]) * ia) / 255u);
                                a = (uint8_t)(a + (f16_to_u8(dp[3]) * ia) / 255u);
                        }
                        if (dfmt == GS_RGBA16F) { uint16_t *p = (uint16_t *)(drow + (size_t)x * 8); p[0] = u8_to_f16(r); p[1] = u8_to_f16(g); p[2] = u8_to_f16(b); p[3] = u8_to_f16(a); }
                        else if (dfmt == GS_R8) drow[x] = (uint8_t)((77 * r + 150 * g + 29 * b) >> 8);
                        else if (dfmt == GS_R8G8) { drow[x * 2] = (uint8_t)(((-43 * r - 85 * g + 128 * b) >> 8) + 128); drow[x * 2 + 1] = (uint8_t)(((128 * r - 107 * g - 21 * b) >> 8) + 128); }
                        else if (dfmt == GS_R16) ((uint16_t *)drow)[x] = (uint16_t)(77 * r + 150 * g + 29 * b);
                        else if (dfmt == GS_RG16) { uint16_t *p = (uint16_t *)(drow + x * 4); p[0] = (uint16_t)((((-43 * r - 85 * g + 128 * b) >> 8) + 128) << 8); p[1] = (uint16_t)((((128 * r - 107 * g - 21 * b) >> 8) + 128) << 8); }
                        else if (dfmt == GS_BGRA || dfmt == GS_BGRX) { drow[x * 4] = b; drow[x * 4 + 1] = g; drow[x * 4 + 2] = r; drow[x * 4 + 3] = a; }
                        else { drow[x * 4] = r; drow[x * 4 + 1] = g; drow[x * 4 + 2] = b; drow[x * 4 + 3] = a; }
                }
        }
}
