#include "r128.h"
#include "r128_reg.h"
#include "sys/hal/gfx/gfx_internal.h"
#include "../of_fb/index8_draw.h"
#include "../of_fb/index8_store.h"

static void store_row(int x, int y, u32 n, const u8 *p)
{
    volatile u8 *dst = r128->vram + y * r128->of_width + x;
    while (n && ((uptr)dst & 3)) {
        *dst++ = *p++;
        n--;
    }
    index8_store((volatile u32 *)dst, p, n / 4);
    for (u32 i = n & ~3u; i < n; i++) dst[i] = p[i];
}

static int front_row(void *ctx, int x, int y, u32 n, const void *in)
{
    (void)ctx;
    store_row(x, y, n, in);
    __sync_synchronize();
    return 0;
}

static int copy_rect(const u8 *src, u32 pitch, int x, int y, int w, int h)
{
    if (!src || x < 0 || y < 0 || w <= 0 || h <= 0 ||
        (u32)x + w > r128->of_width || (u32)y + h > r128->of_height)
        return OS32_ERR_INVAL;
    for (int i = y; i < y + h; i++)
        store_row(x, i, w, src + i * pitch + x);
    __sync_synchronize();
    return 0;
}

void r128_scan(const u8 *src, u32 pitch)
{
    copy_rect(src, pitch, 0, 0, r128->of_width, r128->of_height);
    *r128->scan_view = (struct r128_scan_view){
        .va = r128->vram, .stride = r128->of_width, .width = r128->of_width,
        .height = r128->of_height, .pixel_bytes = 1,
        .offset_reg = r128->mmio + CRTC_OFFSET, .builtin = r128->vram};
}

int r128_present(int x, int y, int w, int h)
{
    if (!gfx_clip_screen(&x, &y, &w, &h, r128->of_width, r128->of_height)) return 0;
    return copy_rect(r128->backend->bb_base, r128->backend->bb_pitch, x, y, w, h);
}

static int present(void *ctx, const struct gfx2_rect *r)
{
    struct of_draw *d = ctx;
    return copy_rect(d->pixels, d->width, r->x, r->y, r->w, r->h);
}

void r128_release(void *ctx) { draw_release(ctx); }

const struct native_ops r128_draw = {
    .native_mode = native_mode, .bind_screen = bind_screen,
    .check_native = check_native, .run_native = run_native, .rows = rows,
    .present = present, .front_row = front_row
};
