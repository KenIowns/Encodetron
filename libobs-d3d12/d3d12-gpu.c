#include "d3d12-internal.h"
static void *g_d3d12_lib = NULL, *g_d3d11_lib = NULL, *g_dxgi_lib = NULL, *g_d3dc_lib = NULL;
static void *g_d12_dev = NULL, *g_d11_dev = NULL, *g_d11_ctx = NULL, *g_adapter = NULL;
static void d12_rel(void **p) { if (p && *p) { void **v = *(void ***)*p; ((unsigned long (__stdcall *)(void *))v[2])(*p); *p = NULL; } }
bool d3d12_init_runtime(void **out_dev, void **out_queue, char *gpu_name, size_t name_sz) {
    *out_dev = NULL; *out_queue = NULL; snprintf(gpu_name, name_sz, "Direct3D 12 GPU");
#ifdef _WIN32
    typedef long (__stdcall *PFN_D12)(void *, int, const GUID *, void **);
    typedef long (__stdcall *PFN_Fac)(const GUID *, void **);
    typedef long (__stdcall *PFN_D11)(void *, int, void *, unsigned int, const int *, unsigned int, unsigned int, void **, int *, void **);
    if (!g_d3d12_lib) g_d3d12_lib = os_dlopen("d3d12.dll");
    if (!g_d3d11_lib) g_d3d11_lib = os_dlopen("d3d11.dll");
    if (!g_dxgi_lib) g_dxgi_lib = os_dlopen("dxgi.dll");
    if (!g_d3d12_lib) return false;
    PFN_D12 pD12 = (PFN_D12)os_dlsym(g_d3d12_lib, "D3D12CreateDevice"); if (!pD12) return false;
    static const GUID iid_fac = {0x770aae78, 0xf26f, 0x4ebb, {0xa3, 0x59, 0x7c, 0xf3, 0xd3, 0x19, 0xac, 0x80}};
    static const GUID iid_dev = {0x189819f1, 0x1db6, 0x4b57, {0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7}};
    static const GUID iid_q = {0x0ec870a6, 0x5d7e, 0x4c22, {0x8c, 0xfc, 0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed}};
    if (g_dxgi_lib) {
        PFN_Fac pFac = (PFN_Fac)os_dlsym(g_dxgi_lib, "CreateDXGIFactory1"); void *fac = NULL;
        if (pFac && pFac(&iid_fac, &fac) >= 0 && fac) {
            void **ft = *(void ***)fac;
            if (((long (__stdcall *)(void *, unsigned int, void **))ft[12])(fac, 0, &g_adapter) >= 0 && g_adapter) {
                struct { wchar_t Desc[128]; uint32_t a,b,c,d; size_t e,f,g; LUID l; uint32_t fl; } desc;
                void **at = *(void ***)g_adapter;
                if (((long (__stdcall *)(void *, void *))at[10])(g_adapter, &desc) >= 0) {
                    char nm[128] = {0}; WideCharToMultiByte(CP_UTF8, 0, desc.Desc, -1, nm, sizeof(nm), NULL, NULL);
                    if (nm[0]) snprintf(gpu_name, name_sz, "%s (Direct3D 12)", nm);
                }
            }
            d12_rel(&fac);
        }
    }
    void *dev = NULL;
    if (pD12(g_adapter, 0xb000, &iid_dev, &dev) < 0 || !dev) { if (pD12(NULL, 0xb000, &iid_dev, &dev) < 0 || !dev) return false; }
    struct { int Type, Priority, Flags; unsigned int NodeMask; } qd = {0, 0, 0, 0};
    void **vt = *(void ***)dev, *q = NULL;
    if (((long (__stdcall *)(void *, const void *, const GUID *, void **))vt[8])(dev, &qd, &iid_q, &q) < 0 || !q) { d12_rel(&dev); return false; }
    if (g_d3d11_lib) { PFN_D11 p11 = (PFN_D11)os_dlsym(g_d3d11_lib, "D3D11CreateDevice"); int fl = 0xb100; if (p11) p11(g_adapter, g_adapter ? 0 : 1, NULL, 0x20, &fl, 1, 7, &g_d11_dev, NULL, &g_d11_ctx); }
    g_d12_dev = dev; *out_dev = dev; *out_queue = q; return true;
#else
    if (!g_d3d12_lib) g_d3d12_lib = os_dlopen("libvkd3d.so.1");
    if (!g_d3d12_lib) g_d3d12_lib = os_dlopen("libvkd3d.1.dylib");
    if (!g_d3d12_lib) return false;
    snprintf(gpu_name, name_sz, "Direct3D 12 (VKD3D)"); return true;
#endif
}
void d3d12_cleanup_sc(void); void d3d12_shutdown_runtime(void) { d3d12_cleanup_sc();
    d12_rel(&g_d11_ctx); d12_rel(&g_d11_dev); d12_rel(&g_adapter);
    if (g_d3dc_lib) { os_dlclose(g_d3dc_lib); g_d3dc_lib = NULL; }
    if (g_d3d11_lib) { os_dlclose(g_d3d11_lib); g_d3d11_lib = NULL; }
    if (g_dxgi_lib) { os_dlclose(g_dxgi_lib); g_dxgi_lib = NULL; }
    if (g_d3d12_lib) { os_dlclose(g_d3d12_lib); g_d3d12_lib = NULL; }
}
void *d3d12_compile_hlsl(const char *src, const char *entry, const char *target, size_t *out_sz) {
    *out_sz = 0;
#ifdef _WIN32
    if (!src || !entry || !target) return NULL;
    if (!g_d3dc_lib) g_d3dc_lib = os_dlopen("d3dcompiler_47.dll");
    if (!g_d3dc_lib) return NULL;
    typedef long (__stdcall *PFN_C)(const void *, size_t, const char *, const void *, void *, const char *, const char *, unsigned int, unsigned int, void **, void **);
    PFN_C pC = (PFN_C)os_dlsym(g_d3dc_lib, "D3DCompile"); if (!pC) return NULL;
    void *blob = NULL, *err = NULL;
    if (pC(src, strlen(src), "encodetron.hlsl", NULL, NULL, entry, target, 0, 0, &blob, &err) < 0 || !blob) { d12_rel(&err); return NULL; }
    void **bv = *(void ***)blob; void *ptr = ((void *(__stdcall *)(void *))bv[3])(blob); size_t sz = ((size_t (__stdcall *)(void *))bv[4])(blob);
    void *out = sz > 0 ? bmemdup(ptr, sz) : NULL; *out_sz = sz; d12_rel(&blob); return out;
#else
    (void)src; (void)entry; (void)target; return NULL;
#endif
}
#ifdef _WIN32
struct d12_dxgi_dup { void *dup, *stage; uint32_t w, h; };
static void *d12_get_o1(int idx) {
    if (!g_adapter) return NULL;
    void **tbl = *(void ***)g_adapter, *out = NULL;
    if (((long (__stdcall *)(void *, unsigned int, void **))tbl[7])(g_adapter, (unsigned int)idx, &out) < 0 || !out) return NULL;
    static const GUID iid_o1 = {0x00cd08da, 0x3300, 0x41c5, {0x8b, 0xe6, 0xe0, 0x7d, 0x56, 0x8e, 0x32, 0xf1}};
    void **ot = *(void ***)out, *o1 = NULL; ((long (__stdcall *)(void *, const GUID *, void **))ot[0])(out, &iid_o1, &o1);
    d12_rel(&out); return o1;
}
bool d3d12_dxgi_enum_monitor(int idx, struct gs_monitor_info *info) {
    if (!info) return false;
    void *o1 = d12_get_o1(idx); if (!o1) return false;
    struct { wchar_t n[32]; RECT rc; int att, rot; HMONITOR mon; } d;
    void **t = *(void ***)o1; long hr = ((long (__stdcall *)(void *, void *))t[7])(o1, &d); d12_rel(&o1);
    if (hr < 0) return false;
    info->x = d.rc.left; info->y = d.rc.top; info->cx = d.rc.right - d.rc.left; info->cy = d.rc.bottom - d.rc.top; info->rotation_degrees = 0; return true;
}
void *d3d12_dxgi_dup_create(int m, uint32_t *ow, uint32_t *oh) {
    if (!g_d11_dev) return NULL;
    void *o1 = d12_get_o1(m); if (!o1) return NULL;
    void **t = *(void ***)o1, *dup = NULL; long hr = ((long (__stdcall *)(void *, void *, void **))t[22])(o1, g_d11_dev, &dup); d12_rel(&o1);
    if (hr < 0 || !dup) return NULL;
    struct { uint32_t w, h, rn, rd; int fmt, sc, sq; uint32_t u, b, c, mc; } sd;
    void **dt = *(void ***)dup; ((void (__stdcall *)(void *, void *))dt[7])(dup, &sd);
    if (ow) *ow = sd.w; if (oh) *oh = sd.h;
    struct d12_dxgi_dup *r = bzalloc(sizeof(*r)); r->dup = dup; r->w = sd.w; r->h = sd.h; return r;
}
void d3d12_dxgi_dup_destroy(void *p) { struct d12_dxgi_dup *r = p; if (r) { d12_rel(&r->stage); d12_rel(&r->dup); bfree(r); } }
bool d3d12_dxgi_dup_acquire(void *p, uint8_t *dst, uint32_t w, uint32_t h, uint32_t ls) {
    struct d12_dxgi_dup *r = p; if (!r || !r->dup || !g_d11_dev || !g_d11_ctx || !dst) return false;
    void **dt = *(void ***)r->dup, *res = NULL; char fi[64] = {0};
    if (((long (__stdcall *)(void *, uint32_t, void *, void **))dt[8])(r->dup, 0, fi, &res) < 0 || !res) return false;
    static const GUID iid_t2 = {0x6f15aec7, 0xd208, 0x4e8c, {0xa1, 0xb4, 0xf6, 0x05, 0xf4, 0x87, 0xda, 0xb8}};
    void **rt = *(void ***)res, *t2 = NULL; ((long (__stdcall *)(void *, const GUID *, void **))rt[0])(res, &iid_t2, &t2); d12_rel(&res);
    if (!t2) { ((long (__stdcall *)(void *))dt[14])(r->dup); return false; }
    if (!r->stage) {
        struct { uint32_t w, h, m, a, f, sc, sq, u, b, c, mc; } td = { r->w, r->h, 1, 1, 87, 1, 0, 3, 0, 0x30000, 0 };
        void **d11t = *(void ***)g_d11_dev; ((long (__stdcall *)(void *, const void *, const void *, void **))d11t[5])(g_d11_dev, &td, NULL, &r->stage);
    }
    if (r->stage) {
        void **ct = *(void ***)g_d11_ctx; ((void (__stdcall *)(void *, void *, void *))ct[47])(g_d11_ctx, r->stage, t2);
        struct { void *pData; uint32_t RowPitch, DepthPitch; } map = {0};
        if (((long (__stdcall *)(void *, void *, uint32_t, int, uint32_t, void *))ct[14])(g_d11_ctx, r->stage, 0, 1, 0, &map) >= 0 && map.pData) {
            uint32_t cw = w < r->w ? w : r->w, ch = h < r->h ? h : r->h;
            for (uint32_t y = 0; y < ch; y++) memcpy(dst + (size_t)y * ls, (const uint8_t *)map.pData + (size_t)y * map.RowPitch, (size_t)cw * 4);
            ((void (__stdcall *)(void *, void *, uint32_t))ct[15])(g_d11_ctx, r->stage, 0);
        }
    }
    d12_rel(&t2); ((long (__stdcall *)(void *))dt[14])(r->dup); return true;
}
bool d3d12_dxgi_read_shared(uint32_t h, bool nt, uint8_t **ob, uint32_t *ow, uint32_t *oh, uint32_t *ols) {
    (void)nt; if (!g_d11_dev || !g_d11_ctx || !h || !ob) return false;
    static const GUID iid_t2 = {0x6f15aec7, 0xd208, 0x4e8c, {0xa1, 0xb4, 0xf6, 0x05, 0xf4, 0x87, 0xda, 0xb8}};
    void **d11t = *(void ***)g_d11_dev, *t2 = NULL;
        if (nt) {
        static const GUID iid_d1 = {0xa04bfb29, 0x08ef, 0x43d6, {0xa4, 0x9c, 0xa9, 0xbd, 0xbd, 0xcb, 0xe6, 0x86}};
        void *d1 = NULL; ((long (__stdcall *)(void *, const GUID *, void **))d11t[0])(g_d11_dev, &iid_d1, &d1);
        if (d1) { void **d1t = *(void ***)d1; ((long (__stdcall *)(void *, void *, const GUID *, void **))d1t[8])(d1, (void *)(uintptr_t)h, &iid_t2, &t2); d12_rel(&d1); }
    } else {
        ((long (__stdcall *)(void *, void *, const GUID *, void **))d11t[28])(g_d11_dev, (void *)(uintptr_t)h, &iid_t2, &t2);
    }
    if (!t2) return false;
    struct { uint32_t w, h, m, a, f, sc, sq, u, b, c, mc; } sd;
    void **t2t = *(void ***)t2; ((void (__stdcall *)(void *, void *))t2t[10])(t2, &sd);
    if (!sd.w || !sd.h) { d12_rel(&t2); return false; }
    struct { uint32_t w, h, m, a, f, sc, sq, u, b, c, mc; } td = { sd.w, sd.h, 1, 1, 87, 1, 0, 3, 0, 0x30000, 0 };
    void *st = NULL; ((long (__stdcall *)(void *, const void *, const void *, void **))d11t[5])(g_d11_dev, &td, NULL, &st);
    if (!st) { d12_rel(&t2); return false; }
    void **ct = *(void ***)g_d11_ctx; ((void (__stdcall *)(void *, void *, void *))ct[47])(g_d11_ctx, st, t2);
    struct { void *pData; uint32_t RowPitch, DepthPitch; } map = {0}; bool ok = false;
    if (((long (__stdcall *)(void *, void *, uint32_t, int, uint32_t, void *))ct[14])(g_d11_ctx, st, 0, 1, 0, &map) >= 0 && map.pData) {
        if (!*ob) *ob = bmalloc((size_t)sd.w * sd.h * 4);
        for (uint32_t y = 0; y < sd.h; y++) memcpy(*ob + (size_t)y * sd.w * 4, (const uint8_t *)map.pData + (size_t)y * map.RowPitch, (size_t)sd.w * 4);
        ((void (__stdcall *)(void *, void *, uint32_t))ct[15])(g_d11_ctx, st, 0);
        if (ow) *ow = sd.w; if (oh) *oh = sd.h; if (ols) *ols = sd.w * 4; ok = true;
    }
    d12_rel(&st); d12_rel(&t2); return ok;
}
static struct { HWND hw; void *sc, *stg; uint32_t w, h; } g_sc[8];
void d3d12_cleanup_sc(void) {
    for (int i = 0; i < 8; i++) { d12_rel(&g_sc[i].stg); d12_rel(&g_sc[i].sc); g_sc[i].hw = NULL; }
}
void d3d12_present_to_window(void *wp, uint32_t wi, uint8_t *buf, uint32_t w, uint32_t h) {
    HWND hw = (HWND)wp; (void)wi;
    if (!hw || !IsWindow(hw) || !buf || !w || !h || !g_d11_dev || !g_d11_ctx || !g_dxgi_lib) return;
    int slot = -1;
    for (int i = 0; i < 8; i++) if (g_sc[i].hw == hw) { slot = i; break; }
    if (slot < 0) for (int i = 0; i < 8; i++) if (!g_sc[i].hw) { slot = i; break; }
    if (slot < 0) slot = 0;
    if (g_sc[slot].hw != hw || g_sc[slot].w != w || g_sc[slot].h != h || !g_sc[slot].sc) {
        d12_rel(&g_sc[slot].stg); d12_rel(&g_sc[slot].sc); g_sc[slot].hw = hw; g_sc[slot].w = w; g_sc[slot].h = h;
        typedef long (__stdcall *PFN_F2)(const GUID *, void **);
        PFN_F2 pF2 = (PFN_F2)os_dlsym(g_dxgi_lib, "CreateDXGIFactory1");
        static const GUID iid_f2 = {0x50c83a1c, 0xe072, 0x4c48, {0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0}};
        void *f2 = NULL;
        if (pF2 && pF2(&iid_f2, &f2) >= 0 && f2) {
            struct { uint32_t w, h; int fmt, st; uint32_t sc, sq, u, cnt; int scl, sw, al; uint32_t fl; } sd = { w, h, 87, 0, 1, 0, 0x20, 2, 0, 4, 0, 0 };
            void **ft = *(void ***)f2;
            ((long (__stdcall *)(void *, void *, HWND, const void *, const void *, void *, void **))ft[15])(f2, g_d11_dev, hw, &sd, NULL, NULL, &g_sc[slot].sc);
            d12_rel(&f2);
        }
        struct { uint32_t w, h, m, a, f, sc, sq, u, b, c, mc; } td = { w, h, 1, 1, 87, 1, 0, 0, 8, 0, 0 };
        void **d11t = *(void ***)g_d11_dev;
        ((long (__stdcall *)(void *, const void *, const void *, void **))d11t[5])(g_d11_dev, &td, NULL, &g_sc[slot].stg);
    }
    if (g_sc[slot].sc && g_sc[slot].stg) {
        void **ct = *(void ***)g_d11_ctx;
        ((void (__stdcall *)(void *, void *, uint32_t, const void *, const void *, uint32_t, uint32_t))ct[48])(g_d11_ctx, g_sc[slot].stg, 0, NULL, buf, w * 4, 0);
        static const GUID iid_t2 = {0x6f15aec7, 0xd208, 0x4e8c, {0xa1, 0xb4, 0xf6, 0x05, 0xf4, 0x87, 0xda, 0xb8}};
        void **st = *(void ***)g_sc[slot].sc, *bb = NULL;
        if (((long (__stdcall *)(void *, uint32_t, const GUID *, void **))st[9])(g_sc[slot].sc, 0, &iid_t2, &bb) >= 0 && bb) {
            ((void (__stdcall *)(void *, void *, void *))ct[47])(g_d11_ctx, bb, g_sc[slot].stg);
            d12_rel(&bb);
        }
        ((long (__stdcall *)(void *, uint32_t, uint32_t))st[8])(g_sc[slot].sc, 0, 0);
    }
}
#else
void d3d12_cleanup_sc(void) {}
bool d3d12_dxgi_enum_monitor(int idx, struct gs_monitor_info *info) { (void)idx; (void)info; return false; }
void *d3d12_dxgi_dup_create(int m, uint32_t *ow, uint32_t *oh) { (void)m; (void)ow; (void)oh; return NULL; }
void d3d12_dxgi_dup_destroy(void *p) { (void)p; }
bool d3d12_dxgi_dup_acquire(void *p, uint8_t *dst, uint32_t w, uint32_t h, uint32_t ls) { (void)p; (void)dst; (void)w; (void)h; (void)ls; return false; }
bool d3d12_dxgi_read_shared(uint32_t h, bool nt, uint8_t **ob, uint32_t *ow, uint32_t *oh, uint32_t *ols) { (void)h; (void)nt; (void)ob; (void)ow; (void)oh; (void)ols; return false; }
void d3d12_present_to_window(void *wp, uint32_t wi, uint8_t *buf, uint32_t w, uint32_t h) { (void)wp; (void)wi; (void)buf; (void)w; (void)h; }
#endif