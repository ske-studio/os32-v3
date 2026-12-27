#include "backend_of_fb.h"
#include "index8_draw.h"

void of_fb_draw_release(void *ctx) { draw_release(ctx); }

static int present(void *ctx, const struct gfx2_rect *r)
{
    struct of_draw *d = ctx;
    return of_fb_copy(d->pixels, d->width, (u32)d->width * d->height, r->x, r->y, r->w, r->h);
}

static int origin(void *ctx, int row)
{
    (void)ctx;
    of_fb_scroll(row < 0 ? 0 : row);
    return GFX2_HOW_SW;
}

const struct native_ops of_fb_draw_ops = {
    .native_mode = native_mode, .bind_screen = bind_screen,
    .check_native = check_native, .run_native = run_native, .rows = rows, .present = present,
    .front_row = of_fb_row, .origin = origin
};
