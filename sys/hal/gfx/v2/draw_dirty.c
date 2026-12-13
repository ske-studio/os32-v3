#include "gfx2_int.h"
#include "kdebug_measure.h"
#include "gfx_hal.h"
#include "session.h"
#include "gfx_internal.h"
#include "kmalloc.h"

static u32 stride(const struct gfx2_binding *b)
{
    return (b->screen.draw.w + 7u) / 8u;
}

int gfx2_dirty_alloc(struct gfx2_binding *b, const GFX2_ModeInfo *m)
{
    b->dirty = kzalloc(((m->w + 7u) / 8u) * m->h);
    return b->dirty ? 0 : OS32_ERR_NOSPC;
}

void gfx2_dirty_free(struct gfx2_binding *b)
{
    kfree(b->dirty);
    b->dirty = NULL;
}

static void mark(struct gfx2_binding *b, const struct gfx2_rect *r, int set)
{
    for (int y = r->y; y < r->y + r->h; ++y) {
        u8 *line = b->dirty + y * stride(b);
        for (int x = r->x; x < r->x + r->w; ++x) {
            u8 mask = 0x80u >> (x & 7);
            if (set) line[x / 8] |= mask;
            else line[x / 8] &= ~mask;
        }
    }
}

void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r)
{
    mark(ctx, r, 1);
}

static int is_dirty(const struct gfx2_binding *b, int x, int y)
{
    return b->dirty[y * stride(b) + x / 8] & (0x80u >> (x & 7));
}

static int present(struct gfx2_binding *b, const struct gfx2_rect *r)
{
    int wait = gfx2_draw_wait(b);
    if (wait) return wait;
    int rc = b->ops->present(b->screen.ctx, r);
    if (!rc) mark(b, r, 0);
    else if (rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS && rc != OS32_ERR_BUSY &&
             rc != OS32_ERR_NOSPC)
        gfx2_adapter_lost(gfx2_adapter_get(b->alias->adapter), 0);
    return rc;
}

int gfx2_commit_bound(struct gfx2_binding *b, GXRect dst)
{
    if (!gfx_clip_screen(&dst.x, &dst.y, &dst.w, &dst.h, b->screen.draw.w, b->screen.draw.h))
        return 0;
    struct gfx2_rect r = {dst.x, dst.y, dst.w, dst.h};
    int right = r.x + r.w, bottom = r.y + r.h;
    for (int y = r.y; y < bottom; y++)
        for (int x = r.x; x < right; x++)
            if (!is_dirty(b, x, y)) goto runs;
    int full = present(b, &r);
    KDEBUG_ACCOUNT(if (!full) gfx_counters.commits++);
    return full;

runs:
    KDEBUG_ACCOUNT(int counted = 0);
    for (int y = r.y; y < bottom; y++) {
        int x = r.x;
        while (x < right) {
            while (x < right && !is_dirty(b, x, y)) x++;
            int start = x;
            while (x < right && is_dirty(b, x, y)) x++;
            if (x > start) {
                struct gfx2_rect run = {start, y, x - start, 1};
                int rc = present(b, &run);
                if (rc) return rc;
                KDEBUG_ACCOUNT(if (!counted) { gfx_counters.commits++; counted = 1; });
            }
        }
    }
    return 0;
}
