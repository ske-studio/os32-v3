#include "gx_internal.h"
#include <stdlib.h>
#include <string.h>

int gfx2_draw_enter_200(GX **out,GXSurface **canvas)
{
    if (!out || !canvas) return OS32_ERR_INVAL;
    GX *g;
    int rc = gfx2_draw_enter(0,&g);
    if (rc) return rc;
    int found = g->head.w == 640 && g->head.h == 200;
    for (u32 fmt=0; !rc && !found && fmt<32; fmt++) {
        if (!(g->head.fmt_scanout & (1ul<<fmt))) continue;
        int n = GX_CALL(g,mode_count,g->a,g->head.head,fmt);
        if (n < 0) rc = n;
        for (int i=0; !rc && !found && i<n; i++) {
            GFX2_ModeInfo m;
            rc = GX_CALL(g,mode_get,g->a,g->head.head,fmt,i,&m);
            if (!rc && m.w == 640 && m.h == 200) {
                found = 1;
                rc = gfx2_draw_mode(g,m.id);
            }
        }
    }
    if (!rc) rc = gfx2_draw_create(g,640,200,g->session.transfer_fmt,GX_USAGE_CPU,canvas);
    if (rc) gfx2_draw_close(g);
    else *out = g;
    return rc;
}

int gfx2_draw_present_200(GX *g,GXSurface *canvas)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    GXSurface *d;
    int rc = gx_surface_live(canvas);
    if (!rc) rc = gfx2_draw_screen(g,&d);
    if (rc) return rc;
    if (canvas->gx->owner != g->owner || canvas->desc.w != 640 || canvas->desc.h != 200 ||
        canvas->desc.fmt != g->owner->session.transfer_fmt) return OS32_ERR_INVAL;
    struct gfx2_fmt_info info;
    rc = gfx2_fmt_info(canvas->desc.fmt,&info);
    if (rc) return rc;
    GXSurface *band = NULL;
    u8 *src = malloc(640*info.cpp), *row;
    rc = src ? gx_row_open(g,d->desc.w,canvas->desc.fmt,&band,&row) : OS32_ERR_NOSPC;
    int prev = -1;
    for (int y=0; !rc && y<d->desc.h; y++) {
        int sy = y*200/d->desc.h;
        if (sy != prev) {
            rc = gfx2_draw_get(canvas,(GXRect){0,sy,640,1},src,640*info.cpp);
            if (rc) break;
            if (d->desc.w == 640) memcpy(row,src,640*info.cpp);
            else for (int x=0; x<d->desc.w; x++)
                memcpy(row+x*info.cpp,src+(x*640/d->desc.w)*info.cpp,info.cpp);
            prev = sy;
        }
        rc = gfx2_draw_put(d,(GXRect){0,y,d->desc.w,1},row,d->desc.w*info.cpp);
    }
    free(src);
    int release = gx_row_close(band);
    if (!rc) rc = release;
    return rc ? rc : gfx2_draw_present(g,NULL);
}
