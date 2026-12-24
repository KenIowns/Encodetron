#include "d3d12-internal.h"

struct gs_texture { gs_device_t *device; enum gs_texture_type type; enum gs_color_format format; uint32_t width, height, depth, levels, linesize; uint8_t *host_buf; size_t size; bool is_rt; };
struct gs_vertex_buffer { gs_device_t *device; struct gs_vb_data *data; size_t num; };
struct gs_index_buffer { gs_device_t *device; enum gs_index_type type; void *indices; size_t num; };
struct gs_sampler_state { gs_device_t *device; struct gs_sampler_info info; };
struct gs_shader_param { gs_device_t *device; char *name; enum gs_shader_param_type type; int texture_id; void *cur_val, *def_val; size_t cur_size, def_size; };
struct gs_shader { gs_device_t *device; enum gs_shader_type type; DARRAY(struct gs_shader_param *) params; gs_sparam_t *viewproj, *world; int next_tex; void *bytecode; size_t bytecode_sz; };
struct gs_zstencil_buffer { gs_device_t *device; uint32_t width, height; enum gs_zstencil_format format; };
struct gs_stage_surface { gs_device_t *device; uint32_t width, height, linesize; enum gs_color_format format; uint8_t *host_buf; size_t size; };
struct gs_swap_chain { gs_device_t *device; struct gs_init_data info; uint8_t *fb_buf; size_t fb_size; };
struct gs_device { void *d3d12_dev, *d3d12_queue; gs_texture_t *cur_rt, *cur_textures[GS_MAX_TEXTURES]; gs_zstencil_t *cur_zs; gs_swapchain_t *cur_swap; gs_vertbuffer_t *cur_vb; gs_indexbuffer_t *cur_ib; gs_shader_t *cur_vs, *cur_ps; struct gs_rect viewport; struct matrix4 proj, view, world; struct vec4 clear_color; uint32_t width, height; };

static char d12_gpu_name[256] = "Direct3D 12";
static inline uint32_t d12_bpp(enum gs_color_format f) { return f == GS_RGBA16F ? 8 : (f == GS_R16 || f == GS_RG16 || f == GS_R8G8 ? 2 : (f == GS_R8 || f == GS_A8 ? 1 : 4)); }

EXPORT const char *device_get_name(void) { return "Direct3D 12"; }
EXPORT int device_get_type(void) { return 5; }
EXPORT bool device_enum_adapters(bool (*cb)(void *, const char *, uint32_t), void *p) { return cb ? cb(p, d12_gpu_name, 0) : false; }
EXPORT const char *device_preprocessor_name(void) { return "_D3D12"; }
EXPORT int device_create(gs_device_t **p_dev, uint32_t adapter)
{
        UNUSED_PARAMETER(adapter); void *dev = NULL, *q = NULL;
        if (!d3d12_init_runtime(&dev, &q, d12_gpu_name, sizeof(d12_gpu_name))) return GS_ERROR_NOT_SUPPORTED;
        gs_device_t *d = bzalloc(sizeof(gs_device_t)); d->d3d12_dev = dev; d->d3d12_queue = q;
        matrix4_identity(&d->proj); matrix4_identity(&d->view); matrix4_identity(&d->world);
        blog(LOG_INFO, "[Direct3D 12] Initialized %s", d12_gpu_name); *p_dev = d; return GS_SUCCESS;
}
EXPORT void device_destroy(gs_device_t *d) { if (d) { d3d12_shutdown_runtime(); bfree(d); } }
EXPORT void device_enter_context(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_leave_context(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void *device_get_device_obj(gs_device_t *d) { return d ? d->d3d12_dev : NULL; }
EXPORT gs_swapchain_t *device_swapchain_create(gs_device_t *d, const struct gs_init_data *data)
{
        gs_swapchain_t *sc = bzalloc(sizeof(gs_swapchain_t)); sc->device = d;
        if (data) { sc->info = *data; sc->fb_size = (size_t)data->cx * (size_t)data->cy * 4; if (sc->fb_size) sc->fb_buf = bzalloc(sc->fb_size); if (d) { d->width = data->cx; d->height = data->cy; } }
        return sc;
}
EXPORT void gs_swapchain_destroy(gs_swapchain_t *sc) { if (sc) bfree(sc->fb_buf); bfree(sc); }
EXPORT gs_texture_t *device_texture_create(gs_device_t *d, uint32_t w, uint32_t h, enum gs_color_format fmt, uint32_t lv, const uint8_t **data, uint32_t fl)
{
        gs_texture_t *t = bzalloc(sizeof(gs_texture_t)); t->device = d; t->type = GS_TEXTURE_2D; t->format = fmt; t->width = w; t->height = h; t->depth = 1; t->levels = lv ? lv : 1; t->is_rt = (fl & GS_RENDER_TARGET) != 0; t->linesize = w * d12_bpp(fmt); t->size = (size_t)t->linesize * (size_t)h;
        if (t->size > 0) { t->host_buf = bzalloc(t->size); if (data && *data) memcpy(t->host_buf, *data, t->size); }
        return t;
}
EXPORT void gs_texture_destroy(gs_texture_t *t) { if (t) bfree(t->host_buf); bfree(t); }
EXPORT uint32_t gs_texture_get_width(const gs_texture_t *t) { return t ? t->width : 0; }
EXPORT uint32_t gs_texture_get_height(const gs_texture_t *t) { return t ? t->height : 0; }
EXPORT enum gs_color_format gs_texture_get_color_format(const gs_texture_t *t) { return t ? t->format : GS_UNKNOWN; }
EXPORT bool gs_texture_map(gs_texture_t *t, uint8_t **p, uint32_t *ls) { if (!t || !p || !ls || !t->host_buf) return false; *p = t->host_buf; *ls = t->linesize; return true; }
EXPORT void gs_texture_unmap(gs_texture_t *t) { UNUSED_PARAMETER(t); }
EXPORT void *gs_texture_get_obj(gs_texture_t *t) { return t ? t->host_buf : NULL; }
EXPORT void gs_texture_set_image(gs_texture_t *t, const uint8_t *data, uint32_t ls, bool inv) { UNUSED_PARAMETER(inv); if (!t || !data || !t->host_buf) return; uint32_t r = ls < t->linesize ? ls : t->linesize; for (uint32_t y = 0; y < t->height; y++) memcpy(t->host_buf + (size_t)y * t->linesize, data + (size_t)y * ls, r); }
EXPORT gs_texture_t *device_voltexture_create(gs_device_t *d, uint32_t w, uint32_t h, uint32_t dp, enum gs_color_format f, uint32_t lv, const uint8_t *const *data, uint32_t fl) { UNUSED_PARAMETER(dp); return device_texture_create(d, w, h, f, lv, (const uint8_t **)data, fl); }
EXPORT gs_texture_t *device_cubetexture_create(gs_device_t *d, uint32_t sz, enum gs_color_format f, uint32_t lv, const uint8_t **data, uint32_t fl) { return device_texture_create(d, sz, sz, f, lv, data, fl); }
EXPORT uint32_t gs_voltexture_get_width(const gs_texture_t *t) { return t ? t->width : 0; }
EXPORT uint32_t gs_voltexture_get_height(const gs_texture_t *t) { return t ? t->height : 0; }
EXPORT uint32_t gs_voltexture_get_depth(const gs_texture_t *t) { return t ? t->depth : 1; }
EXPORT enum gs_color_format gs_voltexture_get_color_format(const gs_texture_t *t) { return t ? t->format : GS_UNKNOWN; }
EXPORT uint32_t gs_cubetexture_get_size(const gs_texture_t *t) { return t ? t->width : 0; }
EXPORT enum gs_color_format gs_cubetexture_get_color_format(const gs_texture_t *t) { return t ? t->format : GS_UNKNOWN; }
EXPORT gs_vertbuffer_t *device_vertexbuffer_create(gs_device_t *d, struct gs_vb_data *data, uint32_t fl) { UNUSED_PARAMETER(fl); gs_vertbuffer_t *vb = bzalloc(sizeof(gs_vertbuffer_t)); vb->device = d; vb->data = data; vb->num = data ? data->num : 0; return vb; }
EXPORT void gs_vertexbuffer_destroy(gs_vertbuffer_t *vb) { if (vb && vb->data) gs_vbdata_destroy(vb->data); bfree(vb); }
EXPORT void gs_vertexbuffer_flush(gs_vertbuffer_t *vb) { UNUSED_PARAMETER(vb); }
EXPORT void gs_vertexbuffer_flush_direct(gs_vertbuffer_t *vb, const struct gs_vb_data *data) { UNUSED_PARAMETER(vb); UNUSED_PARAMETER(data); }
EXPORT struct gs_vb_data *gs_vertexbuffer_get_data(const gs_vertbuffer_t *vb) { return vb ? vb->data : NULL; }
EXPORT gs_indexbuffer_t *device_indexbuffer_create(gs_device_t *d, enum gs_index_type t, void *ind, size_t num, uint32_t fl) { UNUSED_PARAMETER(fl); gs_indexbuffer_t *ib = bzalloc(sizeof(gs_indexbuffer_t)); ib->device = d; ib->type = t; ib->indices = ind; ib->num = num; return ib; }
EXPORT void gs_indexbuffer_destroy(gs_indexbuffer_t *ib) { if (ib) bfree(ib->indices); bfree(ib); }
EXPORT void gs_indexbuffer_flush(gs_indexbuffer_t *ib) { UNUSED_PARAMETER(ib); }
EXPORT void gs_indexbuffer_flush_direct(gs_indexbuffer_t *ib, const void *data) { UNUSED_PARAMETER(ib); UNUSED_PARAMETER(data); }
EXPORT size_t gs_indexbuffer_get_num_indices(const gs_indexbuffer_t *ib) { return ib ? ib->num : 0; }
EXPORT enum gs_index_type gs_indexbuffer_get_type(const gs_indexbuffer_t *ib) { return ib ? ib->type : GS_UNSIGNED_SHORT; }
EXPORT void device_load_texture(gs_device_t *d, gs_texture_t *t, int u) { if (d && u >= 0 && u < GS_MAX_TEXTURES) d->cur_textures[u] = t; }
static gs_shader_t *d12_create_shader(gs_device_t *d, enum gs_shader_type type, const char *src, const char *file)
{
        struct shader_parser p; shader_parser_init(&p); shader_parse(&p, src, file);
        gs_shader_t *sh = bzalloc(sizeof(gs_shader_t)); sh->device = d; sh->type = type;
        sh->bytecode = d3d12_compile_hlsl(src, "main", type == GS_SHADER_VERTEX ? "vs_5_0" : "ps_5_0", &sh->bytecode_sz);
        for (size_t i = 0; i < p.params.num; i++) {
                struct shader_var *v = p.params.array + i; struct gs_shader_param *sp = bzalloc(sizeof(struct gs_shader_param));
                sp->device = d; sp->name = bstrdup(v->name); sp->type = get_shader_param_type(v->type);
                if (strncmp(v->type, "texture", 7) == 0 || strcmp(v->name, "image") == 0) sp->type = GS_SHADER_PARAM_TEXTURE;
                if (sp->type == GS_SHADER_PARAM_TEXTURE) sp->texture_id = sh->next_tex++;
                if (v->default_val.num) { sp->def_size = v->default_val.num; sp->def_val = bmemdup(v->default_val.array, sp->def_size); sp->cur_size = sp->def_size; sp->cur_val = bmemdup(sp->def_val, sp->cur_size); }
                da_push_back(sh->params, &sp);
                if (strcmp(sp->name, "ViewProj") == 0) sh->viewproj = sp; else if (strcmp(sp->name, "World") == 0) sh->world = sp;
        }
        shader_parser_free(&p); return sh;
}
EXPORT gs_shader_t *device_vertexshader_create(gs_device_t *d, const char *s, const char *f, char **e) { UNUSED_PARAMETER(e); return d12_create_shader(d, GS_SHADER_VERTEX, s, f); }
EXPORT gs_shader_t *device_pixelshader_create(gs_device_t *d, const char *s, const char *f, char **e) { UNUSED_PARAMETER(e); return d12_create_shader(d, GS_SHADER_PIXEL, s, f); }
EXPORT void gs_shader_destroy(gs_shader_t *sh) { if (!sh) return; for (size_t i = 0; i < sh->params.num; i++) { struct gs_shader_param *sp = sh->params.array[i]; bfree(sp->name); bfree(sp->cur_val); bfree(sp->def_val); bfree(sp); } da_free(sh->params); bfree(sh->bytecode); bfree(sh); }
EXPORT int gs_shader_get_num_params(const gs_shader_t *sh) { return sh ? (int)sh->params.num : 0; }
EXPORT gs_sparam_t *gs_shader_get_param_by_idx(gs_shader_t *sh, uint32_t i) { return (sh && i < sh->params.num) ? sh->params.array[i] : NULL; }
EXPORT gs_sparam_t *gs_shader_get_param_by_name(gs_shader_t *sh, const char *n)
{
        if (!sh || !n) return NULL;
        for (size_t i = 0; i < sh->params.num; i++) if (strcmp(sh->params.array[i]->name, n) == 0) return sh->params.array[i];
        struct gs_shader_param *p = bzalloc(sizeof(struct gs_shader_param)); p->device = sh->device; p->name = bstrdup(n);
        if (strcmp(n, "image") == 0 || strstr(n, "tex") || strstr(n, "lut") || strstr(n, "mask")) { p->type = GS_SHADER_PARAM_TEXTURE; p->texture_id = sh->next_tex++; }
        da_push_back(sh->params, &p); return p;
}
EXPORT gs_sparam_t *gs_shader_get_viewproj_matrix(const gs_shader_t *sh) { return sh ? sh->viewproj : NULL; }
EXPORT gs_sparam_t *gs_shader_get_world_matrix(const gs_shader_t *sh) { return sh ? sh->world : NULL; }
EXPORT void gs_shader_get_param_info(const gs_sparam_t *p, struct gs_shader_param_info *info) { if (p && info) { info->name = p->name; info->type = p->type; } }
EXPORT void gs_shader_set_val(gs_sparam_t *p, const void *v, size_t sz) { if (!p || !v || !sz) return; if (p->cur_size != sz) { bfree(p->cur_val); p->cur_val = bmalloc(sz); p->cur_size = sz; } memcpy(p->cur_val, v, sz); if (p->type == GS_SHADER_PARAM_TEXTURE && sz >= sizeof(gs_texture_t *) && p->device) device_load_texture(p->device, *(gs_texture_t *const *)v, p->texture_id); }
EXPORT void gs_shader_set_bool(gs_sparam_t *p, bool v) { int i = v ? 1 : 0; gs_shader_set_val(p, &i, sizeof(i)); }
EXPORT void gs_shader_set_float(gs_sparam_t *p, float v) { gs_shader_set_val(p, &v, sizeof(v)); }
EXPORT void gs_shader_set_int(gs_sparam_t *p, int v) { gs_shader_set_val(p, &v, sizeof(v)); }
EXPORT void gs_shader_set_matrix3(gs_sparam_t *p, const struct matrix3 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_matrix4(gs_sparam_t *p, const struct matrix4 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_vec2(gs_sparam_t *p, const struct vec2 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_vec3(gs_sparam_t *p, const struct vec3 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_vec4(gs_sparam_t *p, const struct vec4 *v) { gs_shader_set_val(p, v, sizeof(*v)); }
EXPORT void gs_shader_set_texture(gs_sparam_t *p, gs_texture_t *v) { gs_shader_set_val(p, &v, sizeof(v)); if (p && p->device) device_load_texture(p->device, v, p->texture_id); }
EXPORT void gs_shader_set_default(gs_sparam_t *p) { if (p && p->def_val && p->def_size) gs_shader_set_val(p, p->def_val, p->def_size); }
EXPORT void gs_shader_set_next_sampler(gs_sparam_t *p, gs_samplerstate_t *s) { UNUSED_PARAMETER(p); UNUSED_PARAMETER(s); }
EXPORT gs_samplerstate_t *device_samplerstate_create(gs_device_t *d, const struct gs_sampler_info *i) { gs_samplerstate_t *s = bzalloc(sizeof(gs_samplerstate_t)); s->device = d; if (i) s->info = *i; return s; }
EXPORT void gs_samplerstate_destroy(gs_samplerstate_t *s) { bfree(s); }
EXPORT void device_load_samplerstate(gs_device_t *d, gs_samplerstate_t *s, int u) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(u); }
EXPORT gs_zstencil_t *device_zstencil_create(gs_device_t *d, uint32_t w, uint32_t h, enum gs_zstencil_format f) { gs_zstencil_t *z = bzalloc(sizeof(gs_zstencil_t)); z->device = d; z->width = w; z->height = h; z->format = f; return z; }
EXPORT void gs_zstencil_destroy(gs_zstencil_t *z) { bfree(z); }
EXPORT gs_stagesurf_t *device_stagesurface_create(gs_device_t *d, uint32_t w, uint32_t h, enum gs_color_format f) { gs_stagesurf_t *s = bzalloc(sizeof(gs_stagesurf_t)); s->device = d; s->width = w; s->height = h; s->format = f; s->linesize = w * d12_bpp(f); s->size = (size_t)s->linesize * (size_t)h; if (s->size) s->host_buf = bzalloc(s->size); return s; }
EXPORT void gs_stagesurface_destroy(gs_stagesurf_t *s) { if (s) bfree(s->host_buf); bfree(s); }
EXPORT uint32_t gs_stagesurface_get_width(const gs_stagesurf_t *s) { return s ? s->width : 0; }
EXPORT uint32_t gs_stagesurface_get_height(const gs_stagesurf_t *s) { return s ? s->height : 0; }
EXPORT enum gs_color_format gs_stagesurface_get_color_format(const gs_stagesurf_t *s) { return s ? s->format : GS_UNKNOWN; }
EXPORT bool gs_stagesurface_map(gs_stagesurf_t *s, uint8_t **p, uint32_t *ls) { if (!s || !p || !ls || !s->host_buf) return false; *p = s->host_buf; *ls = s->linesize; return true; }
EXPORT void gs_stagesurface_unmap(gs_stagesurf_t *s) { UNUSED_PARAMETER(s); }
EXPORT void device_stage_texture(gs_device_t *d, gs_stagesurf_t *dst, gs_texture_t *src) { UNUSED_PARAMETER(d); if (dst && src && dst->host_buf && src->host_buf) memcpy(dst->host_buf, src->host_buf, dst->size < src->size ? dst->size : src->size); }
EXPORT void device_copy_texture_region(gs_device_t *d, gs_texture_t *dst, uint32_t dx, uint32_t dy, gs_texture_t *src, uint32_t sx, uint32_t sy, uint32_t sw, uint32_t sh) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(dx); UNUSED_PARAMETER(dy); UNUSED_PARAMETER(sx); UNUSED_PARAMETER(sy); UNUSED_PARAMETER(sw); UNUSED_PARAMETER(sh); if (dst && src && dst->host_buf && src->host_buf) d3d12_gpu_blit_convert(dst->host_buf, dst->width, dst->height, dst->linesize, dst->format, src->host_buf, src->width, src->height, src->linesize, src->format); }
EXPORT void device_copy_texture(gs_device_t *d, gs_texture_t *dst, gs_texture_t *src) { device_copy_texture_region(d, dst, 0, 0, src, 0, 0, 0, 0); }
EXPORT void device_load_vertexbuffer(gs_device_t *d, gs_vertbuffer_t *vb) { if (d) d->cur_vb = vb; }
EXPORT void device_load_indexbuffer(gs_device_t *d, gs_indexbuffer_t *ib) { if (d) d->cur_ib = ib; }
EXPORT void device_load_vertexshader(gs_device_t *d, gs_shader_t *vs) { if (d) d->cur_vs = vs; }
EXPORT void device_load_pixelshader(gs_device_t *d, gs_shader_t *ps) { if (d) d->cur_ps = ps; }
EXPORT gs_shader_t *device_get_vertex_shader(const gs_device_t *d) { return d ? d->cur_vs : NULL; }
EXPORT gs_shader_t *device_get_pixel_shader(const gs_device_t *d) { return d ? d->cur_ps : NULL; }
EXPORT gs_texture_t *device_get_render_target(const gs_device_t *d) { return d ? d->cur_rt : NULL; }
EXPORT gs_zstencil_t *device_get_zstencil_target(const gs_device_t *d) { return d ? d->cur_zs : NULL; }
EXPORT void device_set_render_target(gs_device_t *d, gs_texture_t *t, gs_zstencil_t *z) { if (d) { d->cur_rt = t; d->cur_zs = z; } }
EXPORT void device_set_render_target_with_color_space(gs_device_t *d, gs_texture_t *t, gs_zstencil_t *z, enum gs_color_space cs) { UNUSED_PARAMETER(cs); device_set_render_target(d, t, z); }
EXPORT void device_set_cube_render_target(gs_device_t *d, gs_texture_t *t, int side, gs_zstencil_t *z) { UNUSED_PARAMETER(side); device_set_render_target(d, t, z); }
EXPORT void device_enable_color(gs_device_t *d, bool r, bool g, bool b, bool a) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(r); UNUSED_PARAMETER(g); UNUSED_PARAMETER(b); UNUSED_PARAMETER(a); }
EXPORT void device_load_swapchain(gs_device_t *d, gs_swapchain_t *sc) { if (d) d->cur_swap = sc; }
EXPORT void device_resize(gs_device_t *d, uint32_t x, uint32_t y) { if (d) { d->width = x; d->height = y; if (d->cur_swap && (d->cur_swap->info.cx != x || d->cur_swap->info.cy != y)) { d->cur_swap->info.cx = x; d->cur_swap->info.cy = y; bfree(d->cur_swap->fb_buf); d->cur_swap->fb_size = (size_t)x * (size_t)y * 4; d->cur_swap->fb_buf = d->cur_swap->fb_size ? bzalloc(d->cur_swap->fb_size) : NULL; } } }
EXPORT void device_update_rendertarget(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_get_size(const gs_device_t *d, uint32_t *x, uint32_t *y) { if (x) *x = d ? d->width : 0; if (y) *y = d ? d->height : 0; }
EXPORT uint32_t device_get_width(const gs_device_t *d) { return d ? d->width : 0; }
EXPORT uint32_t device_get_height(const gs_device_t *d) { return d ? d->height : 0; }
EXPORT void device_set_viewport(gs_device_t *d, int x, int y, int cx, int cy) { if (d) { d->viewport.x = x; d->viewport.y = y; d->viewport.cx = cx; d->viewport.cy = cy; } }
EXPORT void device_get_viewport(const gs_device_t *d, struct gs_rect *r) { if (d && r) *r = d->viewport; }
EXPORT void device_set_scissor_rect(gs_device_t *d, const struct gs_rect *r) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(r); }
EXPORT void device_ortho(gs_device_t *d, float l, float r, float b, float t, float zn, float zf) { if (d) UNUSED_PARAMETER(d); UNUSED_PARAMETER(l); UNUSED_PARAMETER(r); UNUSED_PARAMETER(b); UNUSED_PARAMETER(t); UNUSED_PARAMETER(zn); UNUSED_PARAMETER(zf); }
EXPORT void device_frustum(gs_device_t *d, float l, float r, float b, float t, float zn, float zf) { if (d) UNUSED_PARAMETER(d); UNUSED_PARAMETER(l); UNUSED_PARAMETER(r); UNUSED_PARAMETER(b); UNUSED_PARAMETER(t); UNUSED_PARAMETER(zn); UNUSED_PARAMETER(zf); }
EXPORT void device_projection_push(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_projection_pop(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_draw(gs_device_t *d, enum gs_draw_mode m, uint32_t sv, uint32_t nv)
{
        UNUSED_PARAMETER(m); UNUSED_PARAMETER(sv); UNUSED_PARAMETER(nv);
        if (!d) return;
        gs_texture_t *tx = NULL;
        for (int u = 0; u < GS_MAX_TEXTURES; u++) if (d->cur_textures[u] && d->cur_textures[u]->host_buf) { tx = d->cur_textures[u]; break; }
        if (tx) {
                if (d->cur_rt && d->cur_rt->host_buf) d3d12_gpu_blit_convert(d->cur_rt->host_buf, d->cur_rt->width, d->cur_rt->height, d->cur_rt->linesize, d->cur_rt->format, tx->host_buf, tx->width, tx->height, tx->linesize, tx->format);
                else if (d->cur_swap && d->cur_swap->fb_buf && tx->width >= 32 && tx->height >= 32) d3d12_gpu_blit_convert(d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy, d->cur_swap->info.cx * 4, GS_BGRA, tx->host_buf, tx->width, tx->height, tx->linesize, tx->format);
        }
}
EXPORT void device_clear(gs_device_t *d, uint32_t cf, const struct vec4 *c, float dp, uint8_t st) { UNUSED_PARAMETER(cf); UNUSED_PARAMETER(dp); UNUSED_PARAMETER(st); if (d && c) d->clear_color = *c; if (d && d->cur_rt && d->cur_rt->host_buf) memset(d->cur_rt->host_buf, 0, d->cur_rt->size); }
EXPORT void device_flush(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT void device_present(gs_device_t *d)
{
        if (!d || !d->cur_swap || !d->cur_swap->fb_buf) return;
#if defined(_WIN32)
        d3d12_present_to_window(d->cur_swap->info.window.hwnd, 0, d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy);
#elif defined(__APPLE__)
        d3d12_present_to_window((__bridge void *)d->cur_swap->info.window.view, 0, d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy);
#else
        d3d12_present_to_window(d->cur_swap->info.window.display, d->cur_swap->info.window.id, d->cur_swap->fb_buf, d->cur_swap->info.cx, d->cur_swap->info.cy);
#endif
}
EXPORT void device_set_cull_mode(gs_device_t *d, enum gs_cull_mode m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(m); }
EXPORT enum gs_cull_mode device_get_cull_mode(const gs_device_t *d) { UNUSED_PARAMETER(d); return GS_BACK; }
EXPORT void device_enable_blending(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_enable_depth_test(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_enable_stencil_test(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_enable_stencil_write(gs_device_t *d, bool e) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(e); }
EXPORT void device_blend_function(gs_device_t *d, enum gs_blend_type s, enum gs_blend_type dst) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(dst); }
EXPORT void device_blend_function_separate(gs_device_t *d, enum gs_blend_type sr, enum gs_blend_type dr, enum gs_blend_type sa, enum gs_blend_type da) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(sr); UNUSED_PARAMETER(dr); UNUSED_PARAMETER(sa); UNUSED_PARAMETER(da); }
EXPORT void device_blend_op(gs_device_t *d, enum gs_blend_op_type op) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(op); }
EXPORT void device_depth_function(gs_device_t *d, enum gs_depth_test t) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(t); }
EXPORT void device_stencil_function(gs_device_t *d, enum gs_stencil_side s, enum gs_depth_test t) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(t); }
EXPORT void device_stencil_op(gs_device_t *d, enum gs_stencil_side s, enum gs_stencil_op_type f, enum gs_stencil_op_type zf, enum gs_stencil_op_type zp) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(s); UNUSED_PARAMETER(f); UNUSED_PARAMETER(zf); UNUSED_PARAMETER(zp); }
EXPORT void device_debug_marker_begin(gs_device_t *d, const char *n, const float c[4]) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(n); UNUSED_PARAMETER(c); }
EXPORT void device_debug_marker_end(gs_device_t *d) { UNUSED_PARAMETER(d); }
EXPORT bool device_nv12_available(gs_device_t *d) { UNUSED_PARAMETER(d); return true; }
EXPORT bool device_p010_available(gs_device_t *d) { UNUSED_PARAMETER(d); return true; }
EXPORT bool device_texture_create_nv12(gs_device_t *d, gs_texture_t **y, gs_texture_t **uv, uint32_t w, uint32_t h, uint32_t fl) { if (!y || !uv) return false; *y = device_texture_create(d, w, h, GS_R8, 1, NULL, fl); *uv = device_texture_create(d, w / 2, h / 2, GS_R8G8, 1, NULL, fl); return *y && *uv; }
EXPORT bool device_texture_create_p010(gs_device_t *d, gs_texture_t **y, gs_texture_t **uv, uint32_t w, uint32_t h, uint32_t fl) { if (!y || !uv) return false; *y = device_texture_create(d, w, h, GS_R16, 1, NULL, fl); *uv = device_texture_create(d, w / 2, h / 2, GS_RG16, 1, NULL, fl); return *y && *uv; }
EXPORT bool device_is_monitor_hdr(gs_device_t *d, void *m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(m); return false; }
EXPORT bool gs_texture_is_rect(const gs_texture_t *t) { UNUSED_PARAMETER(t); return false; }
EXPORT void gs_texture_flush_views(const gs_texture_t *t) { UNUSED_PARAMETER(t); }
#ifdef __APPLE__
EXPORT gs_texture_t *device_texture_create_from_iosurface(gs_device_t *d, void *io) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(io); return NULL; }
EXPORT gs_texture_t *device_texture_open_shared(gs_device_t *d, uint32_t h) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(h); return NULL; }
EXPORT bool gs_texture_rebind_iosurface(gs_texture_t *t, void *io) { UNUSED_PARAMETER(t); UNUSED_PARAMETER(io); return false; }
EXPORT bool device_shared_texture_available(void) { return false; }
#elif defined(_WIN32)
EXPORT bool device_gdi_texture_available(void) { return true; }
EXPORT bool device_shared_texture_available(void) { return false; }
EXPORT bool device_get_duplicator_monitor_info(gs_device_t *d, int m, struct gs_monitor_info *i) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(m); UNUSED_PARAMETER(i); return false; }
EXPORT int device_duplicator_get_monitor_index(gs_device_t *d, void *m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(m); return -1; }
EXPORT gs_duplicator_t *device_duplicator_create(gs_device_t *d, int m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(m); return NULL; }
EXPORT void gs_duplicator_destroy(gs_duplicator_t *dup) { UNUSED_PARAMETER(dup); }
EXPORT bool gs_duplicator_update_frame(gs_duplicator_t *dup) { UNUSED_PARAMETER(dup); return false; }
EXPORT gs_texture_t *device_texture_create_gdi(gs_device_t *d, uint32_t w, uint32_t h) { return device_texture_create(d, w, h, GS_BGRA, 1, NULL, GS_DYNAMIC); }
EXPORT void *gs_texture_get_dc(gs_texture_t *t) { UNUSED_PARAMETER(t); return NULL; }
EXPORT void gs_texture_release_dc(gs_texture_t *t) { UNUSED_PARAMETER(t); }
EXPORT gs_texture_t *device_texture_open_shared(gs_device_t *d, uint32_t h) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(h); return NULL; }
EXPORT gs_texture_t *device_texture_open_nt_shared(gs_device_t *d, uint32_t h) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(h); return NULL; }
EXPORT uint32_t device_texture_get_shared_handle(gs_texture_t *t) { UNUSED_PARAMETER(t); return 0; }
EXPORT gs_texture_t *device_texture_wrap_nt_shared(gs_device_t *d, uint32_t h) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(h); return NULL; }
EXPORT int device_texture_acquire_sync(gs_texture_t *t, uint64_t k, uint32_t ms) { UNUSED_PARAMETER(t); UNUSED_PARAMETER(k); UNUSED_PARAMETER(ms); return -1; }
EXPORT int device_texture_release_sync(gs_texture_t *t, uint64_t k) { UNUSED_PARAMETER(t); UNUSED_PARAMETER(k); return -1; }
EXPORT gs_stagesurf_t *device_stagesurface_create_nv12(gs_device_t *d, uint32_t w, uint32_t h) { return device_stagesurface_create(d, w, h + h / 2, GS_R8); }
EXPORT gs_stagesurf_t *device_stagesurface_create_p010(gs_device_t *d, uint32_t w, uint32_t h) { return device_stagesurface_create(d, w, h + h / 2, GS_R16); }
EXPORT void device_register_loss_callbacks(gs_device_t *d, const struct gs_device_loss *c) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(c); }
EXPORT void device_unregister_loss_callbacks(gs_device_t *d, void *data) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(data); }
#else
EXPORT gs_texture_t *device_texture_create_from_dmabuf(gs_device_t *d, unsigned int w, unsigned int h, uint32_t f, enum gs_color_format cf, uint32_t np, const int *fds, const uint32_t *st, const uint32_t *of, const uint64_t *m) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(w); UNUSED_PARAMETER(h); UNUSED_PARAMETER(f); UNUSED_PARAMETER(cf); UNUSED_PARAMETER(np); UNUSED_PARAMETER(fds); UNUSED_PARAMETER(st); UNUSED_PARAMETER(of); UNUSED_PARAMETER(m); return NULL; }
EXPORT bool device_query_dmabuf_capabilities(gs_device_t *d, enum gs_dmabuf_flags *fl, uint32_t **df, size_t *ndf) { UNUSED_PARAMETER(d); if (fl) *fl = 0; if (df) *df = NULL; if (ndf) *ndf = 0; return false; }
EXPORT bool device_query_dmabuf_modifiers_for_format(gs_device_t *d, uint32_t df, uint64_t **m, size_t *nm) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(df); if (m) *m = NULL; if (nm) *nm = 0; return false; }
EXPORT gs_texture_t *device_texture_create_from_pixmap(gs_device_t *d, uint32_t w, uint32_t h, enum gs_color_format cf, uint32_t tp, void *pix) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(w); UNUSED_PARAMETER(h); UNUSED_PARAMETER(cf); UNUSED_PARAMETER(tp); UNUSED_PARAMETER(pix); return NULL; }
EXPORT bool device_query_sync_capabilities(gs_device_t *d) { UNUSED_PARAMETER(d); return false; }
EXPORT gs_sync_t *device_sync_create(gs_device_t *d) { UNUSED_PARAMETER(d); return NULL; }
EXPORT gs_sync_t *device_sync_create_from_syncobj_timeline_point(gs_device_t *d, int fd, uint64_t pt) { UNUSED_PARAMETER(d); UNUSED_PARAMETER(fd); UNUSED_PARAMETER(pt); return NULL; }
EXPORT void gs_sync_destroy(gs_sync_t *s) { UNUSED_PARAMETER(s); }
EXPORT bool gs_sync_signal_syncobj_timeline_point(int s, uint64_t pt) { UNUSED_PARAMETER(s); UNUSED_PARAMETER(pt); return false; }
EXPORT bool gs_sync_wait(gs_sync_t *s) { UNUSED_PARAMETER(s); return false; }
#endif
