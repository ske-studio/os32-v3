#include "planar_native.h"
#include "pc98_video.h"
#include "pc98.h"
#include "kdebug_measure.h"
#include "../../../hal/gfx/gfx_internal.h"
#include "platform_display_fallback.h"
#include "display_restore.h"
#include "kstring.h"

int pc98_native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out)
{
    (void)provider;
    if (head || fmt || index >= 2) return OS32_ERR_INVAL;
    const GfxMode *mode = &gfx_backend_pc98.modes[index];
    *out = (GFX2_ModeInfo){.id = index + 1, .w = mode->width, .h = mode->height};
    return 0;
}

static u32 planar_pages(u16 height)
{
    u32 plane_bytes = GFX_BPL * height;
    return (sizeof(struct pc98_planar_ctx) + 2 * GVRAM_PLANES * plane_bytes + PAGE_SIZE - 1)
           / PAGE_SIZE;
}

int pc98_native_bind(void *provider, u32 head, const GFX2_ModeInfo *mode, struct native_screen *out)
{
    (void)provider;
    (void)head;
    u16 h = mode->h;
    u32 plane_bytes = GFX_BPL * h;
    u32 pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, planar_pages(h), MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_limit_pfn(), 0, &pfn)) return OS32_ERR_NOSPC;

    struct pc98_planar_ctx *ctx = P2V(pfn * PAGE_SIZE);
    ctx->height = h;
    u8 *planes = (u8 *)(ctx + 1);
    for (unsigned i = 0; i < GVRAM_PLANES; i++) {
        ctx->draw[i] = planes + i * plane_bytes;
        ctx->saved[i] = planes + (GVRAM_PLANES + i) * plane_bytes;
    }
    kmemset(ctx->draw[0], 0, GVRAM_PLANES * plane_bytes);

    if (h == gfx_current_height) {
        int front = gfx_display_page;
        _out(GDC_ACCESS_PAGE, front);
        for (unsigned i = 0; i < GVRAM_PLANES; i++)
            kmemcpy(ctx->saved[i], display_planar_plane(i), plane_bytes);
        _out(GDC_ACCESS_PAGE, front ^ 1);
    } else {
        gfx_backend_pc98.selected_mode = &gfx_backend_pc98.modes[mode->id - 1];
        gfx_current_height = h;
        gfx_reset_page_history();
        pc98_start_selected_mode(h == GFX_HEIGHT_200, bb, plane_bytes);
        kmemset(ctx->saved[0], 0, GVRAM_PLANES * plane_bytes);
    }
    gfx_set_flip_enabled(0);
    *out = (struct native_screen){
        .draw = {.w = GFX_WIDTH, .h = h, .pool = GFX2_POOL_SYSMEM,
                 .pitch = GFX_BPL, .bytes = GVRAM_PLANES * plane_bytes},
        .transfer_fmt = GFX2_FMT_INDEX8, .ctx = ctx
    };
    return 0;
}

void planar_release(void *ptr)
{
    struct pc98_planar_ctx *ctx = ptr;
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(ctx) / PAGE_SIZE, planar_pages(ctx->height));
}

const struct native_ops pc98_native_ops = {
    .native_mode = pc98_native_mode,
    .bind_screen = pc98_native_bind,
    .check_native = pc98_native_check,
    .run_native = pc98_native_run,
    .rows = pc98_native_rows,
    .present = pc98_native_present,
    .base_row = pc98_base_row, .front_row = pc98_front_row,
    .origin = pc98_native_origin
};

int planar_apply_palette(void *provider, u32 first, u32 count, const u32 *effective_rgb)
{
    (void)provider;
    u32 i;
    for (i = 0; i < count && first + i < 16; ++i) {
        u32 c = effective_rgb[i];
        display_palette4_write(first + i, ((c >> 16) & 255) / 17,
                               ((c >> 8) & 255) / 17, (c & 255) / 17);
    }
    KDEBUG_ACCOUNT(gfx_counters.io_accesses += i * 4);
    return 0;
}
