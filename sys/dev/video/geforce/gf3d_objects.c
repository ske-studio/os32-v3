/* GFX3D_GEFORCE §4.2, NV44A setup (Mesa nv30_screen.c:627-689).
 *
 * Copyright 2012 Red Hat Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT.  IN NO EVENT SHALL
 * THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * Authors: Ben Skeggs
 *
 */
#include "gf_v2.h"
#include "gf3d.h"
#include "gf_mpeg.h"
#include "kprintf.h"

struct gf3d gf3d;

u32 gf3d_slot_rd(struct gf_v2 *g, u32 id, u32 k)
{
    u32 v;
    return gf_inst_read32(g->ch->f, &gf3d.query, id * 32 + k * 4, &v) ? 0xffffffffU : v;
}

void gf3d_slot_wr(struct gf_v2 *g, u32 id, u32 k, u32 v)
{
    gf_inst_write32(g->ch->f, &gf3d.query, id * 32 + k * 4, v);
}

static int resume(struct gf2_chan *ch)
{
    ch->last_rc = GF2_OK;
    gf2_fifo_resume(ch);
    if (ch->last_rc) return ch->last_rc;
    return ch->state == GF2_RUN ? GF2_OK : GF2_ESTATE;
}

static int drain(struct gf2_chan *ch, u32 dl)
{
    struct gf2_fence f;
    int rc = gf2_fence_emit(ch, &f, dl);
    return rc ? rc : gf2_fence_wait(ch, f, dl);
}

static int objects(struct gf2_chan *ch)
{
    static const u8 order[] = {GF3D_OBJ_FENCE, GF3D_OBJ_QUERY, GF3D_OBJ_SWZSURF, GF3D_OBJ_CURIE};
    int rc = gf2_fifo_pause(ch);
    if (rc) return rc;
    rc = gf_inst_alloc(ch->f, 1024, GF2_OBJECT_ALIGN, true, &gf3d.query);
    u32 made = 0;
    while (!rc && made < GF3D_OBJ_COUNT) {
        u32 i = order[made];
        if (i == GF3D_OBJ_FENCE || i == GF3D_OBJ_QUERY) {
            u32 at = i == GF3D_OBJ_FENCE ? gf3d.base + GF3D_FENCE_OFF :
                ch->f->imem.vram_bytes - ch->f->imem.reserved + gf3d.query.off;
            u32 bytes = i == GF3D_OBJ_FENCE ? 32 : 1024;
            rc = gf2_dma_new(ch, GF3D_HANDLE(i), GF3_CLASS_NOTIFY, GF3_DMA_TARGET_VRAM,
                             GF3_DMA_ACCESS_RW, at, at + bytes - 1, &gf3d.obj[i]);
        } else {
            rc = gf2_gr_object_new(ch, GF3D_HANDLE(i), i == GF3D_OBJ_SWZSURF ? GF2_GR_SWZSURF : GF2_GR_CURIE,
                                   &gf3d.obj[i]);
        }
        if (!rc) ++made;
    }
    if (!rc) return resume(ch);
    while (made) gf2_object_del(ch, &gf3d.obj[order[--made]]);
    if (gf3d.query.size) gf_inst_free(ch->f, &gf3d.query);
    (void)resume(ch);
    return rc;
}

static int setup(struct gf2_chan *ch, u32 dl)
{
    static const u32 dma[] = {
        GF3_HANDLE_NOTIFY, GF3_HANDLE_VRAM_DMA, GF3_HANDLE_GART_DMA, GF3_HANDLE_VRAM_DMA,
        GF3_HANDLE_NULL, GF3_HANDLE_VRAM_DMA, GF3_HANDLE_VRAM_DMA, GF3_HANDLE_VRAM_DMA,
        GF3_HANDLE_GART_DMA, GF3D_HANDLE(GF3D_OBJ_FENCE), GF3D_HANDLE(GF3D_OBJ_QUERY),
        GF3_HANDLE_NULL, GF3_HANDLE_NULL
    };
    static const struct { u16 method, count; u32 data[3]; } init[] = {
        {0x01b4, 2, {GF3_HANDLE_VRAM_DMA, GF3_HANDLE_VRAM_DMA}},
        {0x1450, 1, {4}}, {0x1ea4, 3, {0x10, 0x01000100, 0xff800006}},
        {0x1fc4, 1, {0x06144321}}, {0x1fc8, 2, {0xedcba987, 0x6f}},
        {0x1fd0, 1, {0x00171615}}, {0x1fd4, 1, {0x001b1a19}},
        {0x1ef8, 1, {0x0020ffff}}, {0x1d64, 1, {0x01d300d4}},
        {0x03b0, 1, {1U << 20}}, {0x1da4, 1, {0}}, {0x173c, 1, {0}}
    };
    u32 handle = GF3D_HANDLE(GF3D_OBJ_CURIE);
    int rc = gf3d_room(ch, GF3D_DEFAULT_WORDS, GF3D_DEFAULT_WORDS, dl);
    if (!rc) rc = gf2_emit(ch, GF3D_SUBC, 0, false, &handle, 1, dl);
    if (!rc) rc = gf2_emit(ch, GF3D_SUBC, 0x0180, false, dma, 13, dl);
    for (u32 i = 0; !rc && i < sizeof(init) / sizeof(init[0]); ++i)
        rc = gf2_emit(ch, GF3D_SUBC, init[i].method, false, init[i].data, init[i].count, dl);
    return rc;
}

static int prepare(struct gf2_chan *ch, u32 dl)
{
    if (!gf3d.base) {
        if (ch->B < 0x102000U) return GF2_ENOSPC;
        u32 at = (ch->B & ~0xfffU) - GF3D_RES_BYTES;
        int rc = gf_vram_reserve(ch, &gf3d, at, GF3D_RES_BYTES, &gf3d.node);
        if (rc) return rc;
        gf3d.base = at;
    }
    int rc = drain(ch, dl);
    if (!rc) rc = objects(ch);
    if (!rc) rc = setup(ch, dl);
    return rc ? rc : drain(ch, dl);
}

/* A failed attempt is final: the same words would fault the restarted channel
 * again and take 2D down with it. */
int gf3d_init(struct gf3_ctx *c, struct gf2_chan *ch, u32 dl)
{
    if (gf3d.epoch && !gf3d.ready) return GF3_ESTATE;
    if (gf3d.epoch == ch->epoch) return 0;
    gf3d = (struct gf3d){.base = gf3d.base, .node = gf3d.node};
    for (u32 i = 0; i < 32; ++i) gf3d.query_kind[i] = 0xff;
    gf3d.epoch = ch->epoch;
    int rc = prepare(ch, dl);
    kprintf(KLOG_ATTR, "[gf3d] init rc=%d\n", rc);
    if (rc) return rc;
    gf3d.ready = 1;
    rc = gf_mpeg_init(c, ch, dl);
    kprintf(KLOG_ATTR, "[mpeg] init rc=%d\n", rc);
    return 0;
}
