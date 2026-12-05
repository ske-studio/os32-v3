#include "gx_internal.h"
#include "userland/lib/math/libos32math.h"
#include <stdlib.h>
#include <string.h>

int gfx2_draw_affine(GXSurface *d,int cx,int cy,GXSurface *s,int angle,int scale,GXColor key)
{
    int rc = gx_surface_live(d);
    if (!rc) rc = gx_surface_live(s);
    if (rc) return rc;
    u32 fmt = s->screen ? s->gx->session.transfer_fmt : s->desc.fmt;
    if (!scale || s->gx->owner != d->gx->owner ||
        fmt != (d->screen ? d->gx->session.transfer_fmt : d->desc.fmt)) return OS32_ERR_INVAL;
    struct gfx2_fmt_info info;
    u32 raw;
    rc = gfx2_fmt_info(fmt,&info);
    if (!rc) rc = gx_pack(s,key,&raw);
    if (rc) return rc;
    int w = s->desc.w, h = s->desc.h;
    u32 pitch = w*info.cpp;
    if (!pitch || h > ~0ul/pitch) return OS32_ERR_INVAL;
    GXSurface *band = NULL;
    u8 *src = malloc(h*pitch), *row;
    rc = src ? gx_row_open(d->gx,w,fmt,&band,&row) : OS32_ERR_NOSPC;
    if (!rc) rc = gfx2_draw_get(s,(GXRect){0,0,w,h},src,pitch);
    long long du = 2*icos(angle)/scale, dv = 2*isin(angle)/scale;
    for (int y=0; !rc && y<h; y++) {
        long long dy = (long long)cy+y-h/2;
        if (dy < 0 || dy >= d->desc.h) continue;
        int run = 0;
        for (int x=0; !rc && x<=w; x++) {
            long long dx = (long long)cx+x-w/2;
            long long sx = ((w/2)*256 + (x-w/2)*du - (y-h/2)*dv) >> 8;
            long long sy = ((h/2)*256 + (x-w/2)*dv + (y-h/2)*du) >> 8;
            if (x<w && dx>=0 && dx<d->desc.w && sx>=0 && sx<w && sy>=0 && sy<h) {
                const u8 *pixel = src+(u32)sy*pitch+(u32)sx*info.cpp;
                if (gfx2_px_read(pixel,fmt) != raw) {
                    memcpy(row+run*info.cpp,pixel,info.cpp);
                    run++;
                    continue;
                }
            }
            if (run) rc = gfx2_draw_put(d,(GXRect){dx-run,dy,run,1},row,run*info.cpp);
            run = 0;
        }
    }
    int release = gx_row_close(band);
    if (!rc) rc = release;
    free(src);
    return rc;
}

int gfx2_draw_rotated(GXSurface *d,int cx,int cy,GXSurface *s,int angle)
{
    return gfx2_draw_affine(d,cx,cy,s,angle,256,(GXColor){GX_COLOR_INDEX,0});
}
