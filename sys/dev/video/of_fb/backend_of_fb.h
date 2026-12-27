#ifndef OS32_BACKEND_OF_FB_H
#define OS32_BACKEND_OF_FB_H
#include "gfx_hal.h"

#ifndef OF_FB_HALF_MIN_W
#define OF_FB_HALF_MIN_W 640
#endif
#ifndef OF_FB_HALF_MIN_H
#define OF_FB_HALF_MIN_H 400
#endif

typedef void (*of_fb_write_color_fn)(void *ctx, u8 index, u8 r, u8 g, u8 b);
/* Platform supplies a validated full-screen alias and a ledger CLIENT shadow.
 * clut holds the boot-programmed physical RGB values, or NULL for text only. */
struct of_fb_desc {
    volatile u8 *display;
    u8 *shadow;
    u32 width, height, pitch, bytes, shadow_pitch, shadow_bytes;
    u32 protected_rows;
    const u8 (*clut)[3];
    int (*palette_allowed)(void);
    of_fb_write_color_fn write_color;
    void *palette_ctx;
};
extern GfxBackend gfx_backend_of_fb;
extern const struct GfxBackendV2 of_fb_v2;
extern const struct native_ops of_fb_draw_ops;
void of_fb_draw_release(void *ctx);
int of_fb_apply_palette(void *ctx, u32 first, u32 count, const u32 *colors);
int of_fb_register_palette(of_fb_write_color_fn write, void *ctx);
void of_fb_leave_palette(void);
void of_fb_enter_frame(void);
void of_fb_select(const GfxMode *m);
void of_fb_reset_frame(void);
void of_fb_scroll(int y);
int of_fb_replace(const u8 *src, u32 pitch, u32 bytes);
int of_fb_bind(const struct of_fb_desc *d);
int of_fb_ready(void);
void of_fb_unbind(void);
int of_fb_palette(int first, int count, const u8 *rgb);
int of_fb_restore_palette(int first, int count, const u8 *rgb);
int of_fb_row(void *ctx, int x, int y, u32 n, const void *in);
int of_fb_present(int x, int y, int w, int h);
int of_fb_copy(const u8 *src, u32 pitch, u32 bytes,
               int x, int y, int w, int h);
#endif
