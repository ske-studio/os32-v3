/* Synchronous SDK fallback for independent queue operations (detail 3 §2.3). */
#include "gx_internal.h"
#include "lib/gfx2_pixel.h"
#include <stdlib.h>
#include <string.h>
#include <stdbool.h>

struct grid {
    GXRect area, full;
    int w, h;
    bool dense, old, reverse, convert;
    u32 sc, dc, src_bytes, dst_bytes;
    u8 *src, *dst, *saved;
};

static int smaller(int a, int b) { return a < b ? a : b; }
static int larger(int a, int b) { return a > b ? a : b; }

/* Split off the integral part before shifting to avoid a 64-bit division. */
static u32 position(u32 i, u32 src, u32 dst, bool filter)
{
    u32 n = i * src, rem = 2 * (n % dst) + src;
    u32 v = ((n / dst + rem / (2 * dst)) << 16) +
            ((rem % (2 * dst)) << 15) / dst;
    return filter ? (v < 32768 ? 0 : v - 32768) : v;
}

static GXRect samples(const struct gx_band *b, GXRect r)
{
    bool filter = b->op->flags & GFX2_F_FILTER;
    GXRect s = b->sr, d = b->dr;
    int x = r.x - d.x, y = r.y - d.y;
    int l = position(x,s.w,d.w,filter) >> 16;
    int t = position(y,s.h,d.h,filter) >> 16;
    int u = position(x+r.w-1,s.w,d.w,filter) >> 16;
    int v = position(y+r.h-1,s.h,d.h,filter) >> 16;
    return (GXRect){s.x+l,s.y+t,smaller(u+1+filter,s.w)-l,smaller(v+1+filter,s.h)-t};
}

static bool next(const struct grid *p, u32 *index, GXRect *r)
{
    GXRect a = p->area;
    u32 cols = (a.w+p->w-1)/p->w, total = cols*((a.h+p->h-1)/p->h);
    if (*index == total) return false;
    u32 i = p->reverse ? total-1-*index : *index;
    ++*index;
    int x = i%cols*p->w, y = i/cols*p->h;
    *r = (GXRect){a.x+x,a.y+y,smaller(p->w,a.w-x),smaller(p->h,a.h-y)};
    return true;
}

static void shape(const struct gx_band *b, struct grid *p)
{
    const u32 limit = sizeof(((struct gx_queue *)0)->input);
    p->w = p->area.w;
    p->h = p->dense ? p->area.h : 1;
    for (;;) {
        GXRect r;
        u32 i = 0;
        bool fits = true;
        p->src_bytes = p->dst_bytes = 0;
        while (next(p,&i,&r)) {
            if (r.h > (int)(limit / (r.w*p->dc))) { fits = false; break; }
            p->dst_bytes = larger(p->dst_bytes,r.w*r.h*p->dc);
            if (b->src) {
                GXRect s = samples(b,r);
                if (s.h > (int)(limit / (s.w*p->sc))) { fits = false; break; }
                p->src_bytes = larger(p->src_bytes,s.w*s.h*p->sc);
            }
        }
        if (fits) return;
        if (p->h > 1) p->h /= 2;
        else p->w /= 2;
    }
}

/* As in HAL check_grid, five spans on the split axis and up to two
 * on the other. Keep source, old destination and output separate. */
struct shapes { u32 key[10], count; };

static int edge(GX *g, u32 sid, GXRect r, u32 cpp, u8 *data, bool put, struct shapes *check)
{
    if (!gx_rect_valid(r)) return OS32_ERR_NOSYS;
    if (check) {
        u32 k = ((u32)r.w << 16) | r.h;
        for (u32 i=0; i<check->count; ++i) if (check->key[i] == k) return 0;
        check->key[check->count++] = k;
    }
    GFX2_Op op = {.data=(u32)data,.pitch=r.w*cpp};
    if (put) {
        op.op=GFX2_OP_HOSTDATA; op.dst=sid;
        op.dx=r.x; op.dy=r.y; op.dw=r.w; op.dh=r.h;
    } else {
        op.op=GFX2_OP_READBACK; op.src=sid;
        op.sx=r.x; op.sy=r.y; op.sw=r.w; op.sh=r.h;
    }
    if (check) {
        u32 how;
        int rc = GX_CALL(g,check_actual,g->a,g->ag,&op,&how);
        if (rc) return rc;
        return how ? 0 : OS32_ERR_NOSYS;
    }
    u32 done=0, f=0;
    int rc = GX_CALL(g,submit,g->a,&op,1,g->ag,&done,&f);
    if (f) {
        g->owner->queue->fence = f;
        if (!rc) rc = GX_CALL(g,fence_wait,g->a,f,1000);
        if (!rc) g->owner->queue->fence = 0;
    }
    return rc;
}

static int preflight(GX *g, const struct gx_band *b, struct grid *p)
{
    struct shapes src={0}, old={0}, put={0};
    GXRect r;
    u32 i=0;
    while (next(p,&i,&r)) {
        int rc=0;
        if (b->src) rc=edge(g,b->op->src,samples(b,r),p->sc,p->src,false,&src);
        if (!rc && p->old) rc=edge(g,b->op->dst,r,p->dc,p->dst,false,&old);
        if (rc) return rc;
        if (!gx_rect_valid(r)) return OS32_ERR_NOSYS;
        if (!p->dense) {
            /* Any surviving run can start at the last pixel. */
            if (r.x+r.w-1 > 32767) return OS32_ERR_NOSYS;
            if (i != 1) continue;
            if (r.w > 1) {
                GXRect one={r.x,r.y,1,1};
                rc=edge(g,b->op->dst,one,p->dc,p->dst,true,&put);
                if (rc) return rc;
            }
        }
        rc=edge(g,b->op->dst,r,p->dc,p->dst,true,&put);
        if (rc) return rc;
    }
    return 0;
}

static u8 *at(u8 *data, GXRect r, int x, int y, u32 cpp)
{
    return data + (((u32)(y-r.y)*r.w + (x-r.x))*cpp);
}

static u32 blend(u32 a, u32 b, u32 weight)
{
    u32 result=0;
    for (int k=0; k<32; k+=8) {
        u32 x=(a>>k)&255, y=(b>>k)&255;
        result |= ((x*(256-weight)+y*weight+128)>>8)<<k;
    }
    return result;
}

static u32 over(u32 s, u32 d, u32 opacity)
{
    u32 inv=255-gfx2_div255((s>>24)*opacity), result=0;
    for (int k=0; k<32; k+=8) {
        u32 c=gfx2_div255(((s>>k)&255)*opacity)+gfx2_div255(((d>>k)&255)*inv);
        result |= (u32)smaller(c,255)<<k;
    }
    return result;
}

static u32 color(const struct gx_band *b, const struct grid *p, GXRect s, int x, int y)
{
    u32 fmt=b->desc[0].fmt;
    return gfx2_to_argb(fmt,gfx2_px_read(at(p->src,s,x,y,p->sc),fmt),b->palette);
}

/* Return false for a hole. The SDK queues PATCOPY fills and lines,
 * SRCCOPY blits, and per-pixel source-over. */
static bool pixel(const struct gx_band *b, const struct grid *p, GXRect s, int i, int j, u8 *d)
{
    const GFX2_Op *o=b->op;
    u32 sf=b->desc[0].fmt, df=b->desc[2].fmt, value=o->fg.v;
    if (o->op==GFX2_OP_MONO) {
        if (!(b->input[j*b->pitch+i/8] & (128>>(i%8)))) {
            if (o->bg.x & GFX2_CX_TRANSPARENT) return false;
            value=o->bg.v;
        }
    } else if (o->op==GFX2_OP_HOSTDATA) {
        value=gfx2_px_read(b->input+j*b->pitch+i*p->dc,df);
    } else if (b->src) {
        bool filter=o->flags & GFX2_F_FILTER;
        u32 fx=position(i,b->sr.w,b->dr.w,filter), fy=position(j,b->sr.h,b->dr.h,filter);
        int x=b->sr.x+(fx>>16), y=b->sr.y+(fy>>16);
        value=gfx2_px_read(at(p->src,s,x,y,p->sc),sf);
        if ((o->flags & GFX2_F_SRCKEY) && value>=o->skey.v && value<=o->skey.x) return false;
        if (filter || p->convert || o->op==GFX2_OP_ALPHA) {
            u32 c=gfx2_to_argb(sf,value,b->palette);
            if (filter) {
                int u=smaller(x+1,b->sr.x+b->sr.w-1), v=smaller(y+1,b->sr.y+b->sr.h-1);
                u32 w=(fx>>8)&255;
                c=blend(blend(c,color(b,p,s,u,y),w),
                        blend(color(b,p,s,x,v),color(b,p,s,u,v),w),(fy>>8)&255);
            } else if (o->op==GFX2_OP_ALPHA) {
                c=over(c,gfx2_to_argb(df,gfx2_px_read(d,df),b->palette),o->fg.x);
            }
            if (df==GFX2_FMT_INDEX8) value=gfx2_px_quantize(c,b->palette,b->colors);
            else gfx2_from_argb(df,c,&value);
        }
    }
    gfx2_px_write(d,df,value);
    return true;
}

static int line(GX *g, const struct gx_band *b, struct grid *p, GXRect r)
{
    int x=b->dr.x, y=b->dr.y, sx=x<b->x2?1:-1, sy=y<b->y2?1:-1;
    int dx=(b->x2-x)*sx, dy=(b->y2-y)*sy;
    int major=larger(dx,dy), minor=smaller(dx,dy), e=2*minor-major;
    int left=r.x+r.w, count=0;
    for (int n=0; n<major; ++n) {
        if (y==r.y && x>=r.x && x<r.x+r.w) {
            left=smaller(left,x);
            gfx2_px_write(p->dst+count*p->dc,b->desc[2].fmt,b->op->fg.v);
            ++count;
        }
        if (e>0) {
            if (dx>=dy) y+=sy; else x+=sx;
            e-=2*major;
        }
        if (dx>=dy) x+=sx; else y+=sy;
        e+=2*minor;
    }
    return count ? edge(g,b->op->dst,(GXRect){left,r.y,count,1},p->dc,p->dst,true,NULL) : 0;
}

static int render(GX *g, const struct gx_band *b, struct grid *p, GXRect r, GXRect s)
{
    if (b->op->op==GFX2_OP_LINE) return line(g,b,p,r);
    if (p->old) {
        int rc=edge(g,b->op->dst,r,p->dc,p->dst,false,NULL);
        if (rc) return rc;
    }
    for (int y=r.y; y<r.y+r.h; ++y) {
        int start=r.x;
        for (int x=r.x; x<r.x+r.w; ++x) {
            bool write=pixel(b,p,s,x-b->dr.x,y-b->dr.y,at(p->dst,r,x,y,p->dc));
            if (p->dense || (write && x+1<r.x+r.w)) continue;
            int width=x+write-start;
            if (width) {
                int rc=edge(g,b->op->dst,(GXRect){start,y,width,1},p->dc,
                            at(p->dst,r,start,y,p->dc),true,NULL);
                if (rc) return rc;
            }
            start=x+1;
        }
    }
    return p->dense ? edge(g,b->op->dst,r,p->dc,p->dst,true,NULL) : 0;
}

/* When backing cannot be distinguished, gather all dependencies before
 * writing. Each GET still uses exactly the rectangle and pitch checked. */
static int walk(GX *g, const struct gx_band *b, struct grid *p, bool save)
{
    GXRect r, s={0};
    u32 i=0;
    while (next(p,&i,&r)) {
        if (b->src) {
            s=samples(b,r);
            if (save || !p->saved) {
                int rc=edge(g,b->op->src,s,p->sc,p->src,false,NULL);
                if (rc) return rc;
            }
            if (p->saved) {
                for (int y=s.y; y<s.y+s.h; ++y) {
                    u8 *a=at(p->saved,p->full,s.x,y,p->sc), *t=at(p->src,s,s.x,y,p->sc);
                    if (save) memcpy(a,t,s.w*p->sc);
                    else memcpy(t,a,s.w*p->sc);
                }
            }
        }
        if (!save) {
            int rc=render(g,b,p,r,s);
            if (rc) return rc;
        }
    }
    return 0;
}

int gx_run_band(GX *g, const struct gx_band *b)
{
    const GFX2_Op *o=b->op;
    struct gfx2_fmt_info fmt;
    struct grid p={0};
    if (b->src) {
        if (gfx2_fmt_info(b->desc[0].fmt,&fmt)) return OS32_ERR_INVAL;
        p.sc=fmt.cpp;
    }
    if (o->op==GFX2_OP_READBACK) {
        /* transfer already split the output into tightly packed fragments. */
        struct shapes get={0};
        int rc=edge(g,o->src,b->sr,p.sc,b->output,false,&get);
        return rc ? rc : edge(g,o->src,b->sr,p.sc,b->output,false,NULL);
    }
    if (gfx2_fmt_info(b->desc[2].fmt,&fmt)) return OS32_ERR_INVAL;
    p.dc=fmt.cpp;
    GXRect d=b->dr, c=b->clip;
    if (o->op==GFX2_OP_LINE) {
        if (d.x==b->x2 && d.y==b->y2) return 0;
        int x=smaller(d.x,b->x2), y=smaller(d.y,b->y2);
        d=(GXRect){x,y,larger(d.x,b->x2)-x+1,larger(d.y,b->y2)-y+1};
    }
    int l=larger(c.x,d.x), t=larger(c.y,d.y);
    p.area=(GXRect){l,t,smaller(c.x+c.w,d.x+d.w)-l,smaller(c.y+c.h,d.y+d.h)-t};
    if (p.area.w<=0 || p.area.h<=0) return 0;
    /* PLANAR4 transfers bytes like INDEX8 but has only 16 indices. */
    p.convert=b->src && (b->desc[0].fmt!=b->desc[2].fmt || b->src->desc.fmt!=b->dst->desc.fmt);
    p.old=o->op==GFX2_OP_ALPHA;
    p.dense=!p.old && o->op!=GFX2_OP_LINE && !(o->flags&GFX2_F_SRCKEY) &&
            !(o->op==GFX2_OP_MONO && (o->bg.x&GFX2_CX_TRANSPARENT));
    shape(b,&p);
    unsigned long long bytes=0;
    if (b->src) {
        GXRect s=p.full=samples(b,p.area);
        if (o->src==o->dst && o->op==GFX2_OP_COPY)
            p.reverse=t>s.y || (t==s.y && l>s.x);
        else if (o->src!=o->dst || (l<s.x+s.w && s.x<l+p.area.w && t<s.y+s.h && s.y<t+p.area.h))
            bytes=(unsigned long long)s.w*s.h*p.sc;
    }
    int rc=OS32_ERR_NOSPC;
    if (bytes>0xffffffffu) return rc;
    if (p.src_bytes && !(p.src=malloc(p.src_bytes))) return rc;
    if (bytes && !(p.saved=malloc(bytes))) goto out;
    if (!(p.dst=calloc(1,p.dst_bytes))) goto out;
    rc=preflight(g,b,&p);
    if (!rc && p.saved) rc=walk(g,b,&p,true);
    if (!rc) rc=walk(g,b,&p,false);
out:
    free(p.dst);
    free(p.saved);
    free(p.src);
    return rc;
}
