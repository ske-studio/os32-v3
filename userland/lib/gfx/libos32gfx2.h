#ifndef LIBOS32GFX2_H
#define LIBOS32GFX2_H
#include <os32/os32_gfx2_draw.h>

typedef struct GXSprite GXSprite;

/* Source pixels are copied. Free the sprite before closing its GX. */
int gfx2_draw_sprite_create(GX *g,GXSurface *src,GXColor key,GXSprite **out);
int gfx2_draw_sprite_free(GXSprite *spr);
int gfx2_draw_sprite_put(GXSurface *d,int x,int y,GXSprite *spr);
/* Save and restore at the same position on the same format surface.
 * As in gfx_save_rect, horizontal bounds include whole groups of 8 pixels. */
int gfx2_draw_sprite_save(GXSurface *d,int x,int y,GXSprite *spr);
int gfx2_draw_sprite_restore(GXSurface *d,int x,int y,GXSprite *spr);

/* KCG clamps scale to 1..4. UTF-8 returns the last line width or a negative error. */
int gfx2_draw_putchar(GXSurface *d,int x,int y,int ch,GXColor c);
int gfx2_draw_kcg_ank(GXSurface *d,int x,int y,unsigned char ch,int scale,GXColor fg,const GXColor *bg);
int gfx2_draw_kcg_kanji(GXSurface *d,int x,int y,unsigned short jis,int scale,GXColor fg,const GXColor *bg);
int gfx2_draw_kcg_utf8(GXSurface *d,int x,int y,const char *utf8,int scale,GXColor fg,const GXColor *bg);

#endif
