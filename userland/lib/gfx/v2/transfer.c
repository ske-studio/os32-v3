#include "gx_internal.h"

static int coord(int x) { return x >= -32768 && x <= 32767; }

int gx_rect_valid(GXRect r)
{
    return coord(r.x) && coord(r.y) && r.w > 0 && r.w <= 65535 &&
           r.h > 0 && r.h <= 65535;
}

int gfx2_draw_fill(GXSurface *d,GXRect r,GXColor c)
{
    int rc = gx_surface_live(d);
    if (rc) return rc;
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
    if (!coord(x) || !coord(y) || !coord(u) || !coord(v)) return OS32_ERR_INVAL;
    GFX2_Op op = {.op=GFX2_OP_LINE,.rop=GFX2_ROP_PATCOPY,.dst=d->desc.sid,
                  .dx=x,.dy=y,.sx=u,.sy=v};
    rc = gx_pack(d,c,&op.fg.v);
    return rc ? rc : gx_enqueue(d->gx,op,NULL,0);
}

static int blit(GXSurface *d,GXRect dr,GXSurface *s,GXRect sr,GFX2_Op op,const GXColor *key)
{
    int rc = gx_surface_live(d);
    if (!rc) rc = gx_surface_live(s);
    if (rc) return rc;
    if (d->gx->owner != s->gx->owner || !gx_rect_valid(dr) || !gx_rect_valid(sr))
        return OS32_ERR_INVAL;
    if (op.op != GFX2_OP_ALPHA) op.rop = GFX2_ROP_SRCCOPY;
    op.dst = d->desc.sid;
    op.src = s->desc.sid;
    op.dx = dr.x; op.dy = dr.y; op.dw = dr.w; op.dh = dr.h;
    op.sx = sr.x; op.sy = sr.y; op.sw = sr.w; op.sh = sr.h;
    if (key) {
        op.flags |= GFX2_F_SRCKEY;
        rc = gx_pack(s,*key,&op.skey.v);
        op.skey.x = op.skey.v;
    }
    return rc ? rc : gx_enqueue(d->gx,op,NULL,0);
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
    if (!pixels || !gx_rect_valid(r)) return OS32_ERR_INVAL;
    struct gfx2_fmt_info fmt;
    rc = gfx2_fmt_info(s->screen ? s->gx->session.transfer_fmt : s->desc.fmt,&fmt);
    if (rc) return rc;
    int mono = op.op == GFX2_OP_MONO, get = op.op == GFX2_OP_READBACK;
    u32 row = mono ? ((u32)r.w + 7) / 8 : (u32)r.w * fmt.cpp;
    if (pitch < row || (u32)(r.h - 1) > (~0ul - row) / pitch ||
        (u32)pixels > ~0ul - (pitch * (r.h - 1) + row - 1)) return OS32_ERR_INVAL;
    const u32 limit = sizeof(s->gx->owner->queue->input);
    u32 width = mono ? limit * 8 : limit / fmt.cpp;
    if ((r.w > (int)width && !coord(r.x + ((r.w-1)/(int)width)*(int)width)) ||
        (pitch > limit / (u32)r.h && !coord(r.y + r.h-1))) return OS32_ERR_INVAL;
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
