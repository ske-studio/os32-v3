/* Build an independent transfer operation for one clipped rectangle. */
#include "gfx2_sw.h"

static int edge_exec(const struct gfx2_ext_exec *r, unsigned role, unsigned write,
                     const struct gfx2_rect *rect, u8 *buf, u32 pitch,
                     GFX2_Op *op, struct gfx2_exec *part)
{
    struct gfx2_surf *s = role == 0 ? r->ex.src : role == 1 ? r->aux : r->ex.dst;
    const struct gfx2_view *v = role == 0 ? &r->ex.sv : role == 1 ? &r->av : &r->ex.dv;
    struct gfx2_fmt_info fmt;
    int rc = gfx2_fmt_info(v->fmt, &fmt);
    if (rc) return rc;
    *op = (GFX2_Op){.op = write ? GFX2_OP_HOSTDATA : GFX2_OP_READBACK,
                    .rop = GFX2_ROP_SRCCOPY, .pitch = pitch};
    *part = (struct gfx2_exec){.op = op, .clip = *rect, .cpu = buf, .cpu_pitch = pitch,
        .planemask = ~0u >> (32 - 8 * fmt.cpp), .caller = r->ex.caller,
        .pal = r->ex.pal, .colors = r->ex.colors};
    if (write) {
        op->dst = s->sid; op->dx = rect->x; op->dy = rect->y;
        op->dw = rect->w; op->dh = rect->h;
        part->dst = s; part->dv = *v;
    } else {
        op->src = s->sid; op->sx = rect->x; op->sy = rect->y;
        op->sw = rect->w; op->sh = rect->h;
        part->src = s; part->sv = *v;
    }
    return 0;
}

int gfx2_transfer_check(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                        unsigned role, unsigned write, const struct gfx2_rect *rect, u32 pitch)
{
    (void)a; (void)rect; (void)pitch;
    unsigned edge = write ? r->ex.plan.put : r->ex.plan.get[role];
    return edge == EDGE_NONE || edge == EDGE_CPU ? 0 : OS32_ERR_NOSYS;
}

int gfx2_transfer_rows(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                       unsigned role, unsigned write, const struct gfx2_rect *rect,
                       u8 *buf, u32 pitch, struct gfx2_work *work)
{
    (void)a; (void)work;
    struct gfx2_rect touched;
    struct gfx2_exec part;
    GFX2_Op op;
    if ((write ? r->ex.plan.put : r->ex.plan.get[role]) != EDGE_CPU) return OS32_ERR_NOSYS;
    int rc = edge_exec(r, role, write, rect, buf, pitch, &op, &part);
    if (rc) return rc;
    return write ? gfx2_sw_hostdata(&part, &touched) : gfx2_sw_readback(&part, buf);
}
