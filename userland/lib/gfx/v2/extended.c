#include "gx_internal.h"
#include "os32_gfx2_ext2d.h"
#include "os32_gfx2_video.h"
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

    if (!g || !cmd) return OS32_ERR_INVAL;
    int overlay = cmd->code == GFX2_EXT_OVERLAY_SET || cmd->code == GFX2_EXT_OVERLAY_OFF;
    if ((overlay && gx_exclusive(g)) || gx_screen_busy(dst) ||
        gx_screen_busy(src) || gx_screen_busy(aux)) return OS32_ERR_BUSY;
    u32 check = 0;
    if (overlay) {
        u32 bytes = cmd->code == GFX2_EXT_OVERLAY_SET ?
                    sizeof(GFX2_VideoOverlaySet) : sizeof(GFX2_VideoOverlayOff);
        if (dst || src || aux || cmd->bytes != bytes) return OS32_ERR_INVAL;
        memcpy(&check, cmd + 1, sizeof(check));
        if (check > 1) return OS32_ERR_INVAL;
    } else if (!belongs(g, dst) || (src && !belongs(g, src)) || (aux && !belongs(g, aux))) {
        return OS32_ERR_INVAL;
    } else if (cmd->code == GFX2_EXT_MASKED_ROP) {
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

    int rc = check == 0 ? gx_sync(g) : gx_live(g);
    if (rc) return rc;
    if (g->owner->index_rgb && cmd->code == GFX2_EXT_COMPOSITE && src &&
        gx_transfer_fmt(src) == GFX2_FMT_INDEX8 && gx_transfer_fmt(dst) != GFX2_FMT_INDEX8)
        return gx_ext_fallback(g, cmd);
    rc = GX_CALL(g, extended, g->a, g->ag, cmd);
    if (overlay) return rc;
    return rc == OS32_ERR_NOSYS ? gx_ext_fallback(g, cmd) : rc;
}
