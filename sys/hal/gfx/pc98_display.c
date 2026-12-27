#include "v2/gfx2_int.h"
#include "v2/layer_private.h"
#include "pc98_display.h"
#include "app_ids.h"
#include "kstring.h"

#pragma weak pc98_display_provider
static u32 exclusive_sid;

int gfx_display_exclusive(u32 sid)
{
    return exclusive_sid && (!sid || sid == exclusive_sid);
}

void pc98_display_stop(void)
{
    if (!exclusive_sid) return;
    pc98_display_provider.stop();
    exclusive_sid = 0;
}

static int readable(u32 addr, u32 size)
{
    return !size || gfx2_range(addr, size, size, 1, 1, 0);
}

static int rectangles(u32 addr, u32 count, u32 height)
{
    if (count > PC98_RECT_MAX || !readable(addr, count * sizeof(PC98Rect))) return 0;
    const PC98Rect *r = (const PC98Rect *)addr;
    for (u32 i = 0; i < count; ++i, ++r)
        if (r->x >= PC98_DISPLAY_WIDTH || r->y >= height || !r->width || !r->height ||
            r->width > PC98_DISPLAY_WIDTH - r->x || r->height > height - r->y) return 0;
    return 1;
}

static int valid(u32 op, u32 addr, u32 bytes, u32 h, PC98Args *args)
{
    static const u32 sizes[] = {0, sizeof(PC98Begin), sizeof(PC98Present),
                                sizeof(u32), sizeof(PC98Raster), 0};
    if (op == PC98_END) return !addr && !bytes;
    if (!op || op > PC98_END || bytes != sizes[op] || !readable(addr, bytes)) return 0;
    kmemcpy(args, (void *)addr, bytes);
    u32 size = PC98_DISPLAY_ROW_BYTES * h;
    if (op == PC98_BEGIN) {
        PC98Begin b = args->begin;
        return b.width == PC98_DISPLAY_WIDTH && b.height == h && b.size == size &&
               gfx2_range(b.pixels, size, size, 1, 1, 1) &&
               b.pixels - addr >= bytes && addr - b.pixels >= size;
    }
    if (op == PC98_PRESENT) {
        PC98Present p = args->present;
        return p.size == size && readable(p.pixels, size) &&
               rectangles(p.rects, p.count, h) && rectangles(p.previous, p.prev_count, h);
    }
    if (op == PC98_SCROLL) return args->origin < h;
    PC98Raster r = args->raster;
    return r.count && r.count <= PC98_ROW_MAX &&
           readable(r.rows, r.count * sizeof(PC98Row));
}

int pc98_display(u32 op, u32 sid, u32 addr, u32 bytes)
{
    const struct pc98_display_ops *ops = &pc98_display_provider;
    struct gfx2_adapter *a = gfx2_active();
    if (!ops || !a || a->v1 != ops->backend || !a->heads) return OS32_ERR_NOSYS;
    struct gfx2_binding *b = &a->head[0].binding;
    if (!b->alias) return OS32_ERR_BUSY;
    if (!ops->supported(b)) return OS32_ERR_NOSYS;
    struct gfx2_caller c;
    int rc;
    if (gfx2_caller_get(&c) || c.app_id < APP_ID_MIN || c.app_id != gfx_screen_owner() ||
        a->state != GFX2_AD_OK || b->generation != a->gen || b->alias->head ||
        b->alias->role != GFX2_ROLE_DRAW || gfx2_surf_get(sid, c.owner, &rc) != b->alias)
        return OS32_ERR_BUSY;
    if (!op || op > PC98_END) return OS32_ERR_INVAL;
    if (op == PC98_BEGIN) {
        struct layer_head *l = b->layers;
        if (exclusive_sid || b->alias->state != GFX2_ST_IDLE ||
            !gfx2_fence_done(a, b->alias->last_write) || !gfx2_fence_done(a, b->alias->last_read) ||
            (l && (l->current[0].visible || l->current[1].visible || l->overlay)))
            return OS32_ERR_BUSY;
        for (u32 i = 0; i < PC98_PLANE_ROW_BYTES * b->alias->h; ++i)
            if (b->dirty[i]) return OS32_ERR_BUSY;
    } else if (!exclusive_sid || sid != exclusive_sid) return OS32_ERR_BUSY;
    PC98Args args;
    if (!valid(op, addr, bytes, b->alias->h, &args)) return OS32_ERR_INVAL;
    if (op == PC98_BEGIN) gfx2_scroll_end(b);
    rc = ops->run(op, &args);
    if (!rc) exclusive_sid = op == PC98_END ? 0 : sid;
    return rc;
}
