#include "layer_private.h"
#include "gfx2_int.h"
#include "kdebug_measure.h"
#include "gfx_hal.h"
#include "session.h"
#include "gfx_internal.h"
#include "kstring.h"

static u32 stride(const struct gfx2_binding *b)
{
    return (b->screen.draw.w + 7u) / 8u;
}

int gfx2_dirty_alloc(struct gfx2_binding *b, const GFX2_ModeInfo *m)
{
    u32 bytes = ((m->w + 7u) / 8u) * m->h;
    int rc = pages_alloc(&b->dirty_pages, bytes);
    if (rc) return rc;
    b->dirty = P2V(b->dirty_pages.pfn * PAGE_SIZE);
    return 0;
}

void gfx2_dirty_free(struct gfx2_binding *b)
{
    pages_free(&b->dirty_pages);
    b->dirty = NULL;
    b->dirty_full = (struct gfx2_rect){0};
}

static bool contains(const struct gfx2_rect *a, const struct gfx2_rect *r)
{
    return r->x >= a->x && r->x + r->w <= a->x + a->w &&
           r->y >= a->y && r->y + r->h <= a->y + a->h;
}

static void mark(struct gfx2_binding *b, const struct gfx2_rect *r, int set)
{
    struct gfx2_rect *full = &b->dirty_full;
    if (!set) {
        if (r->x < full->x + full->w && full->x < r->x + r->w &&
            r->y < full->y + full->h && full->y < r->y + r->h)
            *full = (struct gfx2_rect){0};
    } else if (!contains(full, r)) {
        *full = *r;
    }
    if (r->w <= 0 || r->h <= 0) return;
    int end = r->x + r->w;
    int first = r->x / 8, last = (end - 1) / 8;
    u8 left = 0xffu >> (r->x & 7);
    u8 right = 0xffu << (7 - ((end - 1) & 7));
    if (first == last) left &= right;
    u32 pitch = stride(b);
    for (int y = r->y; y < r->y + r->h; ++y) {
        u8 *line = b->dirty + y * pitch;
        if (set) line[first] |= left;
        else line[first] &= ~left;
        if (first == last) continue;
        if (last > first + 1)
            kmemset(line + first + 1, set ? 0xff : 0, last - first - 1);
        if (set) line[last] |= right;
        else line[last] &= ~right;
    }
}

void gfx2_dirty_mark(void *ctx, const struct gfx2_rect *r)
{
    mark(ctx, r, 1);
}

/* Return the first pixel outside the run of equal bits. */
static int run_end(const struct gfx2_binding *b, int y, int x, int end, int set)
{
    const u8 *line = b->dirty + y * stride(b);
    while (x < end) {
        if (!(x & 7) && end - x >= 32) {
            u32 word;
            __builtin_memcpy(&word, line + x / 8, sizeof(word));
            if (word == (set ? U32_MAX : 0)) {
                x += 32;
                continue;
            }
        }
        u8 byte = line[x / 8];
        if (!(x & 7) && end - x >= 8 && byte == (set ? 0xff : 0)) x += 8;
        else if (!!(byte & (0x80u >> (x & 7))) == set) x++;
        else break;
    }
    return x;
}

static int present(struct gfx2_binding *b, const struct gfx2_rect *r)
{
    if (!b->ops->present_emit) { /* devices with present_emit order the copy after the drawing */
        int wait = gfx2_draw_wait(b);
        if (wait) return wait;
    }
    GXRect dst = {r->x, r->y, r->w, r->h};
    int rc = layer_present(b->layers, &dst);
    struct gfx2_rect clean = *r;
    clean.h = b->layers->done;
    mark(b, &clean, 0);
    return rc;
}

int gfx2_commit_bound(struct gfx2_binding *b, GXRect dst)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    if (!gfx_clip_screen(&dst.x, &dst.y, &dst.w, &dst.h, b->screen.draw.w, b->screen.draw.h))
        return 0;
    struct gfx2_rect r = {dst.x, dst.y, dst.w, dst.h};
    int right = r.x + r.w, bottom = r.y + r.h;
    /* An application usually presents the rectangle it has just drawn. */
    for (int y = contains(&b->dirty_full, &r) ? bottom : r.y; y < bottom; y++)
        if (run_end(b, y, r.x, right, 1) != right) goto runs;
    int full = present(b, &r);
    KDEBUG_ACCOUNT(if (!full) gfx_counters.commits++);
    return full;

runs:
    KDEBUG_ACCOUNT(int counted = 0);
    for (int y = r.y; y < bottom; y++) {
        int x = r.x;
        while (x < right) {
            x = run_end(b, y, x, right, 0);
            int start = x;
            x = run_end(b, y, x, right, 1);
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
