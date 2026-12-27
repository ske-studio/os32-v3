#include "gfx2_int.h"
#include "layer_private.h"
#include "paging.h"
#include "kstring.h"

#define CURSOR_DL_US 1000000u

static int copy_image(const struct gfx2_surf *s, struct layer_pages *image)
{
    u32 row = 4 * s->w;
    for (u32 y = 0; y < s->h; ++y) {
        const u8 *p = s->kva + y * s->pitch;
        for (u32 x = 0; x < s->w; ++x, p += 4)
            if (p[0] > p[3] || p[1] > p[3] || p[2] > p[3])
                return OS32_ERR_INVAL;
    }
    int rc = pages_alloc(image, row * s->h);
    if (rc) return rc;
    u8 *dst = P2V(image->pfn << 12);
    for (u32 y = 0; y < s->h; ++y)
        kmemcpy(dst + y * row, s->kva + y * s->pitch, row);
    return 0;
}

static int apply(struct layer_head *h, struct layer_candidate *next)
{
    /* transition clips box in place. Rebuild it from the requested position. */
    next->box = (GXRect){next->x, next->y, next->w, next->h};
    return layer_set(h, 1, next, CURSOR_DL_US);
}

int cursor_layer_image(struct layer_head *h, u32 owner, u32 sid)
{
    int rc;
    struct gfx2_surf *s = gfx2_surf_get(sid, owner, &rc);
    if (!s) return rc == OS32_ERR_INVAL ? OS32_ERR_BUSY : OS32_ERR_STALE;
    if ((s->flags & GFX2_SF_ALIAS) || s->adapter != h->a) return OS32_ERR_INVAL;
    if (s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW)
        return OS32_ERR_BUSY;
    if (s->state != GFX2_ST_IDLE) return OS32_ERR_STALE;
    if (s->fmt != GFX2_FMT_ARGB8888 ||
        !s->w || s->w > 64 || !s->h || s->h > 64) return OS32_ERR_INVAL;

    struct layer_candidate next = h->current[1];
    struct layer_pages old = next.cursor;
    rc = gfx2_cpu_begin(s, GFX2_CPU_R, CURSOR_DL_US);
    if (rc < 0) return rc == OS32_ERR_NOSYS ? rc : OS32_ERR_IO;
    rc = s->kva ? copy_image(s, &next.cursor) : OS32_ERR_INVAL;
    gfx2_cpu_end(s, GFX2_CPU_R, NULL);
    if (rc) return rc;
    next.w = s->w;
    next.h = s->h;
    rc = apply(h, &next);
    if (rc) {
        pages_free(&next.cursor);
        return rc;
    }
    h->cursor_owner = owner;
    pages_free(&old);
    return 0;
}

int cursor_layer_move(struct layer_head *h, i32 x, i32 y)
{
    struct layer_candidate next = h->current[1];
    next.x = x;
    next.y = y;
    return apply(h, &next);
}

int cursor_layer_show(struct layer_head *h, u32 show)
{
    struct layer_candidate next = h->current[1];
    if (show > 1 || (show && !next.cursor.n)) return OS32_ERR_INVAL;
    if (next.visible == show) return 0;
    next.visible = show;
    return apply(h, &next);
}
