#include "gx_internal.h"
#include "os32_gfx2_ext2d.h"

static GXSurface *gx_surface_by_sid(GX *owner, u32 sid)
{
    if (!sid) return NULL;
    if (owner->screen && owner->screen->desc.sid == sid) return owner->screen;
    for (GX *g = owner; g; g = g == owner ? owner->borrowers : g->next)
        for (GXSurface *s = g->surfaces; s; s = s->next)
            if (!s->screen && s->desc.sid == sid) return s;
    return NULL;
}

static GFX2_SurfaceDesc transfer_desc(GXSurface *s)
{
    GFX2_SurfaceDesc d = s->desc;
    if (s->screen) d.fmt = s->gx->session.transfer_fmt;
    return d;
}

static int fallback(GX *g, const GFX2_Op *op, const GFX2_ExtHeader *ext)
{
    struct gx_band b = {
        .ext=ext, .op=op, .src=gx_surface_by_sid(g->owner, op->src),
        .dst=gx_surface_by_sid(g->owner, op->dst),
        .sr={op->sx,op->sy,op->sw,op->sh}, .dr={op->dx,op->dy,op->dw,op->dh},
        .x2=op->sx, .y2=op->sy, .pitch=op->pitch,
        .input=(const u8 *)op->data, .output=(u8 *)op->data
    };
    if ((op->src && !b.src) || (op->dst && !b.dst)) return OS32_ERR_STALE;
    return gx_draw_band(g,b);
}

int gx_draw_band(GX *g, struct gx_band b)
{
    u32 palette[256] = {0};
    const GFX2_Op *op = b.op;
    const GFX2_ExtHeader *ext = b.ext;
    b.palette = palette;
    if (b.src) b.desc[0] = transfer_desc(b.src);
    if (b.dst) b.desc[2] = transfer_desc(b.dst);
    GFX2_SurfaceDesc d = b.dst ? b.desc[2] : b.desc[0];
    b.clip = (GXRect){0,0,d.w,d.h};
    if (op->flags & GFX2_F_CLIP) {
        int x=op->cx, y=op->cy, right=x+op->cw, bottom=y+op->ch;
        if (x<0) x=0;
        if (y<0) y=0;
        b.clip=(GXRect){x,y,(right<d.w?right:d.w)-x,(bottom<d.h?bottom:d.h)-y};
    }
    if (ext && ext->code==GFX2_EXT_COMPOSITE) {
        const GFX2_Composite *c=(const GFX2_Composite *)ext;
        if (c->rule==GFX2_RULE_DST) return 0;
        /* A solid without a mask can span more than a raw rectangle. */
        long long right=(long long)c->dx+c->w, bottom=(long long)c->dy+c->hgt;
        int x=c->dx<0?0:c->dx, y=c->dy<0?0:c->dy;
        if (right<=x || bottom<=y || x>=d.w || y>=d.h) return 0;
        b.dr=(GXRect){x,y,(right<d.w?right:d.w)-x,(bottom<d.h?bottom:d.h)-y};
        if (b.src) b.sr=(GXRect){x-c->dx+c->sx,y-c->dy+c->sy,b.dr.w,b.dr.h};
        if (c->mask) {
            b.aux=gx_surface_by_sid(g->owner,c->mask);
            if (!b.aux) return OS32_ERR_STALE;
            b.desc[1]=transfer_desc(b.aux);
            b.mr=(GXRect){x-c->dx+c->mx,y-c->dy+c->my,b.dr.w,b.dr.h};
        }
    }
    int convert = ext ? ext->code==GFX2_EXT_COMPOSITE : b.src && b.dst;
    if (convert && (b.desc[0].fmt == GFX2_FMT_INDEX8 || d.fmt == GFX2_FMT_INDEX8)) {
        int rc = gx_index_palette(g, d.fmt, palette, &b.colors);
        if (rc) return rc;
    }
    return gx_run_band(g, &b);
}

int gx_op_fallback(GX *g, const GFX2_Op *op)
{
    return fallback(g,op,NULL);
}

int gx_ext_fallback(GX *g, const GFX2_ExtHeader *cmd)
{
    if (cmd->code==GFX2_EXT_MASKED_ROP)
        return fallback(g,&((const GFX2_MaskedRop *)cmd)->op,cmd);
    const GFX2_Composite *c=(const GFX2_Composite *)cmd;
    GFX2_Op roles={.src=c->src,.dst=c->dst};
    return fallback(g,&roles,cmd);
}
