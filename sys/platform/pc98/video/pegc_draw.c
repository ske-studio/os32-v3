/* Fixed INDEX8 DRAW is kernel-owned RAM. Only present accesses the selected window. */
#include "pc98_video.h"
#include "kdebug_measure.h"
#include "gfx_hal.h"
#include "pegc.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "paging.h"
#include "kstring.h"

enum { DRAW_BYTES = PEGC_PITCH * PEGC_HEIGHT_480,
       DRAW_PAGES = (DRAW_BYTES + PAGE_SIZE - 1) / PAGE_SIZE };

static int native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    return OS32_ERR_INVAL;
}

static int bind_screen(void *provider, u32 head, const GFX2_ModeInfo *mode,
                       struct native_screen *out)
{
    u32 pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, DRAW_PAGES, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), 0, &pfn)) return OS32_ERR_NOSPC;
    u8 *pixels = P2V(pfn * PAGE_SIZE);
    kmemset(pixels, 0, DRAW_BYTES);
    *out = (struct native_screen){
        .draw = {.w = mode->w, .h = mode->h, .fmt = mode->fmt, .pool = GFX2_POOL_SYSMEM,
                 .pitch = PEGC_PITCH, .bytes = DRAW_BYTES, .kva = pixels},
        .display_fmt = mode->fmt, .transfer_fmt = mode->fmt, .ctx = pixels
    };
    return 0;
}

void pegc_draw_release(void *pixels)
{
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(pixels) / PAGE_SIZE, DRAW_PAGES);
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
    for (int j = 0; j < r->h; ++j) {
        u8 *line = (u8 *)ctx + (r->y + j) * PEGC_PITCH + r->x;
        if (write) kmemcpy(line, p + j * pitch, r->w);
        else kmemcpy(p + j * pitch, line, r->w);
    }
    return 0;
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    GfxSyncCtx *sync;
    u32 mode;
    if (gfx2_sync_get(gfx2_active(), 0, &sync, &mode))
        return OS32_ERR_NOSYS;
    const u8 *src = (u8 *)ctx + r->y * PEGC_PITCH + r->x;
    int rc = gfxsync_write_rows(sync, r->x, r->y, r->w, r->h, src, PEGC_PITCH);
    KDEBUG_ACCOUNT(if (!rc) gfx_counters.present_bytes += r->w * r->h);
    return rc ? rc : gfxsync_flush(sync);
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    GfxSyncCtx *sync;
    u32 mode;
    if (gfx2_sync_get(gfx2_active(), 0, &sync, &mode))
        return OS32_ERR_NOSYS;
    int rc = gfxsync_write_rows(sync, x, y, n, 1, in, n);
    return rc ? rc : gfxsync_flush(sync);
}

const struct native_ops pegc_native_ops = {
    .native_mode = native_mode, .bind_screen = bind_screen, .check_native = check_native,
    .run_native = run_native, .rows = rows, .present = present,
    .front_row = front_row
};
