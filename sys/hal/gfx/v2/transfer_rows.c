/* Build an independent transfer operation for one clipped rectangle. */
#include "gfx2_sw.h"

#define EDGE_WAIT_US 1000000u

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
    unsigned edge = write ? r->ex.plan.put : r->ex.plan.get[role];
    if (edge == EDGE_NONE || edge == EDGE_CPU || edge == EDGE_ROWS) return 0;
    struct gfx2_exec part;
    GFX2_Op op;
    int rc = edge_exec(r, role, write, rect, NULL, pitch, &op, &part);
    if (!rc) rc = gfx2_check_exec(a, &part, &part.how);
    if (rc) return rc;
    return part.how == GFX2_HOW_HW ? 0 : OS32_ERR_NOSYS;
}

int gfx2_transfer_rows(struct gfx2_adapter *a, const struct gfx2_ext_exec *r,
                       unsigned role, unsigned write, const struct gfx2_rect *rect,
                       u8 *buf, u32 pitch, struct gfx2_work *work)
{
    (void)work;
    unsigned edge = write ? r->ex.plan.put : r->ex.plan.get[role];
    if (edge == EDGE_ROWS) {
        struct gfx2_surf *s = role == 0 ? r->ex.src : role == 1 ? r->aux : r->ex.dst;
        struct gfx2_binding *b = &a->head[s->head].binding;
        int rc = gfx2_draw_wait(b);
        if (rc) return rc;
        return b->ops->rows(b->screen.ctx, write, rect, buf, pitch);
    }
    struct gfx2_rect touched;
    struct gfx2_exec part;
    GFX2_Op op;
    int rc = edge_exec(r, role, write, rect, buf, pitch, &op, &part);
    if (rc) return rc;
    /* CPU writes are bracketed once around the whole set of changed spans. */
    if (edge == EDGE_CPU && write) return gfx2_sw_hostdata(&part, &touched);
    if (edge == EDGE_CPU && r->ex.plan.route == ROUTE_SW) return gfx2_sw_readback(&part, buf);
    struct gfx2_surf *s = write ? part.dst : part.src;
    u32 access = write ? GFX2_CPU_W : GFX2_CPU_R;
    rc = gfx2_cpu_begin(s, access, EDGE_WAIT_US);
    if (rc) return rc;
    if (edge == EDGE_CPU) rc = gfx2_sw_readback(&part, buf);
    else if (write) rc = gfx2_emit_sync(a, &part);
    else rc = a->be->readback(a->ctx, &part, buf);
    gfx2_cpu_end(s, access, write && !rc ? rect : NULL);
    return rc;
}
