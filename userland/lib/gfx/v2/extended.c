#include "gx_internal.h"
#include "os32_gfx2_ext2d.h"
#include <string.h>

static int belongs(GX *g, GXSurface *s)
{
    return !gx_surface_live(s) && s->gx->owner == g->owner;
}

int gfx2_draw_extended(GX *g, GXSurface *dst, GXSurface *src,
                       GXSurface *aux, const GFX2_ExtHeader *cmd)
{
    union {
        GFX2_MaskedRop rop;
        GFX2_Composite composite;
    } local;

    if (!g || !cmd || !belongs(g, dst) ||
        (src && !belongs(g, src)) || (aux && !belongs(g, aux)))
        return OS32_ERR_INVAL;

    if (cmd->code == GFX2_EXT_MASKED_ROP) {
        GFX2_MaskedRop *m = &local.rop;
        if (cmd->bytes != sizeof(*m)) return OS32_ERR_INVAL;
        memcpy(m, cmd, sizeof(*m));
        if (m->op.dst || m->op.src || aux ||
            (m->op.op == GFX2_OP_COPY) != (src != NULL)) return OS32_ERR_INVAL;
        m->op.dst = dst->desc.sid;
        if (src) m->op.src = src->desc.sid;
        cmd = &m->h;
    } else if (cmd->code == GFX2_EXT_COMPOSITE) {
        GFX2_Composite *c = &local.composite;
        if (cmd->bytes != sizeof(*c)) return OS32_ERR_INVAL;
        memcpy(c, cmd, sizeof(*c));
        if (c->dst || c->src || c->mask ||
            (c->src_kind == GFX2_SRC_SURFACE) != (src != NULL) ||
            (c->mask_kind != GFX2_MASK_NONE) != (aux != NULL)) return OS32_ERR_INVAL;
        c->dst = dst->desc.sid;
        if (src) c->src = src->desc.sid;
        if (aux) c->mask = aux->desc.sid;
        cmd = &c->h;
    } else {
        return OS32_ERR_INVAL;
    }

    int rc = gx_sync(g);
    if (rc) return rc;
    rc = GX_CALL(g, extended, g->a, g->ag, cmd);
    return rc == OS32_ERR_NOSYS ? gx_ext_fallback(g, cmd) : rc;
}
