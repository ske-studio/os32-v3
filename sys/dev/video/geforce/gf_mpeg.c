/* GFX3D_GEFORCE §4.11. MIT nouveau nv44_mpeg context/IRQ and
 * nv40_mpeg DMA methods (mpeg_nv44.c, mpeg_nv40.c). */
#include "gf_mpeg.h"
#include "gf3d.h"
#include "memmap.h"
#include "sys/kern/mm/pgalloc.h"
#include "os32_kapi_shared.h"

enum { MPEG_PAGES = 144, MPEG_CLASS = 0x3174, MPEG_CONTROL = 0x02001ec1 };

static struct gf_mpeg {
    struct gf2_chan *ch;
    u32 epoch;
    struct gf2_object obj, dma;
    struct gf_inst ctx;
    u32 first;
    bool ready;
} mpeg;

static int rd(struct gf_foundation *f, u32 reg, u32 *v)
{
    return f->io.read(f->io.opaque, GF_MODE_REGISTER_BAR, reg, sizeof(*v), v);
}

static int wr(struct gf_foundation *f, u32 reg, u32 v)
{
    return f->io.write(f->io.opaque, GF_MODE_REGISTER_BAR, reg, sizeof(v), v);
}

static void dma_method(struct gf_foundation *f, u32 method, u32 off)
{
    struct gf2_chan *ch = mpeg.ch;
    if (!ch || ch->f != f) return;
    const struct gf_inst *inst;
    if (mpeg.dma.handle && off == mpeg.dma.inst.off) inst = &mpeg.dma.inst;
    else if (off == ch->vram_dma.inst.off) inst = &ch->vram_dma.inst;
    else return;

    u32 flags, limit, page, control;
    if (gf_inst_read32(f, inst, 0, &flags) || !(flags & 0x2000) ||
        gf_inst_read32(f, inst, 4, &limit) || gf_inst_read32(f, inst, 8, &page)) return;
    u32 base = (page & 0xfffff000U) | (flags >> 20);
    u32 target = flags & 0x30000;
    if (method == 0x1b0) {
        if (target) return;
        wr(f, 0xb370, base);
        wr(f, 0xb374, limit + 1);
    } else {
        u32 shift = method == 0x190 ? 0 : 2;
        if (rd(f, 0xb300, &control)) return;
        wr(f, 0xb300, (control & ~(0x30000U << shift)) | (target << shift));
        wr(f, shift ? 0xb360 : 0xb334, base);
        wr(f, shift ? 0xb364 : 0xb324, limit + 1);
    }
}

void gf_mpeg_irq(struct gf_foundation *f)
{
    u32 stat, type, method, data, v;
    if (rd(f, 0xb100, &stat) || !stat) return;
    if (!rd(f, 0xb230, &type) && !rd(f, 0xb234, &method) &&
        !rd(f, 0xb238, &data) && (stat & 0x01000000)) {
        if (type == 0x20 && !method && !rd(f, 0xb308, &v)) wr(f, 0xb308, v);
        if (type == 0x10 && (method == 0x190 || method == 0x1a0 || method == 0x1b0))
            dma_method(f, method, data << 4);
    }
    wr(f, 0xb100, stat);
    wr(f, 0xb230, 1);
}

int gf_mpeg_object_new(struct gf2_chan *ch, u32 handle, struct gf2_object *obj)
{
    u32 v;
    int rc = gf_inst_alloc(ch->f, 16, GF2_OBJECT_ALIGN, false, &obj->inst);
    if (rc) return rc == GF1_ENOSPC ? GF2_ENOSPC : GF2_EIO;
    for (u32 off = 0; !rc && off < 16; off += 4)
        rc = gf_inst_write32(ch->f, &obj->inst, off, off ? 0 : MPEG_CLASS);
    if (!rc) rc = gf_inst_read32(ch->f, &obj->inst, 0, &v);
    rc = rc ? GF2_EIO : gf2_ramht_add(ch, handle, GF2_RAMHT_ENGINE_MPEG,
                                       obj->inst.off, &obj->cookie);
    if (rc) {
        gf_inst_free(ch->f, &obj->inst);
        obj->inst = (struct gf_inst){0};
        return rc;
    }
    obj->handle = handle;
    obj->class_id = MPEG_CLASS;
    return 0;
}

static int engine_init(struct gf_foundation *f)
{
    static const struct { u32 reg, value; } init[] = {
        {0xb0e0, 0x20}, {0xb0e8, 0x20}, {0xb32c, 0}, {0xb314, 0x100},
        {0xb220, 0x31}, {0xb300, MPEG_CONTROL}
    };
    u32 v, start, now;
    for (u32 i = 0; i < sizeof(init)/sizeof(init[0]); ++i)
        if (wr(f, init[i].reg, init[i].value)) return GF2_EIO;
    if (rd(f, 0xb32c, &v) || wr(f, 0xb32c, v | 1) ||
        wr(f, 0xb100, U32_MAX) || wr(f, 0xb140, U32_MAX) ||
        f->io.timing.clock_us(f->io.opaque, &start)) return GF2_EIO;
    for (;;) {
        if (rd(f, 0xb200, &v)) return GF2_EIO;
        if (!(v & 1)) return 0;
        if (f->io.timing.clock_us(f->io.opaque, &now)) return GF2_EIO;
        if (now - start >= 2000000U) return OS32_ERR_BUSY;
        if (f->io.timing.wait_us(f->io.opaque, 1)) return GF2_EIO;
    }
}

static int bind_dma(struct gf2_chan *ch, u32 dl)
{
    static const struct { u16 method; u32 handle; } setup[] = {
        {0, GF3D_HANDLE(4)}, {0x190, GF3D_HANDLE(5)},
        {0x1a0, GF3D_HANDLE(5)}, {0x1b0, GF2_HANDLE_VRAM_DMA}
    };
    for (u32 i = 0; i < sizeof(setup)/sizeof(setup[0]); ++i) {
        int rc = gf2_emit(ch, GF3_SUBC_MISC, setup[i].method, false, &setup[i].handle, 1, dl);
        if (rc) return rc;
    }
    struct gf2_fence fence;
    int rc = gf2_fence_emit(ch, &fence, dl);
    return rc ? rc : gf2_fence_wait(ch, fence, dl);
}

/* As in gf3d_init, a failed attempt is final. */
int gf_mpeg_init(struct gf3_ctx *c, struct gf2_chan *ch, u32 dl)
{
    struct gf_foundation *f = ch->f;
    if (mpeg.epoch && !mpeg.ready) return GF3_ESTATE;
    if (mpeg.epoch == ch->epoch) return 0;
    mpeg = (struct gf_mpeg){.ch = ch, .first = mpeg.first, .epoch = ch->epoch};
    if (!mpeg.first && !pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, MPEG_PAGES,
            MEM_PHYS_EXEC_FLOOR / PAGE_SIZE, pgalloc_limit_pfn(), LEDGER_TOP_DOWN, &mpeg.first))
        return OS32_ERR_NOSPC;
    u32 base = mpeg.first * PAGE_SIZE, v;
    int rc = engine_init(f);
    if (!rc) rc = gf_inst_alloc(f, 264*4, 16, true, &mpeg.ctx);
    if (!rc) rc = gf_inst_write32(f, &mpeg.ctx, 0x78, MPEG_CONTROL);
    if (!rc) rc = gf_inst_read32(f, &mpeg.ctx, 0, &v);
    if (!rc) rc = gf2_fifo_bind_mpeg(ch, mpeg.ctx.off);
    /* gf3d_init drained the channel before calling us. */
    if (!rc) rc = gf2_fifo_pause(ch);
    if (!rc) {
        rc = gf_mpeg_object_new(ch, GF3D_HANDLE(4), &mpeg.obj);
        if (!rc) rc = gf2_dma_new(ch, GF3D_HANDLE(5), GF2_DMA_IN_MEMORY,
            GF2_DMA_TARGET_PCI, GF2_DMA_ACCESS_RW, base, base + MPEG_PAGES*PAGE_SIZE - 1, &mpeg.dma);
        if (!rc) {
            ch->last_rc = 0;
            gf2_fifo_resume(ch);
            rc = ch->last_rc;
            if (!rc) rc = bind_dma(ch, dl);
            if (!rc) {
                mpeg.ready = true;
                return 0;
            }
            gf2_fifo_pause(ch);
        }
        if (mpeg.dma.handle) gf2_object_del(ch, &mpeg.dma);
        if (mpeg.obj.handle) gf2_object_del(ch, &mpeg.obj);
        gf2_fifo_resume(ch);
    }
    if (mpeg.ctx.size) gf_inst_free(f, &mpeg.ctx);
    wr(f, 0xb140, 0);
    return rc;
}

int gf_mpeg_check(struct gf_v2 *, const struct gfx2_ext *, const GFX2_ExtHeader *, struct gf3d_need *) { return OS32_ERR_NOSYS; } /* STUB(G10b): MPEGの列を検査する */
int gf_mpeg_emit(struct gf_v2 *, const struct gfx2_ext *, const GFX2_ExtHeader *, u32) { return OS32_ERR_IO; } /* STUB(G10b): MPEGの列を積む */
