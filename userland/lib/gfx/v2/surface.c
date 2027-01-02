#include "lib/gfx2_pixel.h"
#include "gx_internal.h"
#include <stdlib.h>

int gx_surface_live(GXSurface *s)
{
    if (!s) return OS32_ERR_INVAL;
    int rc = gx_live(s->gx);
    if (!rc && s->screen && s != s->gx->screen) rc = OS32_ERR_STALE;
    if (!rc && gx_screen_busy(s)) return OS32_ERR_BUSY;
    return rc;
}

int gx_bound_identity(GXSurface *s,u32 *a,u32 *ag,u32 *sid,u32 *sg)
{
    int rc = gx_surface_live(s);
    if (rc) return rc;
    if (!a || !ag || !sid || !sg) return OS32_ERR_INVAL;
    *a = s->gx->a;
    *ag = s->gx->ag;
    *sid = s->desc.sid;
    *sg = s->desc.gen;
    return 0;
}

int gfx2_draw_ident(GX *g, GXSurface *s, unsigned long *a, unsigned long *ag, unsigned long *sid, unsigned long *sgen)
{
    if (!g || !a || !ag || !sid || !sgen) return OS32_ERR_INVAL;
    if (s) {
        if (s->gx->owner != g->owner) return OS32_ERR_INVAL;
        return gx_bound_identity(s,a,ag,sid,sgen);
    }
    int rc = gx_live(g);
    if (rc) return rc;
    *a = g->a;
    *ag = g->ag;
    *sid = *sgen = 0;
    return 0;
}

int gfx2_draw_create(GX *g,int w,int h,u32 fmt,u32 usage,GXSurface **out)
{
    int rc = gx_live(g);
    if (rc) return rc;
    if (!out || w <= 0 || h <= 0 || w > 65535 || h > 65535 ||
        !fmt || fmt > GFX2_FMT_UYVY || usage > GX_USAGE_SCANOUT) return OS32_ERR_INVAL;
    if (usage == GX_USAGE_SCANOUT) {
        GXSurface *screen = g->owner->screen;
        if (!screen || screen->desc.w != w || screen->desc.h != h || screen->desc.fmt != fmt)
            return OS32_ERR_INVAL;
    }
    GXSurface *s = gx_alloc_zero(sizeof(*s));
    if (!s) return OS32_ERR_NOSPC;
    u32 sid;
    if (usage == GX_USAGE_SCANOUT)
        rc = GX_CALL(g, surface_create, g->a,w,h,fmt,GFX2_POOL_VRAM,
                     GFX2_USE_RENDER2D | GFX2_USE_SCANOUT,&sid);
    else if (usage == GX_USAGE_REUSE) {
        rc = GX_CALL(g, surface_create, g->a,w,h,fmt,GFX2_POOL_VRAM,GFX2_USE_RENDER2D,&sid);
        if (!rc) {
            u32 how;
            struct gfx2_fmt_info info;
            gfx2_fmt_info(fmt, &info);
            u32 width = sizeof(g->owner->queue->input) / info.cpp;
            if (width > (u32)w) width = w;
            u8 *pixel = gx_alloc_zero(width * info.cpp);
            if (!pixel) rc = OS32_ERR_NOSPC;
            GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=sid,.dw=1,.dh=1,.data=(u32)pixel,.pitch=info.cpp};
            GFX2_Op get = {.op=GFX2_OP_READBACK,.src=sid,.sw=1,.sh=1,.data=(u32)pixel,.pitch=info.cpp};
            for (int i = 0; !rc && i < 2; ++i) {
                rc = GX_CALL(g, check_actual, g->a,g->ag,&put,&how);
                if (!rc && !how) rc = OS32_ERR_NOSYS;
                if (!rc) rc = GX_CALL(g, check_actual, g->a,g->ag,&get,&how);
                if (!rc && !how) rc = OS32_ERR_NOSYS;
                put.dw = get.sw = width;
                put.pitch = get.pitch = width * info.cpp;
            }
            gx_release(pixel);
            if (rc) GX_CALL(g, surface_free, sid);
        }
    }
    if (usage == GX_USAGE_CPU || (usage == GX_USAGE_REUSE && (rc == OS32_ERR_NOSYS || rc == OS32_ERR_NOSPC)))
        rc = GX_CALL(g, surface_create, g->a,w,h,fmt,GFX2_POOL_SYSMEM,GFX2_USE_RENDER2D,&sid);
    if (!rc) {
        rc = GX_CALL(g, surface_desc, sid, &s->desc);
        if (rc) GX_CALL(g, surface_free, sid);
    }
    if (rc) { gx_release(s); return rc; }
    s->screen = s->locked = 0;
    s->gx = g;
    s->next = g->surfaces;
    g->surfaces = s;
    *out = s;
    return 0;
}

int gfx2_draw_free(GXSurface *s)
{
    int rc = gx_surface_live(s);
    if (rc) return rc;
    if (s->screen || s == s->gx->second) return OS32_ERR_INVAL;
    GX *g = s->gx;
    rc = gx_sync(g);
    if (!rc) rc = GX_CALL(g, surface_free, s->desc.sid);
    if (rc) return rc;
    GXSurface **p = &g->surfaces;
    while (*p != s) p = &(*p)->next;
    *p = s->next;
    gx_release(s);
    return 0;
}

static u32 default_color(u32 i)
{
    return gfx2_px_default_color(i);
}

int gx_palette_read(GX *g, u32 *rgb, u32 *count)
{
    int n = GX_CALL(g, palette_get, g->a, 0, 0, NULL);
    if (n < 0) return n;
    if (!n) {
        for (u32 i = 0; i < 256; i++) rgb[i] = default_color(i);
        *count = 256;
        return 0;
    }
    if (n != 16 && n != 256) return OS32_ERR_INVAL;
    *count = n;
    return GX_CALL(g, palette_get, g->a, 0, n, rgb);
}

int gx_index_colors(GX *g, u32 first, u32 n, const u32 *rgb)
{
    if (first > 256 || n > 256 - first || (n && !rgb)) return OS32_ERR_INVAL;
    int rc = gx_sync(g);
    if (rc || !n) return rc;
    // A shlib borrower shares the caller's colors. Installing GUI defaults
    // there would overwrite the application's palette.
    GX *owner = g->owner;
    if (!owner->index_rgb) {
        owner->index_rgb = gx_alloc_zero(256 * sizeof(u32));
        if (!owner->index_rgb) return OS32_ERR_NOSPC;
        for (u32 i = 0; i < 256; i++) owner->index_rgb[i] = default_color(i);
    }
    for (u32 i = 0; i < n; i++) owner->index_rgb[first+i] = rgb[i];
    return 0;
}

int gx_index_palette(GX *g, u32 dst_fmt, u32 *rgb, u32 *n)
{
    if (dst_fmt == GFX2_FMT_INDEX8) return gx_palette_read(g,rgb,n);
    const u32 *table = g->owner->index_rgb;
    for (u32 i = 0; i < 256; i++) rgb[i] = table ? table[i] : default_color(i);
    *n = 256;
    return 0;
}

int gx_pack(GXSurface *s,GXColor c,u32 *out)
{
    u32 fmt = gx_transfer_fmt(s);
    if (fmt != GFX2_FMT_INDEX8) {
        if (c.kind == GX_COLOR_INDEX && c.value < 256) {
            const u32 *table = s->gx->owner->index_rgb;
            u32 rgb = table ? table[c.value] : default_color(c.value);
            c = (GXColor){GX_COLOR_ARGB, rgb | 0xff000000u};
        }
        return gx_pack_n(fmt,c,NULL,0,out);
    }
    u32 rgb[256], n;
    int rc = gx_palette_read(s->gx,rgb,&n);
    return rc ? rc : gx_pack_n(fmt,c,rgb,n,out);
}

int gfx2_draw_palette(GX *g,u32 first,u32 n,const u32 *rgb)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    int rc = gx_live(g);
    if (rc) return rc;
    if (g->kind == GX_ATTACH || (n && !rgb)) return OS32_ERR_INVAL;
    rc = gx_sync(g);
    if (rc) return rc;
    rc = GX_CALL(g, palette, g->a, first, n, rgb);
    if (g->owner->session.transfer_fmt != GFX2_FMT_INDEX8 && (!rc || rc == OS32_ERR_NOSYS))
        return gx_index_colors(g,first,n,rgb);
    return rc;
}

int gfx2_draw_present(GX *g,const GXRect *r)
{
    if (gx_exclusive(g)) return OS32_ERR_BUSY;
    GXSurface *s;
    int rc = gfx2_draw_screen(g,&s);
    if (rc) return rc;
    GXRect area = r ? *r : (GXRect){0,0,s->desc.w,s->desc.h};
    if (!gx_rect_valid(area)) return OS32_ERR_INVAL;
    rc = gfx2_draw_flush(g); /* the kernel waits only where the device cannot order the copy */
    return rc ? rc : GX_CALL(g,present_draw,g->a,g->owner->head.head,area.x,area.y,area.w,area.h);
}

int gx_row_open(GX *g,int w,u32 fmt,GXSurface **surface,u8 **pixels)
{
    GXSurface *s;
    void *address;
    u32 pitch;
    int rc = gx_sync(g);
    if (!rc) rc = gfx2_draw_create(g,w,1,fmt,GX_USAGE_CPU,&s);
    if (rc) return rc;
    rc = GX_CALL(g,lock,s->desc.sid,GFX2_LOCK_DISCARD,&address,&pitch);
    if (rc) {
        gfx2_draw_free(s);
        return rc;
    }
    s->locked = 1;
    *surface = s;
    *pixels = address;
    return 0;
}

int gx_row_close(GXSurface *s)
{
    if (!s) return 0;
    int rc = GX_CALL(s->gx,unlock,s->desc.sid);
    if (rc) return rc;
    s->locked = 0;
    return gfx2_draw_free(s);
}
