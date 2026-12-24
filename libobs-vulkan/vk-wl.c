#define _GNU_SOURCE
#include "vk-internal.h"
#if defined(__linux__) || defined(__FreeBSD__) || defined(__OpenBSD__) || defined(__NetBSD__) || defined(__DragonFly__)
#include <unistd.h>
#include <fcntl.h>
#include <sys/mman.h>
#include <wayland-client.h>
#include <obs-nix-platform.h>

static struct wl_shm *g_shm = NULL;
static struct wl_compositor *g_comp = NULL;
static struct wl_subcompositor *g_subcomp = NULL;
static struct { struct wl_surface *parent, *child; struct wl_subsurface *sub; } g_slots[8];

static void reg_global(void *data, struct wl_registry *reg, uint32_t id, const char *iface, uint32_t ver)
{
        UNUSED_PARAMETER(data); UNUSED_PARAMETER(ver);
        if (strcmp(iface, "wl_shm") == 0) g_shm = wl_registry_bind(reg, id, &wl_shm_interface, 1);
        else if (strcmp(iface, "wl_compositor") == 0) g_comp = wl_registry_bind(reg, id, &wl_compositor_interface, 4);
        else if (strcmp(iface, "wl_subcompositor") == 0) g_subcomp = wl_registry_bind(reg, id, &wl_subcompositor_interface, 1);
}
static void reg_remove(void *data, struct wl_registry *reg, uint32_t id) { UNUSED_PARAMETER(data); UNUSED_PARAMETER(reg); UNUSED_PARAMETER(id); }
static const struct wl_registry_listener reg_listener = {reg_global, reg_remove};
static void buf_release(void *data, struct wl_buffer *wbuf) { UNUSED_PARAMETER(data); wl_buffer_destroy(wbuf); }
static const struct wl_buffer_listener buf_listener = {buf_release};

void vk_destroy_wayland_surface(void *surf_ptr)
{
        if (!surf_ptr) return;
        for (int i = 0; i < 8; i++) {
                if (g_slots[i].parent == (struct wl_surface *)surf_ptr) {
                        if (g_slots[i].sub) wl_subsurface_destroy(g_slots[i].sub);
                        if (g_slots[i].child) wl_surface_destroy(g_slots[i].child);
                        g_slots[i].parent = NULL; g_slots[i].child = NULL; g_slots[i].sub = NULL;
                }
        }
}
bool vk_present_wayland(void *surf_ptr, uint8_t *buf, uint32_t w, uint32_t h)
{
        if (obs_get_nix_platform() != OBS_NIX_PLATFORM_WAYLAND || !surf_ptr || !buf || w == 0 || h == 0) return false;
        struct wl_display *dpy = (struct wl_display *)obs_get_nix_platform_display();
        struct wl_surface *parent = (struct wl_surface *)surf_ptr;
        if (!dpy || !parent) return false;
        if (!g_shm || !g_comp || !g_subcomp) {
                struct wl_registry *reg = wl_display_get_registry(dpy);
                wl_registry_add_listener(reg, &reg_listener, NULL);
                wl_display_roundtrip(dpy);
                wl_registry_destroy(reg);
        }
        if (!g_shm || !g_comp || !g_subcomp) return false;
        int slot = -1;
        for (int i = 0; i < 8; i++) if (g_slots[i].parent == parent) { slot = i; break; }
        if (slot < 0) {
                for (int i = 0; i < 8; i++) if (!g_slots[i].parent) { slot = i; break; }
                if (slot < 0) { slot = 0; wl_subsurface_destroy(g_slots[0].sub); wl_surface_destroy(g_slots[0].child); }
                g_slots[slot].parent = parent;
                g_slots[slot].child = wl_compositor_create_surface(g_comp);
                g_slots[slot].sub = wl_subcompositor_get_subsurface(g_subcomp, g_slots[slot].child, parent);
                wl_subsurface_set_desync(g_slots[slot].sub);
                wl_subsurface_set_position(g_slots[slot].sub, 0, 0);
                wl_surface_commit(parent);
        }
        struct wl_surface *child = g_slots[slot].child;
        size_t sz = (size_t)w * (size_t)h * 4;
        int fd = memfd_create("encodetron-vk-wl", MFD_CLOEXEC);
        if (fd < 0) return false;
        if (ftruncate(fd, (off_t)sz) < 0) { close(fd); return false; }
        void *mp = mmap(NULL, sz, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
        if (mp == MAP_FAILED) { close(fd); return false; }
        memcpy(mp, buf, sz);
        munmap(mp, sz);
        struct wl_shm_pool *pool = wl_shm_create_pool(g_shm, fd, (int32_t)sz);
        struct wl_buffer *wbuf = wl_shm_pool_create_buffer(pool, 0, (int32_t)w, (int32_t)h, (int32_t)(w * 4), WL_SHM_FORMAT_XRGB8888);
        wl_shm_pool_destroy(pool);
        close(fd);
        wl_buffer_add_listener(wbuf, &buf_listener, NULL);
        wl_surface_attach(child, wbuf, 0, 0);
        wl_surface_damage(child, 0, 0, (int32_t)w, (int32_t)h);
        wl_surface_commit(child);
        wl_display_flush(dpy);
        return true;
}
#else
void vk_destroy_wayland_surface(void *surf_ptr) { UNUSED_PARAMETER(surf_ptr); }
bool vk_present_wayland(void *surf_ptr, uint8_t *buf, uint32_t w, uint32_t h) { UNUSED_PARAMETER(surf_ptr); UNUSED_PARAMETER(buf); UNUSED_PARAMETER(w); UNUSED_PARAMETER(h); return false; }
#endif
