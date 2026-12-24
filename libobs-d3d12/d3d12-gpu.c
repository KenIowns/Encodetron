#include "d3d12-internal.h"

static void *g_d3d12_lib = NULL;
static void *g_dxgi_lib = NULL;
static void *g_d3dc_lib = NULL;

bool d3d12_init_runtime(void **out_dev, void **out_queue, char *gpu_name, size_t name_sz)
{
        *out_dev = NULL; *out_queue = NULL;
        snprintf(gpu_name, name_sz, "Direct3D 12 GPU");
#ifdef _WIN32
        typedef long (__stdcall *PFN_D3D12CreateDevice)(void *, int, const GUID *, void **);
        typedef long (__stdcall *PFN_CreateDXGIFactory1)(const GUID *, void **);
        if (!g_d3d12_lib) g_d3d12_lib = os_dlopen("d3d12.dll");
        if (!g_dxgi_lib) g_dxgi_lib = os_dlopen("dxgi.dll");
        if (!g_d3d12_lib) return false;
        PFN_D3D12CreateDevice pCreateDev = (PFN_D3D12CreateDevice)os_dlsym(g_d3d12_lib, "D3D12CreateDevice");
        if (!pCreateDev) return false;
        static const GUID iid_dev = {0x189819f1, 0x1db6, 0x4b57, {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};
        static const GUID iid_q = {0x0ec870a6, 0x5d7e, 0x4c22, {0x8c, 0xfc, 0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed}};
        void *dev = NULL;
        if (pCreateDev(NULL, 0xb000, &iid_dev, &dev) < 0 || !dev) return false;
        typedef struct { int Type; int Priority; int Flags; unsigned int NodeMask; } D3D12_COMMAND_QUEUE_DESC;
        D3D12_COMMAND_QUEUE_DESC qd = {0, 0, 0, 0};
        void **vtbl = *(void ***)dev;
        typedef long (__stdcall *PFN_CreateCommandQueue)(void *, const D3D12_COMMAND_QUEUE_DESC *, const GUID *, void **);
        void *queue = NULL;
        if (((PFN_CreateCommandQueue)vtbl[8])(dev, &qd, &iid_q, &queue) < 0 || !queue) {
                typedef unsigned long (__stdcall *PFN_Release)(void *);
                ((PFN_Release)vtbl[2])(dev);
                return false;
        }
        *out_dev = dev; *out_queue = queue;
        return true;
#else
        if (!g_d3d12_lib) g_d3d12_lib = os_dlopen("libvkd3d.so.1");
        if (!g_d3d12_lib) g_d3d12_lib = os_dlopen("libvkd3d.1.dylib");
        if (!g_d3d12_lib) return false;
        snprintf(gpu_name, name_sz, "Direct3D 12 (VKD3D)");
        return true;
#endif
}
void d3d12_shutdown_runtime(void)
{
        if (g_d3dc_lib) { os_dlclose(g_d3dc_lib); g_d3dc_lib = NULL; }
        if (g_dxgi_lib) { os_dlclose(g_dxgi_lib); g_dxgi_lib = NULL; }
        if (g_d3d12_lib) { os_dlclose(g_d3d12_lib); g_d3d12_lib = NULL; }
}

void *d3d12_compile_hlsl(const char *src, const char *entry, const char *target, size_t *out_sz)
{
        *out_sz = 0;
#ifdef _WIN32
        if (!src || !entry || !target) return NULL;
        if (!g_d3dc_lib) g_d3dc_lib = os_dlopen("d3dcompiler_47.dll");
        if (!g_d3dc_lib) return NULL;
        typedef long (__stdcall *PFN_D3DCompile)(const void *, size_t, const char *, const void *, void *, const char *, const char *, unsigned int, unsigned int, void **, void **);
        PFN_D3DCompile pCompile = (PFN_D3DCompile)os_dlsym(g_d3dc_lib, "D3DCompile");
        if (!pCompile) return NULL;
        void *blob = NULL, *err = NULL;
        if (pCompile(src, strlen(src), "encodetron.hlsl", NULL, NULL, entry, target, 0, 0, &blob, &err) < 0 || !blob) {
                if (err) { void **ev = *(void ***)err; ((unsigned long (__stdcall *)(void *))ev[2])(err); }
                return NULL;
        }
        void **bv = *(void ***)blob;
        void *ptr = ((void *(__stdcall *)(void *))bv[3])(blob);
        size_t sz = ((size_t (__stdcall *)(void *))bv[4])(blob);
        void *out = sz > 0 ? bmemdup(ptr, sz) : NULL;
        *out_sz = sz;
        ((unsigned long (__stdcall *)(void *))bv[2])(blob);
        return out;
#else
        UNUSED_PARAMETER(src); UNUSED_PARAMETER(entry); UNUSED_PARAMETER(target);
        return NULL;
#endif
}

void d3d12_present_to_window(void *win_ptr, uint32_t win_id, uint8_t *buf, uint32_t w, uint32_t h)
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
