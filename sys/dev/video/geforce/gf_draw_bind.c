/* D3 2.4: borrow HAL's V or own a private S for this head. */
#include "gf_draw_transfer.h"
#include "display/api.h"
#include "kmalloc.h"

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    if (head >= GF4_HEADS || m->fmt < GFX2_FMT_INDEX8 || m->fmt > GFX2_FMT_XRGB8888)
        return OS32_ERR_INVAL;
    struct gf_draw *d = kmalloc(sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    struct gfx2_surf *s = out->backing;
    if (!s) {
        u32 pitch = (u32)m->w << (m->fmt - GFX2_FMT_INDEX8);
        s = &d->ram;
        *s = (struct gfx2_surf){.owner=LEDGER_OWNER_KERNEL, .pool=GFX2_POOL_SYSMEM,
            .w=m->w, .h=m->h, .fmt=m->fmt, .pitch=pitch, .bytes=pitch*m->h};
        int rc = gfx2_sysmem_alloc(s, s->owner);
        if (rc) {
            kfree(d);
            return rc;
        }
    }
    d->head = head;
    d->surf = s;
    *out = (struct native_screen){.ctx=d, .backing=out->backing,
        .display_fmt=m->fmt, .transfer_fmt=m->fmt,
        .draw={.w=s->w, .h=s->h, .fmt=s->fmt, .pool=s->pool, .pitch=s->pitch,
               .bytes=s->bytes, .gpu_off=s->gpu_off, .kva=s == &d->ram ? s->kva : NULL}};
    return 0;
}

static void drop_mirror(struct gf_mirror *m)
{
    gfx2_mirror_drop(m->surf);
    m->surf = NULL;
}

void gf_draw_release(void *ctx)
{
    struct gf_draw *d = ctx;
    drop_mirror(&gf_mirror[d->head]);
    if (d->surf == &d->ram) gfx2_sysmem_free(&d->ram);
    kfree(d);
}

static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    *how = GFX2_HOW_NOSUPPORT;
    return 0;
}

static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    return OS32_ERR_NOSYS;
}

static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct gf_draw *d = ctx;
    u32 rowbytes = (u32)r->w << (d->surf->fmt - GFX2_FMT_INDEX8);
    struct gf3_ram band = {p, r->h ? pitch*(r->h-1) + rowbytes : 0, pitch};
    return gf_draw_rows(d->surf, write, (struct gf3_rect){r->x,r->y,r->w,r->h}, &band);
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    struct gf_draw *d = ctx;
    return gf_draw_present(d->head, d->surf, (struct gf3_rect){r->x,r->y,r->w,r->h});
}

static int present_emit(void *ctx, const struct gfx2_rect *r)
{
    struct gf_draw *d = ctx;
    return gf_draw_present_emit(d->head, d->surf, (struct gf3_rect){r->x,r->y,r->w,r->h});
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    struct gf_draw *d = ctx;
    return gf_draw_front(d->head, (struct gf3_rect){x, y, n, 1}, in);
}

static int complete(struct gf4_ctx *c, u32 head)
{
    u32 dl;
    int rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
    return rc ? rc : gf4_flip_complete(c, head, dl);
}

static int origin(void *ctx, int row)
{
    struct gf_draw *d = ctx;
    u32 head = d->head, dl;
    const struct gf4_test_ops *ops = gf_v2_disp();
    if (!ops || !ops->ctx || !ops->flip) return OS32_ERR_NOSYS;
    struct gf4_ctx *c = ops->ctx;
    struct gf_mirror *m = &gf_mirror[head];
    const struct gfx2_surf *s = d->surf;
    bool first = !m->surf;
    int rc = 0;
    if (c->hold[head].pending && complete(c, head)) return OS32_ERR_IO;
    if (first) {
        if (row < 0) return GFX2_HOW_HW;
        m->home = c->state->head[head].front;
        rc = gfx2_mirror_new(s->w, s->h, s->fmt, &m->surf);
        if (rc) return rc;
        rc = gf_draw_present(head, s, (struct gf3_rect){0, 0, s->w, s->h});
    }
    struct gf3_surface front = m->home;
    if (row < 0) {
        rc = gf_draw_restore(c, head, s);
    } else {
        const struct gfx2_surf *v = m->surf;
        front = (struct gf3_surface){v->gpu_off + row*v->pitch, s->h*v->pitch,
            v->pitch, s->w, s->h, v->fmt - GFX2_FMT_INDEX8, v->priv[0], v->priv[1]};
    }
    if (!rc) {
        rc = gf_v2_deadline(c->ch, GF3_TIMEOUT_US, &dl);
        if (!rc) rc = ops->flip(c, head, &front, true, dl);
        if (rc == OS32_ERR_AGAIN)
            rc = complete(c, head) ? OS32_ERR_IO : 0;
        else if (rc) rc = gf_v2_rc(rc);
    }
    if ((first && rc) || (row < 0 && !rc)) drop_mirror(m);
    return rc ? rc : GFX2_HOW_HW;
}

const struct native_ops gf_draw_ops = {
    .native_mode=native_mode, .bind_screen=bind_screen, .check_native=check_native,
    .run_native=run_native, .rows=rows, .present = present,
    .present_emit = present_emit,
    .front_row = front_row, .origin = origin, .palette=gf_v2_apply_palette
};
