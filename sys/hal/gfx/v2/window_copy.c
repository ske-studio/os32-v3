#include "gfx2_int.h"
#include "gfx2_fmt.h"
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

int gfx2_bind_window(u32 window, u32 index, u32 gen, u32 sid, u32 sg, u32 w, u32 h)
{
    struct window_binding *slot = window_slot(window);
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    struct gfx2_binding *draw;
    if (!slot || !a) return OS32_ERR_INVAL;
    if (a->gen != gen) return OS32_ERR_STALE;
    struct gfx2_surf *s = window_surface(sid, sg);
    if (!s) return OS32_ERR_STALE;
    if (s->adapter != index || s->pool != GFX2_POOL_SYSMEM || s->w != w || s->h != h)
        return OS32_ERR_INVAL;
    int rc = gfx2_binding_get(a, 0, &draw);
    if (rc) return rc;
    if (s->fmt != draw->screen.transfer_fmt) return OS32_ERR_INVAL;
    *slot = (struct window_binding){window, sid, sg, index, gen, w, h, s->fmt};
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
