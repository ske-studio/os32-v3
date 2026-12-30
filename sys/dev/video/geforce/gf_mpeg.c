/* GFX3D_GEFORCE §4.11. MIT nouveau nv44_mpeg context/IRQ and
 * nv40_mpeg DMA methods (mpeg_nv44.c, mpeg_nv40.c). */
#include "gf_mpeg.h"
#include "gf_v2.h"
#include "os32_gfx2_mpeg.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"
#include "endian_le.h"
#include "arch_cpu.h"
#include "gf3d.h"
#include "memmap.h"
#include "sys/kern/mm/pgalloc.h"
#include "os32_kapi_shared.h"

enum { MPEG_PAGES = 160, MPEG_COEFF = 128 * 1024, MPEG_CLASS = 0x3174, MPEG_CONTROL = 0x02001ec1 };

/* subc 0 の PFIFO REFERENCE (0x0050) は object を結び替えない。 */
#define MPEG_SUBC GF2_REFERENCE_SUBCHANNEL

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

static int engine_wait(struct gf_foundation *f)
{
    u32 v, start, now;
    if (f->io.timing.clock_us(f->io.opaque, &start)) return GF2_EIO;
    for (;;) {
        if (rd(f, GF2_MPEG_STATUS, &v)) return GF2_EIO;
        if (!(v & 1)) return 0;
        if (f->io.timing.clock_us(f->io.opaque, &now)) return GF2_EIO;
        if (now - start >= 2000000U) return OS32_ERR_BUSY;
        if (f->io.timing.wait_us(f->io.opaque, 1)) return GF2_EIO;
    }
}

static int engine_init(struct gf_foundation *f)
{
    static const struct { u32 reg, value; } init[] = {
        {0xb0e0, 0x20}, {0xb0e8, 0x20}, {0xb32c, 0}, {0xb314, 0x100},
        {0xb220, 0x31}, {0xb300, MPEG_CONTROL}
    };
    u32 v;
    for (u32 i = 0; i < sizeof(init)/sizeof(init[0]); ++i)
        if (wr(f, init[i].reg, init[i].value)) return GF2_EIO;
    if (rd(f, 0xb32c, &v) || wr(f, 0xb32c, v | 1) ||
        wr(f, 0xb100, U32_MAX) || wr(f, 0xb140, U32_MAX)) return GF2_EIO;
    return engine_wait(f);
}

static int bind_dma(struct gf2_chan *ch, u32 dl)
{
    static const struct { u16 method; u32 handle; } setup[] = {
        {0, GF3D_HANDLE(4)}, {0x190, GF3D_HANDLE(5)},
        {0x1a0, GF3D_HANDLE(5)}, {0x1b0, GF2_HANDLE_VRAM_DMA}
    };
    for (u32 i = 0; i < sizeof(setup)/sizeof(setup[0]); ++i) {
        int rc = gf2_emit(ch, MPEG_SUBC, setup[i].method, false, &setup[i].handle, 1, dl);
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

static bool inside(int origin, int delta, int size, int limit)
{
    int start = origin + (delta & ~1) / 2;
    return start >= 0 && start + size + (delta & 1) <= limit;
}

static int check_frames(struct gf_v2 *g, const struct gfx2_ext *x,
                        const GFX2_VideoFrame *dst, const GFX2_VideoFrame src[2])
{
    if (!mpeg.ready || g->ch != mpeg.ch || mpeg.epoch != g->ch->epoch ||
        dst->fmt != GFX2_VIDEO_FMT_NV12 || dst->w > 2032 || dst->h > 2032)
        return OS32_ERR_NOSYS;
    u32 pitch = gfx2_ext_surf(x, dst->p[0].sid)->pitch;
    for (unsigned i = 0; i < 3; ++i) {
        const GFX2_VideoFrame *f = i ? &src[i - 1] : dst;
        if (!f->fmt) continue;
        for (unsigned j = 0; j < 2; ++j) {
            const struct gfx2_surf *s = gfx2_ext_surf(x, f->p[j].sid);
            if (s->pool != GFX2_POOL_VRAM || s->raw || s->samples != 1 || s->tiling ||
                ((s->gpu_off | s->pitch) & 63) || s->pitch != pitch) return OS32_ERR_NOSYS;
        }
    }
    return 0;
}

static int check_motion(const GFX2_VideoFrame *dst, const GFX2_VideoFrame src[2],
                        u32 mbx, u32 mby, u32 pred, const GFX2_MpegTap tap[2][2])
{
    if (pred == GFX2_MPEG_PRED_SPLIT16X8 || pred > GFX2_MPEG_PRED_DUAL_PRIME)
        return OS32_ERR_NOSYS;
    if (!pred) return 0;
    int fields = pred == GFX2_MPEG_PRED_FRAME ? 1 : 2;
    for (int k = 0; k < fields; ++k) {
        for (int i = 0; i < 2; ++i) {
            const GFX2_MpegTap *t = &tap[k][i];
            if (!t->ref) continue;
            if (t->ref > 2 || !src[t->ref - 1].fmt ||
                !inside(mbx * 16, t->dx, 16, dst->w) ||
                !inside(mby * 16 / fields, t->dy, 16 / fields, dst->h / fields))
                return OS32_ERR_NOSYS;
        }
    }
    return 0;
}

int gf_mpeg_run_check(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_ExtHeader *rec)
{
    const GFX2_MpegRun *m = (const void *)rec;
    int rc = check_frames(g, x, &m->dst, m->src);
    if (rc) return rc;
    if (m->picture != GFX2_MPEG_PICTURE_FRAME) return OS32_ERR_NOSYS;
    if (!m->count) return 0;
    const GFX2_MpegItem *it = (const void *)x->ref[m->data.sid - 1].kva;
    for (u32 i = 0; i < m->count; ++i, it = gfx2_mpeg_item_next(it)) {
        rc = check_motion(&m->dst, m->src, it->mbx, it->mby, it->pred, it->tap);
        if (rc) return rc;
    }
    return 0;
}

static u32 *component(u32 *out, bool uv, u32 mbx, u32 mby, u32 dct_type, u32 pred,
                      u32 cbp, const GFX2_MpegTap tap[2][2])
{
    u32 x = mbx * 16, y = mby * (uv ? 8 : 16);
    bool full = pred == GFX2_MPEG_PRED_FRAME;
    for (int i = 0; pred && i < 2; ++i) {
        for (int k = 0; k < (full ? 1 : 2); ++k) {
            const GFX2_MpegTap *t = &tap[k][i];
            if (!t->ref) continue;
            int h = uv ? t->dx / 2 : t->dx;
            int v = uv ? t->dy / 2 : t->dy;
            u32 head = (uv ? 0xc0000000 : 0xd0000000) | (t->ref << 20);
            if (h & 1) head |= 0x04000000;
            if (v & 1) head |= 0x02000000;
            if (i) head |= 0x08000000;
            if (full) head |= 0x01080000;
            else {
                head |= 0x00010000;
                if (k) head |= 0x00800000;
                if (t->parity == 1) head |= 0x00020000;
            }
            u32 sx = x + (h & ~1) / (uv ? 1 : 2);
            u32 sy = y + (v & ~1) / (full ? 2 : 1);
            le32_wr(out++, head);
            le32_wr(out++, 0xe0000000 | sx | (sy << 12));
        }
    }
    u32 dct = 0x00090000;
    if (!(mbx & 1)) dct |= 0x00008000;
    if (!uv && dct_type == GFX2_MPEG_DCT_FIELD) dct |= 0x00800000;
    dct |= uv ? 0x80000000 | ((cbp & 3) << 26) : 0x90000000 | ((cbp >> 2) << 24);
    le32_wr(out++, dct);
    le32_wr(out++, 0xa0000000 | x | (y << 12));
    return out;
}

static int barrier_wait(struct gf2_chan *ch, u32 dl)
{
    struct gf2_fence fence;
    return gf2_fence_emit(ch, &fence, dl) || gf2_fence_wait(ch, fence, dl);
}

static int begin_batch(struct gf2_chan *ch, const struct gfx2_ext *x,
                       const GFX2_VideoFrame *dst, const GFX2_VideoFrame src[2], u32 *cmd, u32 dl)
{
    if (barrier_wait(ch, dl)) return OS32_ERR_IO;
    for (unsigned i = 0; i < 3; ++i) {
        const GFX2_VideoFrame *f = i ? &src[i - 1] : dst;
        if (!f->fmt) continue;
        u32 off[] = {gfx2_ext_surf(x, f->p[0].sid)->gpu_off,
                     gfx2_ext_surf(x, f->p[1].sid)->gpu_off};
        if (gf2_emit(ch, MPEG_SUBC, 0x200 + i * 8, false, off, 2, dl)) return OS32_ERR_IO;
    }
    le32_wr(cmd, 0x720000c0);
    le32_wr(cmd + 1, 0);
    return 0;
}

static int submit_batch(struct gf2_chan *ch, const struct gfx2_ext *x, const GFX2_VideoFrame *dst,
                        u32 *cmd, u32 *op, u32 *data, u32 *q, u32 dl)
{
    u32 cmd_bytes = (op - cmd) * 4, data_bytes = (q - data) * 4;
    arch_dma_flush(cmd, cmd_bytes, 1);
    arch_dma_flush(data, data_bytes, 1);
    u32 pitch = gfx2_ext_surf(x, dst->p[0].sid)->pitch;
    const struct { u16 method, n; u32 words[2]; } run[] = {
        {0x160, 2, {pitch | 0x10000, (dst->h << 16) | dst->w}},
        {0x310, 2, {0, 1}},
        {0x380, 2, {0, cmd_bytes}},
        {0x38c, 2, {MPEG_COEFF, data_bytes}},
        {0x394, 1, {1}}
    };
    ch->mpeg_seq = ch->seq + 1;
    for (unsigned i = 0; i < sizeof(run)/sizeof(run[0]); ++i)
        if (gf2_emit(ch, MPEG_SUBC, run[i].method, false, run[i].words, run[i].n, dl))
            return OS32_ERR_IO;
    return 0;
}

static u32 *run_coefficients(u32 *out, const GFX2_MpegItem *it)
{
    const u32 *in = (const void *)(it + 1);
    for (unsigned b = 0; b < 6; ++b) {
        for (unsigned i = 0; i < it->n[b]; ++i) {
            u32 word = *in++ & ~1u;
            bool last = i + 1 == it->n[b];
            if (!i && !it->pred && !(word & 0x7e)) {
                word -= 1024u << 16;
                if (!word && !last) continue;
            }
            le32_wr(out++, word | last);
        }
    }
    return out;
}

int gf_mpeg_run_emit(struct gf_v2 *g, const struct gfx2_ext *x, const GFX2_ExtHeader *rec, u32 dl)
{
    const GFX2_MpegRun *m = (const void *)rec;
    const GFX2_MpegItem *it = (const void *)x->ref[m->data.sid - 1].kva;
    u32 *cmd = P2V(mpeg.first * PAGE_SIZE);
    u32 *data = cmd + MPEG_COEFF / sizeof(u32);
    u32 *end = cmd + MPEG_PAGES * PAGE_SIZE / sizeof(u32);
    u32 left = m->count;
    while (left) {
        int rc = begin_batch(g->ch, x, &m->dst, m->src, cmd, dl);
        if (rc) return rc;
        u32 *op = cmd + 2, *q = data;
        while (left && data - op >= 20) {
            const GFX2_MpegItem *next = gfx2_mpeg_item_next(it);
            if ((const u32 *)next - (const u32 *)(it + 1) > end - q) break;
            op = component(op, false, it->mbx, it->mby, it->dct, it->pred, it->cbp, it->tap);
            op = component(op, true, it->mbx, it->mby, it->dct, it->pred, it->cbp, it->tap);
            q = run_coefficients(q, it);
            it = next;
            --left;
        }
        rc = submit_batch(g->ch, x, &m->dst, cmd, op, data, q, dl);
        if (rc) return rc;
    }
    return 0;
}
