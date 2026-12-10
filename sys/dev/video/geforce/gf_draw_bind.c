/* D2 2.1: each binding owns its DRAW and names the presenting head. */
#include "gf_draw_transfer.h"
#include "display/api.h"
#include "kmalloc.h"

struct gf_draw {
    u32 head;
    struct gfx2_surf surf;
};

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
    u32 pitch = (u32)m->w << (m->fmt - GFX2_FMT_INDEX8);
    *d = (struct gf_draw){.head=head, .surf={.owner=LEDGER_OWNER_KERNEL, .bytes=pitch*m->h}};
    struct gfx2_surf *s = &d->surf;
    int rc = gfx2_sysmem_alloc(s, s->owner);
    if (rc) {
        kfree(d);
        return rc;
    }
    s->pool = GFX2_POOL_SYSMEM;
    s->w = m->w; s->h = m->h; s->pitch = pitch; s->fmt = m->fmt;
    *out = (struct native_screen){.ctx=d, .display_fmt=m->fmt, .transfer_fmt=m->fmt,
        .draw={.w=s->w, .h=s->h, .fmt=s->fmt, .pool=s->pool, .pitch=pitch,
               .bytes=s->bytes, .kva=s->kva}};
    return 0;
}

void gf_draw_release(void *ctx)
{
    struct gf_draw *d = ctx;
    gfx2_sysmem_free(&d->surf);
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
    u32 rowbytes = (u32)r->w << (d->surf.fmt - GFX2_FMT_INDEX8);
    struct gf3_ram band = {p, r->h ? pitch*(r->h-1) + rowbytes : 0, pitch};
    return gf_draw_rows(&d->surf, write, (struct gf3_rect){r->x,r->y,r->w,r->h}, &band);
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    struct gf_draw *d = ctx;
    return gf_draw_present(d->head, &d->surf, (struct gf3_rect){r->x,r->y,r->w,r->h});
}

const struct native_ops gf_draw_ops = {
    .native_mode=native_mode, .bind_screen=bind_screen, .check_native=check_native,
    .run_native=run_native, .rows=rows, .present=present, .palette=gf_v2_apply_palette
};
