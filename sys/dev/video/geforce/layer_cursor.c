/* The mode owns one fixed VRAM reservation per head. */
#include "gf_draw_transfer.h"
#include "display/api.h"
#include "sys/hal/gfx/v2/layer_private.h"
#include "paging.h"

static void bind(void *provider, u32 head, void *ctx, struct layer_head *h)
{
    struct gf_draw *d = ctx;
    const struct gf4_test_ops *ops = gf_v2_disp();
    d->display = ops ? ops->ctx : NULL;
    if (d->display) d->display->cursor_layer[head] = h;
}

static void unbind(void *ctx)
{
    struct gf_draw *d = ctx;
    if (d->display) d->display->cursor_layer[d->head] = NULL;
}

static int check(void *ctx, const struct layer_candidate *p, u32 *how)
{
    struct gf_draw *d = ctx;
    *how = p->kind == 1 && d->display ? GFX2_HOW_HW : GFX2_HOW_SW;
    return 0;
}

static int deadline(struct gf_draw *d, u32 us, u32 *dl)
{
    int rc = gf_v2_deadline(d->display->ch, us, dl);
    return gf_v2_rc(rc ? rc : gf4_cursor_deadline(d->display, *dl));
}

static int prepare(void *ctx, const struct layer_candidate *p, struct layer_res *r, u32 us)
{
    struct gf_draw *d = ctx;
    const struct gf4_head_image *h = &d->display->state->head[d->head];
    const struct gf_vram_reservation *v = &h->cursor;
    struct gf_vram_reservation live;
    u32 dl;
    int rc = deadline(d, us, &dl);
    if (rc) return rc;
    if (!h->enabled || h->dpms != GF4_ON || h->blank || (h->mode.t.flags & GF4_DBLSCAN) ||
        h->mode.fmt != GF3_XRGB8888 || p->w != p->h || (p->w != 32 && p->w != 64) ||
        p->x < -32768 || p->x > 32767 || p->y < -32768 || p->y > 32767 ||
        !v->owner || v->bytes < GF4_CURSOR_BYTES || (v->off & (GF4_CURSOR_ALIGN - 1)) ||
        gf_vram_match(d->display->ch, v->owner, v->reservation_id, v->generation,
                      v->off, GF4_CURSOR_BYTES, &live)) return OS32_ERR_NOSYS;
    const u32 *pixels = P2V(p->cursor.pfn << 12);
    for (u32 i = 0; i < p->w * p->h; ++i)
        if (pixels[i] && (pixels[i] >> 24) != 255) return OS32_ERR_NOSYS;
    return 0;
}

static int display(void *ctx, const struct layer_candidate *p, struct layer_res *r, u32 us)
{
    struct gf_draw *d = ctx;
    struct gf4_ctx *c = d->display;
    void *pixels = P2V(p->cursor.pfn << 12);
    bool upload = pixels != r->device_res;
    u32 dl;
    int rc = deadline(d, us, &dl);
    if (rc) return rc;
    if (upload) {
        struct gf4_cursor im = {pixels, p->cursor.bytes, p->w * 4, p->w, p->h, 0, 0};
        rc = gf4_cursor_image(c, d->head, &im, dl);
    }
    if (!rc) rc = gf4_cursor_move(c, d->head, p->x, p->y);
    if (!rc && (upload || !r->issued || c->state->head[d->head].cursor_visible != p->visible))
        rc = gf4_cursor_show(c, d->head, p->visible);
    if (!rc) *r = (struct layer_res){pixels, 1};
    return gf_v2_rc(rc);
}

static int stop(void *ctx, struct layer_res *r, u32 us)
{
    struct gf_draw *d = ctx;
    u32 dl;
    int rc = deadline(d, us, &dl);
    return rc ? rc : gf_v2_rc(gf4_cursor_show(d->display, d->head, false));
}

static void release(void *ctx, struct layer_res *r) {}

const struct layer_io gf_cursor_layers = {
    .bind=bind, .unbind=unbind, .check=check, .prepare=prepare,
    .display=display, .stop=stop, .release=release
};
