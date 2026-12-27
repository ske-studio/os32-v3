/* GFX3D_GEFORCE §4.8 */
#include "gf_v2.h"
#include "gf3d.h"
#include "kstring.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

int gf3d_query_check(struct gf_v2 *g, const struct gfx2_ext *x,
                     const GFX2_3dQuery *q, struct gf3d_need *need)
{
    static const u8 words[] = {4, 4, 0, 2, 4, 2};
    need->words += words[q->op];
    return 0;
}

int gf3d_query(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_3dQuery *q, u32 dl)
{
    u32 id = q->id;
    switch (q->op) {
    case 0:
        gf3d.query_kind[id] = 0xff;
        GF3D_EMIT(g->ch, dl, 0x17c8, 1);
        GF3D_EMIT(g->ch, dl, 0x17cc, 1);
        break;
    case 1:
    case 3:
        if ((gf3d_slot_rd(g, id, 3) >> 24) == 1 && gf_v2_fence_idle(g, dl))
            return OS32_ERR_IO;
        for (u32 k = 0; k < 3; ++k) gf3d_slot_wr(g, id, k, 0);
        gf3d_slot_wr(g, id, 3, 0x01000000);
        gf3d.query_kind[id] = q->op == 3;
        GF3D_EMIT(g->ch, dl, 0x1800, 0x01000000 | id * 32);
        if (q->op == 1) GF3D_EMIT(g->ch, dl, 0x17cc, 0);
        break;
    case 4:
        GF3D_EMIT(g->ch, dl, 0x0110, 0);
        GF3D_EMIT(g->ch, dl, 0x1e98, 0x02000000 | id * 32);
        break;
    case 5:
        GF3D_EMIT(g->ch, dl, 0x1e98, 0x01000000);
        break;
    }
    return 0;
}

static bool query_ready(struct gf_v2 *g, const GFX2_3dQuery *q)
{
    u32 dl, now;
    if (gf3d.query_kind[q->id] == 0xff) return false;
    if (!(gf3d_slot_rd(g, q->id, 3) >> 24)) return true;
    if (!q->wait || gf_v2_deadline(g->ch, 100000, &dl)) return false;
    struct gf_io *io = &g->ch->f->io;
    while (!io->timing.clock_us(io->opaque, &now) && (i32)(now - dl) < 0)
        if (!(gf3d_slot_rd(g, q->id, 3) >> 24)) return true;
    return false;
}

int gf3d_query_read(struct gf_v2 *g, const struct gfx2_ext *x, u8 *buf)
{
    const GFX2_ExtHeader *p = NULL;
    while ((p = gfx2_ext_next(x, p))) {
        const GFX2_3dQuery *q = (const void *)p;
        if (p->code != GFX2_EXT_3D_QUERY || q->op != 2) continue;
        GFX2_3dResult r = {0};
        if (query_ready(g, q)) {
            r.ready = 1;
            if (gf3d.query_kind[q->id]) {
                r.lo = gf3d_slot_rd(g, q->id, 0);
                r.hi = gf3d_slot_rd(g, q->id, 1);
            } else r.lo = gf3d_slot_rd(g, q->id, 2);
        }
        kmemcpy(buf, &r, sizeof(r));
        buf += sizeof(r);
    }
    return 0;
}

void gf3d_query_caps(GFX2_Caps *o)
{
    o->max_samples = 4;
}
