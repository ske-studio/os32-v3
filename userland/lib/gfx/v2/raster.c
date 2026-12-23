#include "gx_internal.h"
#include <stdlib.h>
#include <string.h>

struct GXRaster {
    GXSurface *screen;
    int count;
    struct { int line, index; u32 rgb; } entries[GFX_RASTER_MAX_ENTRIES];
    u8 *saved;
};

int gfx2_draw_raster_open(GX *g,GXRaster **out)
{
    GXSurface *s;
    int rc = gfx2_draw_screen(g,&s);
    if (rc) return rc;
    if (!out || g->kind != GX_OWNER) return OS32_ERR_INVAL;
    GXRaster *t = calloc(1,sizeof(*t));
    if (!t) return OS32_ERR_NOSPC;
    t->screen = s;
    *out = t;
    return 0;
}

int gfx2_draw_raster_clear(GXRaster *t)
{
    int rc = t ? gx_surface_live(t->screen) : OS32_ERR_INVAL;
    if (!rc) t->count = 0;
    return rc;
}

int gfx2_draw_raster_add(GXRaster *t,int line,int index,GXColor rgb)
{
    int rc = t ? gx_surface_live(t->screen) : OS32_ERR_INVAL;
    if (rc) return rc;
    if (line < 0 || line >= t->screen->desc.h || index < 0 || index >= 256 ||
        rgb.kind != GX_COLOR_ARGB || (t->count && line<t->entries[t->count-1].line))
        return OS32_ERR_INVAL;
    if (t->count == GFX_RASTER_MAX_ENTRIES) return OS32_ERR_NOSPC;
    t->entries[t->count++] = (typeof(t->entries[0])){line,index,rgb.value};
    return 0;
}

int gfx2_draw_raster_present(GXRaster *t,GXSurface *src)
{
    int rc = t ? gx_surface_live(t->screen) : OS32_ERR_INVAL;
    if (rc) return rc;
    GXSurface *d = t->screen;
    GX *g = d->gx;
    u32 w = d->desc.w, h = d->desc.h, fmt = g->session.transfer_fmt;
    if (src) {
        rc = gx_surface_live(src);
        if (rc) return rc;
        if (src->gx->owner != g || src->desc.fmt != GFX2_FMT_INDEX8 ||
            src->desc.w != w || src->desc.h != h) return OS32_ERR_INVAL;
    } else if (!t->saved) return OS32_ERR_INVAL;
    struct gfx2_fmt_info info;
    u32 palette[256], logical[256], n, mapped[256];
    rc = gfx2_fmt_info(fmt,&info);
    if (!rc) rc = gx_index_palette(g,fmt,palette,&n);
    if (rc) return rc;
    memcpy(logical,palette,n*sizeof(*palette));
    for (int i=0; i<t->count; i++)
        if ((u32)t->entries[i].index>=n) return OS32_ERR_INVAL;
    u8 *pixels = src ? malloc(w*h) : t->saved;
    GXSurface *band = NULL;
    u8 *row;
    rc = pixels ? gx_row_open(g,w,fmt,&band,&row) : OS32_ERR_NOSPC;
    if (!rc && src) rc = gfx2_draw_get(src,(GXRect){0,0,w,h},pixels,w);
    if (!rc)
        for (u32 i=0; i<w*h; i++) if (pixels[i]>=n) { rc=OS32_ERR_INVAL; break; }
    int entry = 0;
    for (u32 y=0; !rc && y<h; y++) {
        int changed = !y;
        while (entry<t->count && (u32)t->entries[entry].line == y) {
            logical[t->entries[entry].index] = t->entries[entry].rgb;
            entry++;
            changed = 1;
        }
        if (changed)
            for (u32 i=0; !rc && i<n; i++)
                rc = gx_pack_n(fmt,(GXColor){GX_COLOR_ARGB,logical[i]|0xff000000u},palette,n,&mapped[i]);
        if (rc) break;
        for (u32 x=0; x<w; x++) gfx2_px_write(row+x*info.cpp,fmt,mapped[pixels[y*w+x]]);
        rc = gfx2_draw_put(d,(GXRect){0,y,w,1},row,w*info.cpp);
    }
    int release = gx_row_close(band);
    if (!rc) rc = release;
    if (!rc) rc = gfx2_draw_present(g,NULL);
    if (src && !rc) { free(t->saved); t->saved = pixels; }
    if (src && rc) free(pixels);
    return rc;
}

int gfx2_draw_raster_close(GXRaster *t)
{
    if (!t) return OS32_ERR_INVAL;
    free(t->saved);
    free(t);
    return 0;
}
