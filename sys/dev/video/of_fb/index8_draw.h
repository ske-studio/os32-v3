/* CPU-backed INDEX8 native screens shared by the PowerMac displays. */
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "kstring.h"

struct of_draw {
    u16 width, height;
    u8 pixels[];
};

static u32 pages(u32 bytes)
{
    return 1 + (sizeof(struct of_draw) + bytes - 1) / PAGE_SIZE;
}

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    (void)provider; (void)head; (void)fmt; (void)index; (void)out;
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    (void)provider;
    (void)head;
    u32 bytes = (u32)m->w * m->h, pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, pages(bytes), MEM_POOL_BASE / PAGE_SIZE,
                               pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &pfn)) return OS32_ERR_NOSPC;
    struct of_draw *d = P2V(pfn * PAGE_SIZE);
    d->width = m->w;
    d->height = m->h;
    kmemset(d->pixels, 0, bytes);
    kmemset(out, 0, sizeof(*out));
    out->display_fmt = out->transfer_fmt = m->fmt;
    out->ctx = d;
    out->draw.w = out->draw.pitch = m->w;
    out->draw.h = m->h;
    out->draw.fmt = m->fmt;
    out->draw.pool = GFX2_POOL_SYSMEM;
    out->draw.bytes = bytes;
    out->draw.kva = d->pixels;
    return 0;
}

static void draw_release(void *ctx)
{
    struct of_draw *d = ctx;
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(d) / PAGE_SIZE, pages((u32)d->width * d->height));
}

static int check_native(void *ctx, const struct gfx2_exec *ex, u32 *how)
{
    (void)ctx; (void)ex;
    *how = GFX2_HOW_NOSUPPORT;
    return 0;
}

static int run_native(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed)
{
    (void)ctx; (void)ex; (void)changed;
    return OS32_ERR_NOSYS;
}

static int rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch)
{
    struct of_draw *d = ctx;
    for (int y = 0; y < r->h; ++y) {
        u8 *row = d->pixels + (u32)(r->y + y) * d->width + r->x;
        if (write) kmemcpy(row, p + y * pitch, r->w);
        else kmemcpy(p + y * pitch, row, r->w);
    }
    return 0;
}
