#include "d3d9-internal.h"

static void *g_d3d9_lib = NULL;

bool d3d9_init_runtime(void **out_d3d, void **out_dev, char *gpu_name, size_t name_sz)
{
        *out_d3d = NULL; *out_dev = NULL;
        snprintf(gpu_name, name_sz, "Direct3D 9 GPU");
#ifdef _WIN32
        typedef void *(__stdcall *PFN_Direct3DCreate9)(unsigned int);
        if (!g_d3d9_lib) g_d3d9_lib = os_dlopen("d3d9.dll");
        if (!g_d3d9_lib) return false;
        PFN_Direct3DCreate9 pCreate9 = (PFN_Direct3DCreate9)os_dlsym(g_d3d9_lib, "Direct3DCreate9");
        if (!pCreate9) return false;
        void *d3d = pCreate9(32);
        if (!d3d) d3d = pCreate9(31);
        if (!d3d) return false;
        void **vtbl = *(void ***)d3d;
        char ident[1100]; memset(ident, 0, sizeof(ident));
        typedef long (__stdcall *PFN_GetAdapterId)(void *, unsigned int, unsigned long, void *);
        if (((PFN_GetAdapterId)vtbl[5])(d3d, 0, 0, ident) >= 0 && ident[512]) snprintf(gpu_name, name_sz, "%s", ident + 512);
        HWND focus = GetDesktopWindow();
        unsigned int pp[14]; memset(pp, 0, sizeof(pp));
        pp[0] = 64; pp[1] = 64; pp[2] = 21; pp[3] = 1; pp[6] = 1; pp[7] = (unsigned int)(uintptr_t)focus; pp[8] = 1; pp[13] = 0x80000000u;
        typedef long (__stdcall *PFN_CreateDev)(void *, unsigned int, int, HWND, unsigned long, void *, void **);
        void *dev = NULL;
        if (((PFN_CreateDev)vtbl[16])(d3d, 0, 1, focus, 0x40u, pp, &dev) < 0)
                ((PFN_CreateDev)vtbl[16])(d3d, 0, 1, focus, 0x20u, pp, &dev);
        *out_d3d = d3d; *out_dev = dev;
        return true;
#else
        return false;
#endif
}

void d3d9_shutdown_runtime(void *d3d, void *dev)
{
#ifdef _WIN32
        if (dev) { void **v = *(void ***)dev; ((unsigned long (__stdcall *)(void *))v[2])(dev); }
        if (d3d) { void **v = *(void ***)d3d; ((unsigned long (__stdcall *)(void *))v[2])(d3d); }
#else
        UNUSED_PARAMETER(d3d); UNUSED_PARAMETER(dev);
#endif
        if (g_d3d9_lib) { os_dlclose(g_d3d9_lib); g_d3d9_lib = NULL; }
}

void d3d9_present_to_window(void *win_ptr, uint32_t win_id, uint8_t *buf, uint32_t w, uint32_t h)
{
#ifdef _WIN32
        HWND hw = (HWND)win_ptr;
        if (hw && buf && w > 0 && h > 0) {
                uint32_t bi[10] = {40, w, (uint32_t)(-(int32_t)h), (32u << 16) | 1u, 0, w * h * 4, 0, 0, 0, 0};
                HDC dc = GetDC(hw);
                if (dc) { StretchDIBits(dc, 0, 0, (int)w, (int)h, 0, 0, (int)w, (int)h, buf, (const BITMAPINFO *)bi, DIB_RGB_COLORS, SRCCOPY); ReleaseDC(hw, dc); }
        }
        UNUSED_PARAMETER(win_id);
#else
        UNUSED_PARAMETER(win_ptr); UNUSED_PARAMETER(win_id); UNUSED_PARAMETER(buf); UNUSED_PARAMETER(w); UNUSED_PARAMETER(h);
#endif
}
