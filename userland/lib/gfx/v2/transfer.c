#include "gx_internal.h"
#include "os32_gfx2_ext2d.h"
#include <string.h>

static int coord(int x) { return x >= -32768 && x <= 32767; }

int gx_rect_valid(GXRect r)
{
    return coord(r.x) && coord(r.y) && r.w > 0 && r.w <= 65535 &&
           r.h > 0 && r.h <= 65535;
}

static int valid(GXRect r)
{
    return r.w>0 && r.h>0 && r.x<=0x7fffffff-r.w && r.y<=0x7fffffff-r.h;
}

static int inside(GXSurface *s,GXRect r)
{
    return valid(r) && r.x>=0 && r.y>=0 && r.x+r.w<=s->desc.w && r.y+r.h<=s->desc.h;
}

static int clip(GXSurface *s,GXRect *r)
{
    int right=r->x+r->w, bottom=r->y+r->h;
    if (r->x<0) r->x=0;
    if (r->y<0) r->y=0;
    r->w=(right<s->desc.w ? right : s->desc.w)-r->x;
    r->h=(bottom<s->desc.h ? bottom : s->desc.h)-r->y;
    return r->w>0 && r->h>0;
}

static int wide(GXSurface *d,struct gx_band b)
{
    int rc=gx_sync(d->gx);
    b.dst=d;
    return rc ? rc : gx_draw_band(d->gx,b);
}

int gfx2_draw_fill(GXSurface *d,GXRect r,GXColor c)
{
    int rc = gx_surface_live(d);
    if (rc) return rc;
    if (!valid(r)) return OS32_ERR_INVAL;
    if (!clip(d,&r)) return 0;
    if (!gx_rect_valid(r)) return OS32_ERR_INVAL;
    GFX2_Op op = {.op=GFX2_OP_FILL,.rop=GFX2_ROP_PATCOPY,.dst=d->desc.sid,
                  .dx=r.x,.dy=r.y,.dw=r.w,.dh=r.h};
    rc = gx_pack(d,c,&op.fg.v);
    return rc ? rc : gx_enqueue(d->gx,op,NULL,0);
}

int gfx2_draw_line(GXSurface *d,int x,int y,int u,int v,GXColor c)
{
    int rc = gx_surface_live(d);
    if (rc) return rc;
    GFX2_Op op = {.op=GFX2_OP_LINE,.rop=GFX2_ROP_PATCOPY,.dst=d->desc.sid};
    rc = gx_pack(d,c,&op.fg.v);
    if (rc) return rc;
    if (!coord(x) || !coord(y) || !coord(u) || !coord(v)) {
        long long dx=(long long)u-x, dy=(long long)v-y;
        /* gfx2_px_step needs 2 * major in i32, so max(|dx|, |dy|) <= INT_MAX/2. */
        if (dx>0x3fffffff || dx< -0x3fffffff || dy>0x3fffffff || dy< -0x3fffffff ||
            x==0x7fffffff || y==0x7fffffff || u==0x7fffffff || v==0x7fffffff)
            return OS32_ERR_INVAL;
        return wide(d,(struct gx_band){.op=&op,.dr={x,y,0,0},.x2=u,.y2=v});
    }
    op.dx=x; op.dy=y; op.sx=u; op.sy=v;
    return gx_enqueue(d->gx,op,NULL,0);
}

static int palette_blit(GXSurface *d, const GFX2_Op *op)
{
    static GFX2_PalBlit p;
    GX *g = d->gx;
    u32 fmt = gx_transfer_fmt(d);
    if (op->op == GFX2_OP_ALPHA || op->flags ||
        (fmt != GFX2_FMT_RGB565 && fmt != GFX2_FMT_XRGB8888)) return OS32_ERR_NOSYS;
    int rc = gfx2_draw_flush(g);
    if (rc) return rc;
    p.h = (GFX2_ExtHeader){GFX2_EXT_PAL_BLIT, sizeof(p)};
    p.op = *op;
    p.op.op = GFX2_OP_STRETCH;
    memcpy(p.pal, g->owner->index_rgb, sizeof(p.pal));
    rc = GX_CALL(g, extended, g->a, g->ag, &p.h);
    return rc ? rc : gx_save_fence(g);
}

static int blit(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,GFX2_Op op,const GXColor *key)
{
    int rc = gx_surface_live(d);
    if (!rc) rc = gx_surface_live(s);
    if (rc) return rc;
    if (d->gx->owner != s->gx->owner || !valid(dr) || !inside(s,sr))
        return OS32_ERR_INVAL;
    if (op.op != GFX2_OP_ALPHA) op.rop = GFX2_ROP_SRCCOPY;
    op.dst = d->desc.sid;
    op.src = s->desc.sid;
    if (op.op == GFX2_OP_COPY) {
        GXRect orig=dr;
        if (!clip(d,&dr)) return 0;
        sr.x += dr.x-orig.x;
        sr.y += dr.y-orig.y;
        sr.w=dr.w; sr.h=dr.h;
        if (!gx_rect_valid(dr) || !gx_rect_valid(sr)) return OS32_ERR_INVAL;
    } else if (!gx_rect_valid(dr) || !gx_rect_valid(sr)) {
        return wide(d,(struct gx_band){.op=&op,.src=s,.dr=dr,.sr=sr});
    }
    op.dx = dr.x; op.dy = dr.y; op.dw = dr.w; op.dh = dr.h;
    op.sx = sr.x; op.sy = sr.y; op.sw = sr.w; op.sh = sr.h;
    if (key) {
        op.flags |= GFX2_F_SRCKEY;
        u32 fmt = s->screen ? s->gx->session.transfer_fmt : s->desc.fmt;
        if (fmt == GFX2_FMT_INDEX8 && key->kind == GX_COLOR_INDEX) {
            // A raw COPY key compares stored bytes, including non-palette indices.
            if (key->value > 255) return OS32_ERR_INVAL;
            op.skey.v = key->value;
        } else {
            rc = gx_pack(s,*key,&op.skey.v);
        }
        if (rc) return rc;
        op.skey.x = op.skey.v;
    }
    if (d->gx->owner->index_rgb && gx_transfer_fmt(s) == GFX2_FMT_INDEX8 &&
        gx_transfer_fmt(d) != GFX2_FMT_INDEX8)
    {
        rc = palette_blit(d, &op);
        if (rc != OS32_ERR_NOSYS) return rc;
        return wide(d,(struct gx_band){.op=&op,.src=s,.dr=dr,.sr=sr});
    }
    return gx_enqueue(d->gx,op,NULL,0);
}

int gfx2_draw_copy(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,const GXColor *key)
{
    if (dr.w != sr.w || dr.h != sr.h) return OS32_ERR_INVAL;
    return blit(d,dr,s,sr,(GFX2_Op){.op=GFX2_OP_COPY},key);
}

int gfx2_draw_stretch(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,int filter)
{
    if (filter != 0 && filter != 1) return OS32_ERR_INVAL;
    return blit(d,dr,s,sr,(GFX2_Op){.op=GFX2_OP_STRETCH,.flags=filter ? GFX2_F_FILTER : 0},NULL);
}

int gfx2_draw_alpha(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,unsigned int opacity)
{
    if (opacity > 255) return OS32_ERR_INVAL;
    return blit(d,dr,s,sr,(GFX2_Op){.op=GFX2_OP_ALPHA,.flags=GFX2_F_ALPHA_PIXEL,.fg.x=opacity},NULL);
}

static int transfer(GXSurface *s,GXRect r,const void *pixels,u32 pitch,GFX2_Op op)
{
    int rc = gx_surface_live(s);
    if (rc) return rc;
    if (!pixels || !valid(r)) return OS32_ERR_INVAL;
    struct gfx2_fmt_info fmt;
    rc = gfx2_fmt_info(s->screen ? s->gx->session.transfer_fmt : s->desc.fmt,&fmt);
    if (rc) return rc;
    int mono = op.op == GFX2_OP_MONO, get = op.op == GFX2_OP_READBACK;
    if (!mono && (u32)r.w > ~0ul / fmt.cpp) return OS32_ERR_INVAL;
    u32 row = mono ? ((u32)r.w + 7) / 8 : (u32)r.w * fmt.cpp;
    if (pitch < row || (u32)(r.h - 1) > (~0ul - row) / pitch ||
        (u32)pixels > ~0ul - (pitch * (r.h - 1) + row - 1)) return OS32_ERR_INVAL;
    if (get) {
        if (!inside(s,r)) return OS32_ERR_INVAL;
    } else if (!mono) {
        GXRect orig=r;
        if (!clip(s,&r)) return 0;
        pixels=(const u8 *)pixels + (r.y-orig.y)*pitch + (r.x-orig.x)*fmt.cpp;
        row=r.w*fmt.cpp;
    }
    const u32 limit = sizeof(s->gx->owner->queue->input);
    u32 width = mono ? limit * 8 : limit / fmt.cpp;
    if (!gx_rect_valid(r) || (r.w > (int)width && !coord(r.x + ((r.w-1)/(int)width)*(int)width)) ||
        (pitch > limit / (u32)r.h && !coord(r.y + r.h-1))) {
        if (!mono) return OS32_ERR_INVAL;
        op.dst=s->desc.sid;
        return wide(s,(struct gx_band){.op=&op,.dr=r,.input=pixels,.pitch=pitch});
    }
    if (get && (rc = gx_sync(s->gx))) return rc;
    for (int y = 0; y < r.h;) {
        u32 rows = 1;
        if (pitch == row && row <= limit) {
            rows = limit / row;
            if (rows > (u32)(r.h-y)) rows = r.h-y;
        }
        for (int x = 0; x < r.w;) {
            u32 w = r.w-x;
            if (w > width) w = width;
            u32 bytes = mono ? (w+7)/8 : w*fmt.cpp;
            const u8 *data = (const u8 *)pixels + y*pitch + (mono ? (u32)x/8 : (u32)x*fmt.cpp);
            op.pitch = bytes;
            if (get) {
                op.src=s->desc.sid; op.sx=r.x+x; op.sy=r.y+y; op.sw=w; op.sh=rows;
                op.data=(u32)data;
                rc = gx_enqueue(s->gx,op,NULL,0);
                if (!rc) rc = gx_sync(s->gx);
            } else {
                op.dst=s->desc.sid; op.dx=r.x+x; op.dy=r.y+y; op.dw=w; op.dh=rows;
                rc = gx_enqueue(s->gx,op,data,bytes*rows);
            }
            if (rc) return rc;
            x += w;
        }
        y += rows;
    }
    return 0;
}

int gfx2_draw_put(GXSurface *d,GXRect r,const void *p,u32 pitch)
{
    return transfer(d,r,p,pitch,(GFX2_Op){.op=GFX2_OP_HOSTDATA});
}

int gfx2_draw_get(GXSurface *s,GXRect r,void *p,u32 pitch)
{
    return transfer(s,r,p,pitch,(GFX2_Op){.op=GFX2_OP_READBACK});
}

int gfx2_draw_mono(GXSurface *d,GXRect r,const void *bits,u32 pitch,GXColor fg,const GXColor *bg)
{
    GFX2_Op op = {.op=GFX2_OP_MONO};
    int rc = gx_surface_live(d);
    if (!rc) rc = gx_pack(d,fg,&op.fg.v);
    if (!rc && bg) rc = gx_pack(d,*bg,&op.bg.v);
    if (!bg) op.bg.x = GFX2_CX_TRANSPARENT;
    return rc ? rc : transfer(d,r,bits,pitch,op);
}

int gfx2_draw_copy_sid(GXSurface *d, GXRect dr, u32 sid, GXRect sr)
{
    int rc = gx_surface_live(d);
    if (rc) return rc;
    GXSurface view = {.gx = d->gx};
    rc = GX_CALL(d->gx, surface_desc, sid, &view.desc);
    if (rc) return rc;
    if (view.desc.fmt != d->desc.fmt) return OS32_ERR_INVAL;
    rc = gfx2_draw_copy(d, dr, &view, sr, NULL);
    return rc ? rc : gfx2_draw_flush(d->gx);
}
