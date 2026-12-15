#include "gx_internal.h"
#include "../libos32gfx2.h"
#include <stdlib.h>

struct GXSprite {
    GXSurface *image, *bg;
    GXRect bounds, saved;
    GXColor key;
};

int gfx2_draw_sprite_free(GXSprite *spr)
{
    if (!spr) return OS32_ERR_INVAL;
    int rc = spr->bg ? gfx2_draw_free(spr->bg) : 0;
    if (rc) return rc;
    spr->bg = NULL;
    if (spr->image && (rc = gfx2_draw_free(spr->image))) return rc;
    gx_release(spr);
    return 0;
}

int gfx2_draw_sprite_create(GX *g,GXSurface *src,GXColor key,GXSprite **out)
{
    int rc = gx_surface_live(src);
    if (rc) return rc;
    if (!out || !g || src->gx->owner != g->owner) return OS32_ERR_INVAL;
    int w = src->desc.w, h = src->desc.h;
    u32 fmt = src->screen ? src->gx->session.transfer_fmt : src->desc.fmt;
    GXSprite *spr = gx_alloc_zero(sizeof(*spr));
    if (!spr) return OS32_ERR_NOSPC;
    spr->bounds = (GXRect){0,0,w,h};
    spr->key = key;
    rc = gfx2_draw_create(g,w,h,fmt,GX_USAGE_CPU,&spr->image);
    if (!rc) rc = gfx2_draw_create(g,(w+14)&~7,h,fmt,GX_USAGE_CPU,&spr->bg);
    if (!rc) rc = gfx2_draw_copy(spr->image,spr->bounds,src,spr->bounds,NULL);
    if (rc) { gfx2_draw_sprite_free(spr); return rc; }
    *out = spr;
    return 0;
}

int gfx2_draw_sprite_put(GXSurface *d,int x,int y,GXSprite *spr)
{
    if (!spr) return OS32_ERR_INVAL;
    GXRect r = {x,y,spr->bounds.w,spr->bounds.h};
    return gfx2_draw_copy(d,r,spr->image,spr->bounds,&spr->key);
}

int gfx2_draw_sprite_save(GXSurface *d,int x,int y,GXSprite *spr)
{
    int rc = gx_surface_live(d);
    if (rc) return rc;
    if (!spr || d->gx->owner != spr->bg->gx->owner ||
        (d->screen ? d->gx->session.transfer_fmt : d->desc.fmt) != spr->bg->desc.fmt)
        return OS32_ERR_INVAL;
    int w = spr->bounds.w, h = spr->bounds.h;
    spr->saved = (GXRect){0};
    if (x <= -w || y <= -h || x >= (int)d->desc.w || y >= (int)d->desc.h) return 0;
    int right = (x+w+7)&~7, bottom = y+h;
    x = x < 0 ? 0 : x&~7;
    if (y < 0) y = 0;
    if (right > (int)d->desc.w) right = d->desc.w;
    if (bottom > (int)d->desc.h) bottom = d->desc.h;
    GXRect r = {x,y,right-x,bottom-y};
    GXRect bg = {0,0,r.w,r.h};
    struct gfx2_fmt_info info;
    rc = gfx2_fmt_info(spr->bg->desc.fmt,&info);
    if (rc) return rc;
    /* READBACK needs writable USER memory outside the GFX2 lock mapping. */
    u32 pitch = r.w*info.cpp;
    void *pixels = malloc(pitch*r.h);
    if (!pixels) return OS32_ERR_NOSPC;
    rc = gfx2_draw_get(d,r,pixels,pitch);
    if (!rc) rc = gfx2_draw_put(spr->bg,bg,pixels,pitch);
    free(pixels);
    if (!rc) spr->saved = bg;
    return rc;
}

int gfx2_draw_sprite_restore(GXSurface *d,int x,int y,GXSprite *spr)
{
    if (!spr) return OS32_ERR_INVAL;
    if (!spr->saved.w) return gx_surface_live(d);
    GXRect r = {x < 0 ? 0 : x&~7,y < 0 ? 0 : y,spr->saved.w,spr->saved.h};
    return gfx2_draw_copy(d,r,spr->bg,spr->saved,NULL);
}
