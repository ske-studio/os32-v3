#ifndef OS32_GFX2_EXT2D_H
#define OS32_GFX2_EXT2D_H

#include "os32_gfx2.h"
#include "os32_gfx2_draw.h"

typedef struct {
    GFX2_ExtHeader h;
    GFX2_Op op;
    unsigned long planemask;
} GFX2_MaskedRop;

/* gfx2_extended または自動選択で使う。gfx2_draw_extended は INVAL。 */
typedef struct {
    GFX2_ExtHeader h;
    GFX2_Op op;
    unsigned long pal[256]; /* 0x00RRGGBB */
} GFX2_PalBlit;

typedef struct {
    GFX2_ExtHeader h;
    unsigned long dst, src, mask;
    unsigned long rule, src_kind, mask_kind;
    unsigned long solid; /* premultiplied ARGB */
    int dx, dy, sx, sy, mx, my;
    unsigned long w, hgt;
} GFX2_Composite;

#define GFX2_RULE_CLEAR 0u
#define GFX2_RULE_SRC 1u
#define GFX2_RULE_DST 2u
#define GFX2_RULE_OVER 3u
#define GFX2_RULE_OVER_REVERSE 4u
#define GFX2_RULE_IN 5u
#define GFX2_RULE_IN_REVERSE 6u
#define GFX2_RULE_OUT 7u
#define GFX2_RULE_OUT_REVERSE 8u
#define GFX2_RULE_ATOP 9u
#define GFX2_RULE_ATOP_REVERSE 10u
#define GFX2_RULE_XOR 11u
#define GFX2_RULE_ADD 12u
#define GFX2_SRC_SURFACE 0u
#define GFX2_SRC_SOLID 1u
#define GFX2_MASK_NONE 0u
#define GFX2_MASK_A8 1u
#define GFX2_MASK_COMPONENT 2u

int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src,
                       GXSurface *aux, const GFX2_ExtHeader *cmd);

#endif
