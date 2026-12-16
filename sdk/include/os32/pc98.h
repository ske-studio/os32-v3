#ifndef OS32_PC98_H
#define OS32_PC98_H
#include "os32_gfx2_draw.h"
#include "pc98_display_abi.h"

/* Borrowed until end or owner close. B/R/G/I planes, 80 bytes per row, MSB first. */
typedef struct { unsigned char *pixels; u32 width, height; } PC98View;
int pc98_begin(GX *g, PC98View *out);
int pc98_present(GX *g, const PC98Rect *rects, u32 count);
int pc98_scroll(GX *g, int delta);
int pc98_raster(GX *g, const PC98Row *rows, u32 count);
int pc98_end(GX *g);
#endif
