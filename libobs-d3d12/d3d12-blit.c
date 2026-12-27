#include "d3d12-internal.h"
static inline uint8_t f16_u8(uint16_t h) {
    uint32_t s = (h >> 15) & 1u, e = (h >> 10) & 0x1fu, m = h & 0x3ffu;
    if (s || e == 0) return 0; if (e >= 15) return 255;
    int v = (int)(((float)(1024u + m) / (float)(1u << (25 - e))) * 255.0f + 0.5f);
    return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v));
}
static inline uint16_t u8_f16(uint8_t v) {
    if (v == 0) return 0; if (v == 255) return 0x3c00u;
    float f = (float)v / 255.0f; uint32_t x; memcpy(&x, &f, 4);
    int e = (int)((x >> 23) & 0xffu) - 127 + 15;
    return e <= 0 ? 0 : (e >= 31 ? 0x7c00u : (uint16_t)((e << 10) | ((x >> 13) & 0x3ffu)));
}
static inline uint8_t cl8(int v) { return (uint8_t)(v < 0 ? 0 : (v > 255 ? 255 : v)); }
void d3d12_gpu_blit_rect(uint8_t *dst, uint32_t dw, uint32_t dh, uint32_t dls, enum gs_color_format dfmt,
                         int dx, int dy, int dwidth, int dheight, bool blend,
                         const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sls, enum gs_color_format sfmt,
                         const uint8_t *uv, uint32_t uvw, uint32_t uvh, uint32_t uvls) {
    if (!dst || !src || !dw || !dh || !sw || !sh || dwidth <= 0 || dheight <= 0) return;
    int x0 = dx < 0 ? 0 : dx, y0 = dy < 0 ? 0 : dy;
    int x1 = (dx + dwidth) > (int)dw ? (int)dw : (dx + dwidth), y1 = (dy + dheight) > (int)dh ? (int)dh : (dy + dheight);
    if (x0 >= x1 || y0 >= y1) return;
    bool sbgr = (sfmt == GS_BGRA || sfmt == GS_BGRX), sf16 = (sfmt == GS_RGBA16F);
    bool sy8 = (sfmt == GS_R8 && uv && uvw && uvh), sy16 = (sfmt == GS_R16 && uv && uvw && uvh);
    for (int y = y0; y < y1; y++) {
        uint32_t sy = (uint32_t)(((uint64_t)(y - dy) * sh) / (uint32_t)dheight); if (sy >= sh) sy = sh - 1;
        const uint8_t *sr = src + (size_t)sy * sls; uint8_t *dr = dst + (size_t)y * dls;
        uint32_t uvy = uvh ? (uint32_t)(((uint64_t)sy * uvh) / sh) : 0; if (uvh && uvy >= uvh) uvy = uvh - 1;
        const uint8_t *uvr = uv ? (uv + (size_t)uvy * uvls) : NULL;
        for (int x = x0; x < x1; x++) {
            uint32_t sx = (uint32_t)(((uint64_t)(x - dx) * sw) / (uint32_t)dwidth); if (sx >= sw) sx = sw - 1;
            uint8_t r, g, b, a = 255;
            if (sy8) {
                uint32_t uvx = (uint32_t)(((uint64_t)sx * uvw) / sw); if (uvx >= uvw) uvx = uvw - 1;
                int Y = (int)sr[sx] - 16, U = (int)uvr[uvx * 2] - 128, V = (int)uvr[uvx * 2 + 1] - 128, c = Y < 0 ? 0 : Y * 298;
                r = cl8((c + 459 * V + 128) >> 8); g = cl8((c - 55 * U - 136 * V + 128) >> 8); b = cl8((c + 541 * U + 128) >> 8);
            } else if (sy16) {
                uint32_t uvx = (uint32_t)(((uint64_t)sx * uvw) / sw); if (uvx >= uvw) uvx = uvw - 1;
                int Y = (int)(((const uint16_t *)sr)[sx] >> 8) - 16; const uint16_t *up = (const uint16_t *)(uvr + uvx * 4);
                int U = (int)(up[0] >> 8) - 128, V = (int)(up[1] >> 8) - 128, c = Y < 0 ? 0 : Y * 298;
                r = cl8((c + 459 * V + 128) >> 8); g = cl8((c - 55 * U - 136 * V + 128) >> 8); b = cl8((c + 541 * U + 128) >> 8);
            } else if (sf16) {
                const uint16_t *p = (const uint16_t *)(sr + (size_t)sx * 8);
                r = f16_u8(p[0]); g = f16_u8(p[1]); b = f16_u8(p[2]); a = f16_u8(p[3]);
            } else if (sfmt == GS_R8 || sfmt == GS_A8) { r = g = b = sr[sx]; }
            else { const uint8_t *p = sr + (size_t)sx * 4; r = sbgr ? p[2] : p[0]; g = p[1]; b = sbgr ? p[0] : p[2]; a = (sfmt == GS_BGRX) ? 255 : p[3]; }
            if (blend && a == 0) continue;
            if (dfmt == GS_RGBA16F) { uint16_t *p = (uint16_t *)(dr + (size_t)x * 8); p[0] = u8_f16(r); p[1] = u8_f16(g); p[2] = u8_f16(b); p[3] = u8_f16(a); }
            else if (dfmt == GS_R8) dr[x] = (uint8_t)((77 * r + 150 * g + 29 * b) >> 8);
            else if (dfmt == GS_R8G8) { dr[x * 2] = (uint8_t)(((-43 * r - 85 * g + 128 * b) >> 8) + 128); dr[x * 2 + 1] = (uint8_t)(((128 * r - 107 * g - 21 * b) >> 8) + 128); }
            else if (dfmt == GS_R16) ((uint16_t *)dr)[x] = (uint16_t)(77 * r + 150 * g + 29 * b);
            else if (dfmt == GS_RG16) { uint16_t *p = (uint16_t *)(dr + x * 4); p[0] = (uint16_t)((((-43 * r - 85 * g + 128 * b) >> 8) + 128) << 8); p[1] = (uint16_t)((((128 * r - 107 * g - 21 * b) >> 8) + 128) << 8); }
            else {
                bool dbgr = (dfmt == GS_BGRA || dfmt == GS_BGRX); uint8_t *dp = dr + (size_t)x * 4;
                if (blend && a < 255) { uint8_t d0 = dbgr ? dp[2] : dp[0], d1 = dp[1], d2 = dbgr ? dp[0] : dp[2]; uint32_t ia = 255 - a; r = (uint8_t)((r * a + d0 * ia) / 255); g = (uint8_t)((g * a + d1 * ia) / 255); b = (uint8_t)((b * a + d2 * ia) / 255); }
                dp[0] = dbgr ? b : r; dp[1] = g; dp[2] = dbgr ? r : b; dp[3] = 255;
            }
        }
    }
}
void d3d12_gpu_blit_convert(uint8_t *dst, uint32_t dw, uint32_t dh, uint32_t dls, enum gs_color_format dfmt,
                            const uint8_t *src, uint32_t sw, uint32_t sh, uint32_t sls, enum gs_color_format sfmt) {
    d3d12_gpu_blit_rect(dst, dw, dh, dls, dfmt, 0, 0, (int)dw, (int)dh, false, src, sw, sh, sls, sfmt, NULL, 0, 0, 0);
}
