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
}

static void mark(struct gfx2_binding *b, const struct gfx2_rect *r, int set)
{
    for (int y = r->y; y < r->y + r->h; ++y) {
        u8 *line = b->dirty + y * stride(b);
        int x = r->x, end = x + r->w;
        while (x < end) {
            if (!(x & 7) && end - x >= 8) {
                int bytes = (end - x) / 8;
                kmemset(line + x / 8, set ? 0xff : 0, bytes);
                x += bytes * 8;
                continue;
            }
            u8 mask = 0x80u >> (x & 7);
            if (set) line[x / 8] |= mask;
            else line[x / 8] &= ~mask;
            x++;
        }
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
    int wait = gfx2_draw_wait(b);
    if (wait) return wait;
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
    for (int y = r.y; y < bottom; y++)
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
