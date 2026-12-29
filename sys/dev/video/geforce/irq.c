/* Layer 1 records/ACKs only: no channel repair, GET advance or GR restart.
 * References: MIT nouveau c03c1a14507dfaf8b856c2608f9ac216021fc222,
 * paths relative to drivers/gpu/drm/nouveau/. Foundation io is the borrowed
 * permanent MMIO adapter (§2): no PCI, window changes, waits or IRQ logging.
 */
#include "foundation.h"
#include "gf_mpeg.h"
#define GF_IRQ_ALL 0xffffffffU
#define GF_IRQ_PMC_ENABLE 0x000140U
#define GF_IRQ_FIFO_STATUS 0x002100U
#define GF_IRQ_FIFO_ENABLE 0x002140U
/* MIT nouveau nvkm/engine/gr/regs.h:21,42,172; nv40.c:267-268. */
#define GF_IRQ_GRAPH_STATUS 0x400100U
#define GF_IRQ_GRAPH_ENABLE 0x40013cU
#define GF_IRQ_GRAPH_NSOURCE 0x400108U
#define GF_IRQ_GRAPH_NSTATUS 0x400104U
#define GF_IRQ_GRAPH_CTX 0x40032cU
#define GF_IRQ_GRAPH_ADDR 0x400704U
#define GF_IRQ_GRAPH_DATA 0x400708U
#define GF_IRQ_GRAPH_CLASS 0x400160U
#define GF_IRQ_GRAPH_SUBC_MASK 7U
#define GF_IRQ_GRAPH_SUBC_SHIFT 16U
#define GF_IRQ_GRAPH_CLASS_MASK 0xffffU
#define GF_IRQ_CRTC_STATUS 0x600100U
#define GF_IRQ_CRTC_ENABLE 0x600140U
#define GF_IRQ_HEAD_STRIDE RECOVER_HEAD_STRIDE
#define GF_IRQ_HEADS 2U
#define GF_IRQ_VBLANK 1U
static int rd(struct gf_foundation *f, u32 off, u32 *v)
{ return f->io.read(f->io.opaque, GF_MODE_REGISTER_BAR, off, sizeof(*v), v); }
static int wr(struct gf_foundation *f, u32 off, u32 v)
{ return f->io.write(f->io.opaque, GF_MODE_REGISTER_BAR, off, sizeof(v), v); }

/* nvkm/subdev/mc/nv04.c:82 nv04_mc_intr_unarm (write then flush). */
static int unarm(struct gf_foundation *f)
{
    u32 v;
    if (wr(f, GF_IRQ_PMC_ENABLE, 0) || rd(f, GF_IRQ_PMC_ENABLE, &v)) return -1;
    return 0;
}

/* nvkm/engine/fifo/nv40.c:223-224 nv40_fifo_init;
 * nvkm/engine/gr/nv40.c:302-303 nv40_gr_init;
 * nvkm/engine/disp/nv04.c:37 nv04_head_vblank_get;
 * Caller sets running. Pre-enable PCRTC
 * ACK discards pending from the previous observation period (OS32 policy).
 */
int gf_irq_enable(struct gf_foundation *f, bool fifo, bool graph, unsigned heads)
{
    /* A new engine observation period, not a VBLANK-only mask change. */
    if (fifo && !f->wanted_fifo) {
        f->stats.first.fifo_latched = false;
        f->stats.first.pfifo = 0;
    }
    if (graph && !f->wanted_graph) {
        f->stats.first.graph_latched = false;
        f->stats.first.pgraph = f->stats.first.nsource = f->stats.first.nstatus = 0;
        f->stats.first.gr_trap = f->stats.first.gr_method = 0;
        f->stats.first.gr_data = f->stats.first.gr_class = 0;
    }
    f->wanted_fifo = fifo ? GF_IRQ_ALL : 0;
    f->wanted_graph = graph ? GF_IRQ_ALL : 0;
    f->wanted_heads = heads;
    if (unarm(f) || wr(f, GF_IRQ_FIFO_STATUS, GF_IRQ_ALL) ||
        wr(f, GF_IRQ_FIFO_ENABLE, f->wanted_fifo) ||
        wr(f, GF_IRQ_GRAPH_STATUS, GF_IRQ_ALL) ||
        wr(f, GF_IRQ_GRAPH_ENABLE, f->wanted_graph)) goto io_error;
    for (u32 h = 0; h < GF_IRQ_HEADS; h++) {
        u32 stride = h * GF_IRQ_HEAD_STRIDE;
        if (wr(f, GF_IRQ_CRTC_STATUS + stride, GF_IRQ_VBLANK) ||
            wr(f, GF_IRQ_CRTC_ENABLE + stride, (heads >> h) & GF_IRQ_VBLANK))
            goto io_error;
    }
    return f->last_rc = GF1_OK;
io_error:
    return f->last_rc = GF1_EIO;
}

/* nvkm/engine/fifo/nv04.c:406 nv04_fifo_intr (:411-412,455-461).
 */
static int fifo_drain(struct gf_foundation *f)
{
    u32 status;
    if (!f->wanted_fifo) return 0;
    if (rd(f, GF_IRQ_FIFO_STATUS, &status)) return -1;
    f->stats.pfifo = status;
    if (status) {
        if (!f->stats.first.fifo_latched) {
            f->stats.first.pfifo = status;
            f->stats.first.fifo_latched = true;
        }
        f->stats.fifo++;
        return wr(f, GF_IRQ_FIFO_STATUS, status);
    }
    return 0;
}

/* nvkm/engine/gr/nv40.c:232 nv40_gr_intr (:238-240,267).
 */
void gf_irq_graph(struct gf_foundation *f)
{
    u32 status, nsource, nstatus;
    if (!f->running || !f->wanted_graph) return;
    if (rd(f, GF_IRQ_GRAPH_STATUS, &status)) goto io_error;
    f->stats.pgraph = status;
    if (!status) return;
    if (rd(f, GF_IRQ_GRAPH_NSOURCE, &nsource) ||
        rd(f, GF_IRQ_GRAPH_NSTATUS, &nstatus)) goto io_error;
    f->stats.nsource = nsource;
    f->stats.nstatus = nstatus;
    if (!f->stats.first.graph_latched) {
        u32 trap, addr, data, class;
        if (rd(f, GF_IRQ_GRAPH_CTX, &trap) ||
            rd(f, GF_IRQ_GRAPH_ADDR, &addr) ||
            rd(f, GF_IRQ_GRAPH_DATA, &data) ||
            rd(f, GF_IRQ_GRAPH_CLASS +
               ((addr >> GF_IRQ_GRAPH_SUBC_SHIFT) & GF_IRQ_GRAPH_SUBC_MASK) *
               sizeof(u32), &class)) goto io_error;
        f->stats.first.pgraph = status;
        f->stats.first.nsource = nsource;
        f->stats.first.nstatus = nstatus;
        f->stats.first.gr_trap = trap;
        f->stats.first.gr_method = addr;
        f->stats.first.gr_data = data;
        f->stats.first.gr_class = class & GF_IRQ_GRAPH_CLASS_MASK;
        f->stats.first.graph_latched = true; /* publish only a complete trap */
    }
    f->stats.graph++;
    if (wr(f, GF_IRQ_GRAPH_STATUS, status)) goto io_error;
    return;
io_error:
    f->last_rc = GF1_EIO;
}

void gf_irq_poll(struct gf_foundation *f)
{
    if (!f->running) return;
    if (fifo_drain(f)) goto io_error;
    gf_irq_graph(f);
    gf_mpeg_irq(f);
    /* nvkm/engine/disp/nv04.c:80 nv04_disp_intr. */
    for (u32 h = 0; h < GF_IRQ_HEADS; h++) {
        u32 stride = h * GF_IRQ_HEAD_STRIDE, status;
        if (!((f->wanted_heads >> h) & GF_IRQ_VBLANK)) continue;
        if (rd(f, GF_IRQ_CRTC_STATUS + stride, &status)) goto io_error;
        if (status & GF_IRQ_VBLANK) {
            f->stats.vblank[h]++;
            if (wr(f, GF_IRQ_CRTC_STATUS + stride, GF_IRQ_VBLANK)) goto io_error;
        }
    }
    return;
io_error:
    f->last_rc = GF1_EIO;
}

void gf_irq_snapshot(struct gf_foundation *f, struct gf_irq_stats *out)
{
    gf_irq_poll(f);
    *out = f->stats;
}
