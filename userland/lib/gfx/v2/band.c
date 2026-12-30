/* Synchronous SDK fallback for independent queue operations (detail 3 §2.3). */
#include "gx_internal.h"
#include "os32_gfx2_ext2d.h"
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
    const GFX2_Composite *comp;
    u32 planes, mc, mask_bytes;
    u8 *mask, *coverage;
    bool alpha;
};

static int smaller(int a, int b) { return a < b ? a : b; }
static int larger(int a, int b) { return a > b ? a : b; }

static GXRect samples(const struct gx_band *b, GXRect r)
{
    bool filter = b->op->flags & GFX2_F_FILTER;
    GXRect s = b->sr, d = b->dr;
    GXRect span;
    i32 x, y;
    span.w = gfx2_px_span_wide(r.x-d.x,r.w,s.w,d.w,filter,&x);
    span.h = gfx2_px_span_wide(r.y-d.y,r.h,s.h,d.h,filter,&y);
    span.x = s.x+x;
    span.y = s.y+y;
    return span;
}

static GXRect mask_rect(const struct gx_band *b, GXRect r)
{
    r.x+=b->mr.x-b->dr.x;
    r.y+=b->mr.y-b->dr.y;
    return r;
}

static bool next(const struct grid *p, u32 *index, GXRect *r)
{
    GXRect a = p->area;
    struct gfx2_px_tile tile;
    if (!gfx2_px_next(a.w,a.h,p->w,p->h,p->reverse,index,&tile)) return false;
    *r = (GXRect){a.x+tile.x,a.y+tile.y,tile.w,tile.h};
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
        p->src_bytes = p->dst_bytes = p->mask_bytes = 0;
        while (next(p,&i,&r)) {
            if (r.h > (int)(limit / (r.w*p->dc))) { fits = false; break; }
            p->dst_bytes = larger(p->dst_bytes,r.w*r.h*p->dc);
            if (b->aux) {
                if (r.h > (int)(limit / (r.w*p->mc))) { fits = false; break; }
                p->mask_bytes = larger(p->mask_bytes,r.w*r.h*p->mc);
            }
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
        if (check->count < 10) check->key[check->count++] = k;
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
    struct gx_queue *q = g->owner->queue;
    if (f && f != q->completed) {
        q->fence = f;
        if (!rc) rc = gx_wait_saved(g,q);
    }
    return rc;
}

static int preflight(GX *g, const struct gx_band *b, struct grid *p)
{
    struct shapes src={0}, mask={0}, old={0}, put={0};
    GXRect r;
    u32 i=0;
    while (next(p,&i,&r)) {
        int rc=0;
        if (b->src) rc=edge(g,b->op->src,samples(b,r),p->sc,p->src,false,&src);
        if (!rc && b->aux) rc=edge(g,p->comp->mask,mask_rect(b,r),p->mc,p->mask,false,&mask);
        if (!rc && p->old) rc=edge(g,b->op->dst,r,p->dc,p->dst,false,&old);
        if (rc) return rc;
        if (!gx_rect_valid(r)) return OS32_ERR_NOSYS;
        if (!p->dense) {
            /* Any surviving run can start at the last pixel. */
            if (r.x+r.w-1 > 32767) return OS32_ERR_NOSYS;
            if (r.w != p->w) continue;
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

static u32 color(const struct gx_band *b, const struct grid *p, GXRect s, int x, int y)
{
    u32 fmt=b->desc[0].fmt;
    return gfx2_to_argb(fmt,gfx2_px_read(at(p->src,s,x,y,p->sc),fmt),b->palette);
}

static u32 premul(u32 v)
{
    u32 a=v>>24, out=a<<24;
    for (int k=0; k<24; k+=8) out|=(u32)smaller((v>>k)&255,a)<<k;
    return out;
}

static bool composite(const struct gx_band *b, const struct grid *p, GXRect s, int i, int j, u8 *d)
{
    const GFX2_Composite *c=p->comp;
    u32 df=b->desc[2].fmt, cover=~0u, out=0, contribution=0;
    u32 src=b->src ? premul(color(b,p,s,b->sr.x+i,b->sr.y+j)) : c->solid;
    u32 dst=p->old ? premul(gfx2_to_argb(df, gfx2_px_read(d,df), b->palette)) : 0;
    if (b->aux) {
        cover=gfx2_px_read(at(p->coverage,b->mr,b->mr.x+i,b->mr.y+j,p->mc),b->desc[1].fmt);
        if (c->mask_kind==GFX2_MASK_A8) cover*=0x01010101u;
    }
    for (int k=0; k<32; k+=8) {
        u32 w=(cover>>k)&255, fs, fd;
        u32 v=gfx2_div255(((src>>k)&255)*w), a=gfx2_div255((src>>24)*w);
        gfx2_px_factors(c->rule,a,dst>>24,&fs,&fd);
        u32 sum=gfx2_div255(v*fs)+gfx2_div255(((dst>>k)&255)*fd);
        out|=(sum<255?sum:255)<<k;
        contribution|=v|a;
    }
    if (c->rule==GFX2_RULE_OVER && !contribution) return false;
    if (p->alpha) out=premul(out);
    if (df==GFX2_FMT_ARGB1555 && !(out>>31)) out=0;
    if (df==GFX2_FMT_INDEX8) out=gfx2_px_quantize(out,b->palette,b->colors);
    else gfx2_from_argb(df,out,&out);
    gfx2_px_write(d,df,out);
    return true;
}

/* Return false for a hole. The SDK queues PATCOPY fills and lines,
 * SRCCOPY blits, and per-pixel source-over. */
static bool pixel(const struct gx_band *b, const struct grid *p, GXRect s, int i, int j, u8 *d)
{
    const GFX2_Op *o=b->op;
    u32 sf=b->desc[0].fmt, df=b->desc[2].fmt, value=o->fg.v;
    if (p->comp) return composite(b,p,s,i,j,d);
    if (b->ext) {
        u32 old=p->old ? gfx2_px_read(d,df) : 0;
        u32 src=b->src ? gfx2_px_read(at(p->src,s,b->sr.x+i,b->sr.y+j,p->sc),sf) : 0;
        if ((o->flags&GFX2_F_SRCKEY) && src>=o->skey.v && src<=o->skey.x) return false;
        if ((o->flags&GFX2_F_DSTKEY) && (old<o->dkey.v || old>o->dkey.x)) return false;
        value=(gfx2_px_rop3(value,src,old,o->rop)&p->planes) | (old&~p->planes);
    } else if (o->op==GFX2_OP_MONO) {
        if (!(b->input[j*b->pitch+i/8] & (128>>(i%8)))) {
            if (o->bg.x & GFX2_CX_TRANSPARENT) return false;
            value=o->bg.v;
        }
    } else if (o->op==GFX2_OP_HOSTDATA) {
        value=gfx2_px_read(b->input+j*b->pitch+i*p->dc,df);
    } else if (b->src) {
        bool filter=o->flags & GFX2_F_FILTER;
        u32 fx=gfx2_px_position_wide(i,b->sr.w,b->dr.w,filter);
        u32 fy=gfx2_px_position_wide(j,b->sr.h,b->dr.h,filter);
        int x=b->sr.x+(fx>>16), y=b->sr.y+(fy>>16);
        value=gfx2_px_read(at(p->src,s,x,y,p->sc),sf);
        if ((o->flags & GFX2_F_SRCKEY) && value>=o->skey.v && value<=o->skey.x) return false;
        if (filter || p->convert || o->op==GFX2_OP_ALPHA) {
            u32 c=gfx2_to_argb(sf,value,b->palette);
            if (filter) {
                int u=smaller(x+1,b->sr.x+b->sr.w-1), v=smaller(y+1,b->sr.y+b->sr.h-1);
                c=gfx2_px_bilinear(c,color(b,p,s,u,y),color(b,p,s,x,v),color(b,p,s,u,v),fx,fy);
            } else if (o->op==GFX2_OP_ALPHA) {
                c=gfx2_px_over(c,gfx2_to_argb(df,gfx2_px_read(d,df),b->palette),o->fg.x);
            }
            if (df==GFX2_FMT_INDEX8) value=gfx2_px_quantize(c,b->palette,b->colors);
            else gfx2_from_argb(df,c,&value);
        }
    }
    gfx2_px_write(d,df,value);
    return true;
}

static int line(GX *g, const struct gx_band *b, struct grid *p)
{
    GXRect a=p->area, run={0,0,0,1};
    i32 x=b->dr.x, y=b->dr.y;
    struct gfx2_px_line l=gfx2_px_line_init(b->x2-x,b->y2-y);
    for (int n=0; n<l.major; ++n) {
        if (x>=a.x && x<a.x+a.w && y>=a.y && y<a.y+a.h) {
            if (!run.w) { run.x=x; run.y=y; }
            run.x=smaller(run.x,x);
            ++run.w;
        }
        gfx2_px_step(&l,&x,&y);
        if (run.w && (n+1==l.major || y!=run.y || x<a.x || x>=a.x+a.w ||
                      (x-a.x)/p->w!=(run.x-a.x)/p->w)) {
            GXRect tile={a.x+(run.x-a.x)/p->w*p->w,run.y,p->w,1};
            tile.w=smaller(tile.w,a.x+a.w-tile.x);
            if (p->old) {
                int rc=edge(g,b->op->dst,tile,p->dc,p->dst,false,NULL);
                if (rc) return rc;
            }
            u8 *data=at(p->dst,tile,run.x,run.y,p->dc);
            for (int i=0; i<run.w; ++i) pixel(b,p,(GXRect){0},0,0,data+i*p->dc);
            int rc=edge(g,b->op->dst,run,p->dc,data,true,NULL);
            if (rc) return rc;
            run.w=0;
        }
    }
    return 0;
}

static int render(GX *g, const struct gx_band *b, struct grid *p, GXRect r, GXRect s)
{
    if (p->old) {
        int rc=edge(g,b->op->dst,r,p->dc,p->dst,false,NULL);
        if (rc) return rc;
    }
    const GFX2_Op *o=b->op;
    u32 size=r.w*p->dc*r.h;
    bool simple=p->dense && !p->old && !b->ext && !(o->flags & ~GFX2_F_CLIP);
    if (simple && o->op==GFX2_OP_FILL && o->rop==GFX2_ROP_PATCOPY) {
        gfx2_px_write(p->dst,b->desc[2].fmt,o->fg.v);
        for (u32 n=p->dc; n<size; n*=2)
            memcpy(p->dst+n,p->dst,smaller(n,size-n));
    } else if (simple && (o->op==GFX2_OP_COPY || o->op==GFX2_OP_STRETCH) &&
               o->rop==GFX2_ROP_SRCCOPY && !p->convert &&
               b->sr.w==b->dr.w && b->sr.h==b->dr.h) {
        /* walk が退避と読み出しを済ませたタイル。両方とも行間に隙間がない。 */
        memcpy(p->dst,p->src,size);
    } else {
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
        if (b->src && (!save || p->saved)) {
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
        if (save && b->aux) {
            GXRect m=mask_rect(b,r);
            int rc=edge(g,p->comp->mask,m,p->mc,p->mask,false,NULL);
            if (rc) return rc;
            for (int y=m.y; y<m.y+m.h; ++y)
                memcpy(at(p->coverage,b->mr,m.x,y,p->mc),at(p->mask,m,m.x,y,p->mc),m.w*p->mc);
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
    if (b->ext && b->ext->code==GFX2_EXT_COMPOSITE) {
        p.comp=(const GFX2_Composite *)b->ext;
        p.alpha=fmt.has_alpha;
        p.old=p.comp->rule!=GFX2_RULE_CLEAR && p.comp->rule!=GFX2_RULE_SRC;
        p.dense=!b->aux && !p.old;
        if (b->aux) {
            if (gfx2_fmt_info(b->desc[1].fmt,&fmt)) return OS32_ERR_INVAL;
            p.mc=fmt.cpp;
        }
    } else if (b->ext) {
        u32 full=b->dst->desc.fmt==GFX2_FMT_PLANAR4 ? 15 : ~0u>>(32-8*p.dc);
        p.planes=((const GFX2_MaskedRop *)b->ext)->planemask & full;
        if (!p.planes) return 0;
        p.old=p.planes!=full || (o->flags&GFX2_F_DSTKEY) || ((o->rop^(o->rop>>1))&0x55);
        if (o->flags&GFX2_F_DSTKEY) p.dense=false;
    }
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
    if (p.src_bytes && !(p.src=gx_alloc_zero(p.src_bytes))) return rc;
    if (bytes && !(p.saved=gx_alloc_zero(bytes))) goto out;
    if (b->aux) {
        unsigned long long size=(unsigned long long)b->mr.w*b->mr.h*p.mc;
        if (size>0xffffffffu || !(p.mask=gx_alloc_zero(p.mask_bytes)) || !(p.coverage=gx_alloc_zero(size))) goto out;
    }
    if (!(p.dst=gx_alloc_zero(p.dst_bytes))) goto out;
    rc=preflight(g,b,&p);
    if (!rc && (p.saved || p.coverage)) rc=walk(g,b,&p,true);
    if (!rc) rc=o->op==GFX2_OP_LINE ? line(g,b,&p) : walk(g,b,&p,false);
out:
    gx_release(p.dst);
    gx_release(p.coverage);
    gx_release(p.mask);
    gx_release(p.saved);
    gx_release(p.src);
    return rc;
}
