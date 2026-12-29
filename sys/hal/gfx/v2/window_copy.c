#include "gfx2_int.h"
#include "gfx2_fmt.h"
#include "gfx2_sw.h"
#include "../gfx.h"
#include "app_ids.h"
#include "kstring.h"
#ifdef KDEBUG_MEASURE
#include "kprintf.h"
#endif
#include "session.h"
#include "os32_gui_shared.h"

struct window_binding {
    u32 window, sid, surface_gen, adapter, adapter_gen, width, height, fmt;
};
static struct window_binding windows[GUI_MAX_WINDOWS];

static struct window_binding *window_slot(u32 window)
{
    u32 index = window & 0xffffu;
    return window && index < GUI_MAX_WINDOWS ? &windows[index] : NULL;
}

static struct gfx2_surf *window_surface(u32 sid, u32 generation)
{
    struct gfx2_surf *s = &gfx2_surfs[sid & (GFX2_MAX_SURFACES - 1)];
    if (!sid || s->sid != sid || s->gen != generation ||
        s->state == GFX2_ST_FREE || s->state == GFX2_ST_CLOSING ||
        s->state == GFX2_ST_QUAR || s->state == GFX2_ST_LOST) return NULL;
    return s;
}

void gfx2_windows_to_ram(struct gfx2_adapter *a)
{
    for (u32 i = 0; i < GUI_MAX_WINDOWS; i++) {
        struct gfx2_surf *s = window_surface(windows[i].sid, windows[i].surface_gen);
        if (!s || s->adapter != a->index || s->pool != GFX2_POOL_VRAM) continue;
        if (gfx2_surf_quiesce(s, 1000000u)) continue;
        struct gfx2_surf ram = *s;
        if (gfx2_sysmem_alloc(&ram, s->owner)) continue;
        if (a->be->release(a->ctx, s)) {
            gfx2_sysmem_free(&ram);
            continue;
        }
        gfx2_heap_free(&a->heap, s->heap_off);
        s->pool = GFX2_POOL_SYSMEM;
        s->kva = ram.kva;
        s->sys_pfn = ram.sys_pfn;
        s->sys_n = ram.sys_n;
        s->gpu_off = s->heap_off = 0;
        kmemset(s->priv, 0, sizeof(s->priv));
    }
}

static struct gfx2_view window_view(const struct gfx2_surf *s)
{
    return (struct gfx2_view){.w=s->w, .h=s->h, .pitch=s->pitch, .fmt=s->fmt, .base=s->kva};
}

static int copy_exec(struct gfx2_adapter *a, struct gfx2_surf *s, struct gfx2_binding *draw,
                     GXRect src, GXRect dst, GFX2_Op *op, struct gfx2_exec *ex)
{
    struct gfx2_surf *d = draw->backing;
    if (!d) return OS32_ERR_NOSYS;
    /* The alias identifies the dirty region even when the backend writes d. */
    *op = (GFX2_Op){.op=GFX2_OP_COPY, .rop=GFX2_ROP_SRCCOPY, .src=s->sid, .dst=draw->alias->sid,
                    .sx=src.x, .sy=src.y, .sw=src.w, .sh=src.h,
                    .dx=dst.x, .dy=dst.y, .dw=dst.w, .dh=dst.h};
    *ex = (struct gfx2_exec){.op=op, .src=s, .dst=d, .sv=window_view(s), .dv=window_view(d),
        .clip={dst.x, dst.y, dst.w, dst.h}, .planemask=gfx2_surface_mask(a, s), .plan.dense=1};
    int rc = gfx2_check_exec(a, ex, &ex->how);
    if (rc) return rc;
    return ex->how == GFX2_HOW_HW ? 0 : OS32_ERR_NOSYS;
}

static int card_window(struct gfx2_adapter *a, struct gfx2_surf *s, struct gfx2_binding *draw)
{
    if (gfx_screen_owner() != APP_ID_SHELL) return OS32_ERR_NOSYS;
    GXRect r = {0, 0, s->w < draw->alias->w ? s->w : draw->alias->w,
                      s->h < draw->alias->h ? s->h : draw->alias->h};
    GFX2_Op op;
    struct gfx2_exec ex;
    int rc = copy_exec(a, s, draw, r, r, &op, &ex);
    if (rc) return rc;
    op = (GFX2_Op){.op=GFX2_OP_MONO, .dst=s->sid, .dw=s->w, .dh=1, .pitch=(s->w + 7) / 8};
    ex = (struct gfx2_exec){.op=&op, .dst=s, .dv=window_view(s), .clip={0, 0, s->w, 1},
                            .cpu_pitch=op.pitch, .planemask=gfx2_surface_mask(a, s)};
    rc = gfx2_check_exec(a, &ex, &ex.how);
    if (rc) return rc;
    return ex.how == GFX2_HOW_HW ? 0 : OS32_ERR_NOSYS;
}

int gfx2_bind_window(u32 window, u32 index, u32 gen, u32 sid, u32 sg, u32 w, u32 h)
{
    struct window_binding *slot = window_slot(window);
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    struct gfx2_binding *draw;
    if (!slot || !a) return OS32_ERR_INVAL;
    if (a->gen != gen) return OS32_ERR_STALE;
    struct gfx2_surf *s = window_surface(sid, sg);
    if (!s) return OS32_ERR_STALE;
    if (s->adapter != index || s->pool == GFX2_POOL_GART || s->w != w || s->h != h)
        return OS32_ERR_INVAL;
    int rc = gfx2_binding_get(a, 0, &draw);
    if (rc) return rc;
    if (s->fmt != draw->screen.transfer_fmt) return OS32_ERR_INVAL;
    if (s->pool == GFX2_POOL_VRAM) {
        rc = card_window(a, s, draw);
        if (rc) return rc;
    }
    *slot = (struct window_binding){window, sid, sg, index, gen, w, h, s->fmt};
#ifdef KDEBUG_MEASURE
    kprintf(KLOG_ATTR, "[gfx2] window=%x pool=%u\n", window, s->pool);
#endif
    return 0;
}

int gfx2_unbind_window(u32 window)
{
    struct window_binding *slot = window_slot(window);
    if (slot && slot->window == window) *slot = (struct window_binding){0};
    return 0;
}

static int rect_fits(GXRect r, int w, int h)
{
    return r.w > 0 && r.h > 0 && r.x >= 0 && r.y >= 0 &&
           r.x <= w - r.w && r.y <= h - r.h;
}

int gfx2_copy_bound_rect(struct gfx2_surf *s, GXRect src, struct gfx2_binding *draw, GXRect dst)
{
    if (!rect_fits(src, s->w, s->h) || !rect_fits(dst, draw->alias->w, draw->alias->h))
        return OS32_ERR_INVAL;
    if (s->pool == GFX2_POOL_VRAM) {
        struct gfx2_adapter *a = gfx2_adapter_get(s->adapter);
        GFX2_Op op;
        struct gfx2_exec ex;
        int rc = copy_exec(a, s, draw, src, dst, &op, &ex);
        if (rc == OS32_ERR_NOSYS) return OS32_ERR_STALE;
        return rc ? rc : gfx2_emit_sync(a, &ex);
    }
    u32 cpp = 1;
    if (s->fmt != GFX2_FMT_INDEX8) {
        struct gfx2_fmt_info fmt;
        if (gfx2_fmt_info(s->fmt, &fmt)) return OS32_ERR_INVAL;
        cpp = fmt.cpp;
    }
    u8 *pixels = s->kva + (u32)src.y * s->pitch + (u32)src.x * cpp;
    for (int y = 0; !draw->screen.display_fmt && y < src.h; y++)
        for (int x = 0; x < src.w; x++)
            if (pixels[y * s->pitch + x] >= 16) return OS32_ERR_INVAL;
    struct gfx2_rect r = {dst.x, dst.y, dst.w, dst.h};
    int wait = gfx2_draw_wait(draw);
    if (wait) return wait;
    int rc = draw->ops->rows(draw->screen.ctx, 1, &r, pixels, s->pitch);
    if (!rc) gfx2_dirty_mark(draw, &r);
    else if (rc == OS32_ERR_IO) gfx2_adapter_lost(gfx2_adapter_get(s->adapter), 0);
    return rc;
}

int gfx2_copy_window(u32 window, GXRect src, int dx, int dy)
{
    struct window_binding *slot = window_slot(window);
    struct gfx2_binding *draw;
    if (!slot || slot->window != window) return OS32_ERR_STALE;
    struct gfx2_surf *s = window_surface(slot->sid, slot->surface_gen);
    struct gfx2_adapter *a = gfx2_active();
    if (!s || !a) return OS32_ERR_STALE;
    int rc = gfx2_binding_get(a, 0, &draw);
    if (rc) return rc;
    if (s->fmt != draw->screen.transfer_fmt) return OS32_ERR_STALE;
    return gfx2_copy_bound_rect(s, src, draw, (GXRect){dx, dy, src.w, src.h});
}
