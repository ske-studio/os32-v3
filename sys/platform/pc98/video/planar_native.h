#ifndef PC98_PLANAR_NATIVE_H
#define PC98_PLANAR_NATIVE_H

#include "../../../hal/gfx/v2/gfx2_int.h"

struct pc98_planar_ctx {
    u8 *draw[4], *saved[4];
    u16 height;
};

int pc98_native_mode(void *provider, u32 head, u32 fmt, u32 index, GFX2_ModeInfo *out);
int pc98_native_bind(void *provider, u32 head, const GFX2_ModeInfo *mode, struct native_screen *out);
void planar_release(void *ctx);
int pc98_native_rows(void *ctx, u32 write, const struct gfx2_rect *r, u8 *p, u32 pitch);
int pc98_native_check(void *ctx, const struct gfx2_exec *ex, u32 *how);
int pc98_native_run(void *ctx, const struct gfx2_exec *ex, const struct native_changes *changed);
int pc98_base_row(void *ctx, int x, int y, u32 n, void *out);
int pc98_native_origin(void *ctx, int row);
int pc98_front_row(void *ctx, int x, int y, u32 n, const void *in);
int pc98_native_present(void *ctx, const struct gfx2_rect *r);
int planar_apply_palette(void *provider, u32 first, u32 count, const u32 *effective_rgb);
extern const struct native_ops pc98_native_ops;
void gfx_vsync_wait(void);
void pc98_select_origin(int y, int height, int page);
static inline u8 planar_mask(int x, int first, int last, u8 left, u8 right)
{
    return (x == first ? left : 0xff) & (x == last ? right : 0xff);
}

static inline struct pc98_planar_ctx *pc98_planar_ctx(void)
{
    return gfx2_planar_bound() ? gfx2_active()->head[0].binding.screen.ctx : NULL;
}

#endif
