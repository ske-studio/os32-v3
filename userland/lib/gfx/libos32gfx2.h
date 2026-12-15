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

#endif
