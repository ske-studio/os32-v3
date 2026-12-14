/* The prepared DRAW belongs to the requested mode, even before mode_set. */
#include "trident.h"
#include "kdebug_measure.h"
#include "trident_module.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "kmalloc.h"

struct tri_draw {
    struct trident_device *device;
    struct tri_surface surface;
    struct gfx2_surf ram;
};

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *m, struct native_screen *out)
{
    u8 cpp, format;
    switch (m->fmt) {
    case GFX2_FMT_INDEX8: cpp = 1; format = TRI_FMT_INDEX8; break;
    case GFX2_FMT_RGB565: cpp = 2; format = TRI_FMT_RGB565; break;
    case GFX2_FMT_XRGB8888: cpp = 4; format = TRI_FMT_XRGB8888; break;
    default: return OS32_ERR_INVAL;
    }
    struct tri_draw *d = kmalloc(sizeof(*d));
    if (!d) return OS32_ERR_NOSPC;
    u32 pitch = (u32)m->w * cpp;
    u32 bytes = pitch * m->h;
    d->device = provider;
    d->surface = (struct tri_surface){.width=m->w, .height=m->h, .cpp=cpp,
        .format=format, .pitch=pitch, .bytes=bytes};
    d->ram.owner = LEDGER_OWNER_KERNEL;
    d->ram.bytes = bytes;
    int rc = gfx2_sysmem_alloc(&d->ram, d->ram.owner);
    if (rc) { kfree(d); return rc; }
    *out = (struct native_screen){.ctx=d, .display_fmt=m->fmt, .transfer_fmt=m->fmt,
        .draw={.w=m->w, .h=m->h, .fmt=m->fmt, .pool=GFX2_POOL_SYSMEM,
               .pitch=pitch, .bytes=bytes, .kva=d->ram.kva}};
    return 0;
}

void trident_draw_release(void *ctx)
{
    struct tri_draw *d = ctx;
    gfx2_sysmem_free(&d->ram);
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
    struct tri_draw *d = ctx;
    const struct tri_surface *s = &d->surface;
    for (int i = 0; i < r->h; ++i) {
        u8 *row = d->ram.kva + (r->y + i) * s->pitch + r->x * s->cpp;
        u8 *dst = write ? row : p;
        const u8 *src = write ? p : row;
        for (int j = 0; j < r->w * s->cpp; ++j) dst[j] = src[j];
        p += pitch;
    }
    return 0;
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    struct tri_draw *d = ctx;
    int rc = tri_transfer(d->device, &d->surface, d->ram.kva, &d->device->mode.display, NULL, r);
    KDEBUG_ACCOUNT(if (!rc) trident_context->counters->present_bytes += r->w * r->h * d->surface.cpp);
    return rc;
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    struct tri_draw *d = ctx;
    const struct gfx2_rect r = {x, y, n, 1};
    return tri_front_rows(d->device, &r, in, n * d->surface.cpp);
}

const struct native_ops trident_draw_ops = {
    .native_mode=native_mode, .bind_screen=bind_screen, .check_native=check_native,
    .run_native=run_native, .rows=rows, .present = present,
    .front_row = front_row, .palette=tri_hal_palette
};
