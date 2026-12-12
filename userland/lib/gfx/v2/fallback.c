#include "gx_internal.h"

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

int gx_op_fallback(GX *g, const GFX2_Op *op)
{
    u32 palette[256] = {0};
    struct gx_band b = {
        .op=op, .src=gx_surface_by_sid(g->owner, op->src),
        .dst=gx_surface_by_sid(g->owner, op->dst),
        .sr={op->sx,op->sy,op->sw,op->sh}, .dr={op->dx,op->dy,op->dw,op->dh},
        .x2=op->sx, .y2=op->sy, .pitch=op->pitch, .palette=palette,
        .input=(const u8 *)op->data, .output=(u8 *)op->data
    };
    if ((op->src && !b.src) || (op->dst && !b.dst)) return OS32_ERR_STALE;
    if (b.src) b.desc[0] = transfer_desc(b.src);
    if (b.dst) b.desc[2] = transfer_desc(b.dst);
    GFX2_SurfaceDesc d = b.dst ? b.desc[2] : b.desc[0];
    b.clip = (GXRect){0,0,d.w,d.h};
    if (b.src && b.dst && (b.desc[0].fmt == GFX2_FMT_INDEX8 || d.fmt == GFX2_FMT_INDEX8)) {
        int rc = gx_palette_read(g, palette, &b.colors);
        if (rc) return rc;
    }
    return gx_run_band(g, &b);
}

/* F-3d supplies the pixel fallback for an unissued extension. */
int gx_ext_fallback(GX *g, const GFX2_ExtHeader *cmd)
{
    (void)g;
    (void)cmd;
    return OS32_ERR_NOSYS;
}
