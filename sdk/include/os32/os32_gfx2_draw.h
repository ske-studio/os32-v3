#ifndef OS32_GFX2_DRAW_H
#define OS32_GFX2_DRAW_H

#include "os32_gfx2.h"

typedef struct GX GX;
typedef struct GXSurface GXSurface;
typedef struct { int x, y, w, h; } GXRect;
typedef struct { unsigned long kind, value; } GXColor;

#define GX_COLOR_ARGB 0u
#define GX_COLOR_INDEX 1u
#define GX_USAGE_CPU 0u
#define GX_USAGE_REUSE 1u

int gfx2_draw_enter(unsigned long mode, GX **out);
int gfx2_draw_attach(unsigned long adapter, GX **out);
int gfx2_draw_borrow_display(GX *owner, GX **out);
int gfx2_draw_screen(GX *g, GXSurface **borrowed);
int gfx2_draw_screen_info(GX *g, int *w, int *h, unsigned long *colors);
typedef struct { unsigned short w, h, bpp, hz; } GFX2_ModeWant;
/* hz == 0 selects the closest rate to 60 Hz on the current connection. */
int gfx2_draw_mode_pick(GX *g, const GFX2_ModeWant *want, GFX2_ModeInfo *out);
int gfx2_draw_mode(GX *g, unsigned long id);
int gfx2_draw_close(GX *g);
int gfx2_draw_create(GX *g, int w, int h, unsigned long fmt, unsigned long usage, GXSurface **out);
int gfx2_draw_free(GXSurface *s);
int gfx2_draw_palette(GX *g, unsigned long first, unsigned long n, const unsigned long *rgb);
int gfx2_draw_fill(GXSurface *d, GXRect r, GXColor c);
int gfx2_draw_line(GXSurface *d, int x, int y, int u, int v, GXColor c);
int gfx2_draw_copy(GXSurface *d, GXRect dr, GXSurface *s, GXRect sr, const GXColor *raw_key);
int gfx2_draw_stretch(GXSurface *d, GXRect dr, GXSurface *s, GXRect sr, int filter);
int gfx2_draw_alpha(GXSurface *d, GXRect dr, GXSurface *s, GXRect sr, unsigned int opacity);
int gfx2_draw_mono(GXSurface *d, GXRect r, const void *bits, unsigned long pitch, GXColor fg, const GXColor *bg);
int gfx2_draw_put(GXSurface *d, GXRect r, const void *pixels, unsigned long pitch);
int gfx2_draw_get(GXSurface *s, GXRect r, void *pixels, unsigned long pitch);
int gfx2_draw_flush(GX *g);
int gfx2_draw_present(GX *g, const GXRect *r);

typedef struct GXRaster GXRaster;
int gfx2_draw_affine(GXSurface *d, int cx, int cy, GXSurface *s, int angle, int scale, GXColor key);
int gfx2_draw_rotated(GXSurface *d, int cx, int cy, GXSurface *s, int angle);
int gfx2_draw_enter_200(GX **out, GXSurface **canvas);
int gfx2_draw_present_200(GX *g, GXSurface *canvas);
int gfx2_draw_raster_open(GX *g, GXRaster **out);
int gfx2_draw_raster_clear(GXRaster *t);
int gfx2_draw_raster_add(GXRaster *t, int line, int index, GXColor rgb);
int gfx2_draw_raster_present(GXRaster *t, GXSurface *src);
int gfx2_draw_raster_close(GXRaster *t);

int gfx2_draw_cursor_image(GX *g, unsigned long head, const GXSurface *image);
int gfx2_draw_cursor_move(GX *g, unsigned long head, int x, int y);
int gfx2_draw_cursor_show(GX *g, unsigned long head, unsigned long show);

#endif
