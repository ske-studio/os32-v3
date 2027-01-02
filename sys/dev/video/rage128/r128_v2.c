#include "paging.h"
#include "r128_disp.h"
#include "r128_send.h"
#include "sys/hal/gfx/v2/gfx2_sw.h"
#include "gfx_monitor.h"
#include "sys/hal/gfx/v2/gfx2_v1_display.h"

/* Native backends carry their v1 backend as context. */
static struct gfx2_adapter *adapter_for(void *c)
{
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++) {
        struct gfx2_adapter *a = gfx2_adapter_get(i);
        if (a && a->v1 == c) return a;
    }
    return 0;
}


/* The read-only module table cannot embed the runtime address of the
 * resident backend. Enumeration needs its identity, hooks use the template. */
static int caps(void *ctx, GFX2_Caps *out)
{
    (void)ctx;
    int rc = gfx2_caps_from_v1(adapter_for(r128->backend), out);
    out->fmt_surface = out->fmt_render2d = out->fmt_src_stretch =
        out->fmt_scanout = 1u << GFX2_FMT_INDEX8;
    out->max_pitch = r128->of_width * sizeof(u32);
    r128_mode_caps(out);
    r128_2d_caps(out);
    r128_scale_caps(out);
    r128_3d_caps(out);
    out->gart_bytes = r128_send_kind() == 3 ? (8192 - 17) * 4096 : 0;
    out->flip_vblank = 1;
    out->vblank_irq = r128_irq_active();
    return rc;
}

static int enum_head(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    (void)ctx;
    int rc = gfx2_display_enum_head(r128->backend, head, out);
    const GfxMode *m = r128_mode_scan(r128->backend->selected_mode);
    if (!rc && m && m->format != GFX_FMT_PACKED8) out->mode_id = m->hw_mode;
    return rc;
}

static int enum_conn(void *ctx, u32 conn, GFX2_ConnectorInfo *out)
{
    (void)ctx;
    int rc = gfx2_display_enum_conn(r128->backend, conn, out);
    u8 b[128];
    if (rc || r128_edid_block(0, b)) return rc;
    out->edid_blocks = 1;
    gfx_edid_name(b, out->monitor_name);
    struct gfx_monitor_range r;
    gfx_edid_range(b, &r);
    if (r.h_min_khz) {
        out->range_src = GFX2_RANGE_EDID;
        out->h_min_khz = r.h_min_khz;
        out->h_max_khz = r.h_max_khz;
        out->v_min_hz = r.v_min_hz;
        out->v_max_hz = r.v_max_hz;
        out->pixclk_max_khz = r.pixclk_max_khz;
    }
    return 0;
}

static int edid(void *ctx, u32 conn, u32 block, u8 *out)
{
    (void)ctx;
    (void)conn;
    return r128_edid_block(block, out);
}

static int enum_mode(void *ctx, u32 head, u32 fmt, u32 i, GFX2_ModeInfo *out)
{
    (void)ctx;
    return gfx2_display_enum_mode(r128->backend, head, fmt, i, out);
}

static int validate(u32 head, const struct gfx2_surf *s, const GfxMode *m)
{
    struct gfx2_adapter *a = adapter_for(r128->backend);
    if (!a || a->state != GFX2_AD_OK) return OS32_ERR_STALE;
    if (head || !s || s->adapter != a->index || s->state == GFX2_ST_LOST ||
        s->state == GFX2_ST_FREE ||
        s->w != m->width || s->h != m->height ||
        s->pitch < s->w * pixel_bytes(s->fmt) || s->h > s->bytes / s->pitch) return OS32_ERR_INVAL;
    if (s->pool == GFX2_POOL_SYSMEM)
        return s->fmt == GFX_FMT_PACKED8 && s->kva && (m->format == GFX_FMT_PACKED8 ||
               m == r128_mode_scan(r128->backend->selected_mode)) ? 0 : OS32_ERR_INVAL;
    if (s->pool != GFX2_POOL_VRAM || s->fmt != m->format || (s->gpu_off & 31) ||
        s->pitch % (8 * pixel_bytes(s->fmt))) return OS32_ERR_INVAL;
    return 0;
}

static int flip(void *ctx, u32 head, const struct gfx2_surf *s, u32 flags, u32 dl)
{
    (void)ctx;
    (void)dl;
    if (flags & ~GFX2_FLIP_VBLANK) return OS32_ERR_NOSYS;
    int rc = validate(head, s, r128_mode_now());
    if (rc) return rc;
    if (s->pool == GFX2_POOL_VRAM) r128_front_set(s, !!(flags & GFX2_FLIP_VBLANK));
    else r128_scan(s->kva, s->pitch);
    return 0;
}

static int mode_set(void *ctx, u32 head, u32 cm, const GFX2_ModeInfo *m,
                    const struct gfx2_surf *s)
{
    const GfxMode *next;
    if (!m || cm != 1) return OS32_ERR_NOSYS;
    if (r128_mode_find(m->id, &next) || m->fmt != next->format ||
        m->w != next->width || m->h != next->height) return OS32_ERR_INVAL;
    int rc = validate(head, s, next);
    if (rc) return rc;
    if (r128_mode_switch(next)) return OS32_ERR_INVAL;
    if (next->format == GFX_FMT_PACKED8) {
        r128->backend->selected_mode = next;
        *r128->height = next->height;
    }
    rc = flip(ctx, head, s, 0, 0);
    r128_mode_light();
    return rc;
}

static int check(void *ctx, const struct gfx2_exec *ex)
{
    if (!r128_send_kind()) return OS32_ERR_NOSYS;
    if (ex->ext) {
        switch (ex->ext->rec->code) {
        case 43: return r128_3d_check(ctx, ex->ext);
        case 2: case 7: return r128_scale_ext_check(ex);
        default: return OS32_ERR_NOSYS;
        }
    }
    int rc = r128_2d_check(ex);
    return rc == OS32_ERR_NOSYS ? r128_scale_check(ex) : rc;
}

static int emit(void *ctx, const struct gfx2_exec *ex, u32 fence)
{
    (void)fence;
    if (ex->ext) {
        switch (ex->ext->rec->code) {
        case 43: return r128_3d_emit(ctx, ex->ext);
        case 2: case 7: return r128_scale_ext_emit(ex);
        default: return OS32_ERR_NOSYS;
        }
    }
    return r128_2d_check(ex) ? r128_scale_emit(ex) : r128_2d_emit(ex);
}

static int kick(void *ctx)
{
    (void)ctx;
    return r128_kick();
}

static int stop(void *ctx)
{
    (void)ctx;
    r128_irq_stop();
    return r128_send_stop() ? OS32_ERR_IO : 0;
}

static int readback(void *ctx, const struct gfx2_exec *ex, u8 *buf)
{
    (void)ctx;
    return r128_2d_readback(ex, buf);
}

static int heap_range(void *ctx, u32 *base, u32 *size, u32 *phys)
{
    (void)ctx;
    return r128_heap_range(base, size, phys);
}

static int alloc(void *ctx, struct gfx2_surf *s)
{
    (void)ctx;
    return r128_surf_alloc(s);
}

static int kva(void *ctx, const struct gfx2_surf *s, u8 **va)
{
    (void)ctx;
    return r128_surf_kva(s, va);
}

static int fence_emit(void *ctx, u32 v2, u32 dl)
{
    (void)ctx;
    return r128_fence_emit(v2, dl);
}

static int fence_state(void *ctx, u32 *completed, u32 *failed)
{
    (void)ctx;
    return r128_fence_state(completed, failed);
}

static int fence_wait(void *ctx, u32 v2, u32 dl)
{
    (void)ctx;
    return r128_fence_wait(v2, dl);
}

const GfxBackendV2 r128_v2 = {
    .abi = GFX_HAL2_ABI,
    .ctx = (void *)&r128_v1,
    .caps = caps,
    .check = check,
    .heap_range = heap_range,
    .alloc = alloc,
    .layout = r128_3d_layout,
    .release = gfx2_display_release,
    .kva = kva,
    .vram_map_attr = PTE_PCD,
    .gart_pfn_limit = 0x1000,
    .gart_bind = r128_gart_bind,
    .gart_unbind = r128_gart_unbind,
    .emit = emit,
    .readback = readback,
    .kick = kick,
    .fence_emit = fence_emit,
    .fence_state = fence_state,
    .fence_wait = fence_wait,
    .enum_head = enum_head,
    .enum_conn = enum_conn,
    .enum_mode = enum_mode,
    .edid = edid,
    .mode_set = mode_set,
    .flip = flip,
    .flip_done = r128_flip_done,
    .vblank_wait = r128_vblank_wait,
    .palette = r128_palette,
    .gamma = gfx2_display_gamma,
    .cursor_image = gfx2_display_cursor_image,
    .cursor_move = gfx2_display_cursor_move,
    .cursor_show = gfx2_display_cursor_show,
    .dpms = gfx2_display_dpms,
    .stop = stop,
};
