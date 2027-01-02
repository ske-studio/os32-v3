#include "../fail.h"
#include "gfx2_backing.c"
#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/geforce_module.h"
extern const GfxBackendV2 gf_backend_v2;
const GeforceModuleContext *geforce_context;

static struct gf_foundation foundation;
static struct gf2_chan channel = {.f = &foundation, .state = GF2_RUN};
static struct gf3_ctx engine = {.ch = &channel, .ready = true};
static unsigned clocks, packets, marks, kicks, stops;
static unsigned clock_fault, packet_fault;
static u32 first_method_word;
static int bad_packet;

static int read_clock(void *ctx, u32 *us)
{
    *us = 17;
    return ++clocks == clock_fault ? GF2_EIO : 0;
}

int gf2_fault_check(struct gf2_chan *ch) { return 0; }

int gf_vram_match(struct gf2_chan *ch, const void *owner, u32 id, u32 gen,
                  u32 off, u32 bytes, struct gf_vram_reservation *out)
{
    return ch == &channel && bytes == 512 && (off == 0 || off == 512) ? 0 : GF3_EINVAL;
}

/* Only FILL is in the submitted batch. */
int gf_vram_next(struct gf2_chan *ch, u32 *cursor, struct gf_vram_reservation *out)
{ __builtin_trap(); }
int gf3_transfer_check(struct gf3_ctx *c, const struct gf3_surface *s, struct gf3_rect r,
                       bool upload, bool *staging)
{
    (void)c; (void)s; (void)r; (void)upload;
    *staging = false;
    return 0;
}
int gf3_upload(struct gf3_ctx *c, const struct gf3_surface *s, struct gf3_rect r,
               const struct gf3_ram *ram, bool force, u32 dl)
{ __builtin_trap(); }
int gf3_ifc_emit(struct gf3_ctx *c, const struct gf3_surface *s, struct gf3_rect r,
                 const struct gf3_ram *ram, u32 dl)
{ __builtin_trap(); }
int gf3_download(struct gf3_ctx *c, const struct gf3_surface *s, struct gf3_rect r,
                 struct gf3_ram *ram, u32 dl)
{ __builtin_trap(); }
int gf3_m2mf(struct gf3_ctx *c, u32 src, u32 dst, u32 so, u32 doff,
             u32 sp, u32 dp, u32 row, u32 rows, u32 dl)
{ __builtin_trap(); }
int gf3_mono_emit(struct gf3_ctx *c, const struct gf3_surface *s, struct gf3_rect r,
             const struct gf3_ram *bits, u32 fg, u32 bg, bool transparent, struct gf3_rect clip, u32 dl)
{ __builtin_trap(); }

int gf2_emit(struct gf2_chan *ch, u8 subc, u16 method, bool noninc,
             const u32 *words, u16 n, u32 dl)
{
    if (ch != &channel || noninc || dl != 17 + GF3_TIMEOUT_US)
        bad_packet = 1;
    if (++packets == 1) {
        if (subc != GF3_SUBC_GDI || method != 0x02fc || n != 1) bad_packet = 1;
        first_method_word = words[0];
    }
    return packets == packet_fault ? GF2_EIO : 0;
}

int gf2_fence_emit(struct gf2_chan *ch, struct gf2_fence *f, u32 dl)
{
    if (ch != &channel || dl != 17 + 1000000) return GF2_EIO;
    *f = (struct gf2_fence){.seq = ++marks};
    return 0;
}
int gf2_fence_poll(struct gf2_chan *ch, struct gf2_fence f, int *done)
{ *done = f.seq == 1; return f.seq == 2 ? GF2_EIO : 0; }
int gf2_fence_wait(struct gf2_chan *ch, struct gf2_fence f, u32 dl) { return GF2_EIO; }
int gf2_kick(struct gf2_chan *ch) { kicks++; return 0; }
static int record_stop(void *ctx)
{
    if (ctx != &gf_v2_inst) return OS32_ERR_IO;
    stops++;
    return 0;
}

static struct gfx2_adapter *setup(void)
{
    static GfxBackendV2 gf;
    struct gfx2_adapter *a = &gfx2_adapters[0];
    gf = gf_backend_v2;
    gf.stop = record_stop;
    *a = (struct gfx2_adapter){.be = &gf, .v1 = &trident, .ctx = &gf_v2_inst, .flags = GFX2_AF_ACTIVE, .gen = 7};
    gf_v2_inst = (struct gf_v2){.ch = &channel, .g3 = &engine};
    foundation.io.timing.clock_us = read_clock;
    for (u32 i = 0; i < 2; i++)
        gfx2_surfs[i] = (struct gfx2_surf){.sid = 1024 + i, .gen = 1, .owner = app.owner,
            .w = 8, .h = 8, .pitch = 64, .bytes = 512, .fmt = GFX2_FMT_INDEX8,
            .pool = GFX2_POOL_VRAM, .state = GFX2_ST_IDLE, .gpu_off = 512 * i};
    clocks = packets = marks = kicks = stops = first_method_word = 0;
    clock_fault = packet_fault = bad_packet = 0;
    return a;
}

static GFX2_Op fill(u32 destination)
{
    return (GFX2_Op){.op = GFX2_OP_FILL, .dst = destination,
        .dx = 1, .dy = 2, .dw = 2, .dh = 2, .rop = GFX2_ROP_PATCOPY};
}

static int issue_failure(bool written)
{
    struct gfx2_adapter *a = setup();
    clock_fault = written ? 0 : 1;
    packet_fault = written ? 1 : 0;
    GFX2_Op op = fill(gfx2_surfs[0].sid);
    u32 done = 99, f = 99;
    if (gfx2_submit(0, &op, 1, a->gen, &done, &f) != OS32_ERR_IO || clocks != 1 ||
        packets != (unsigned)written || bad_packet || first_method_word != (written ? 3u : 0u) ||
        done || marks || kicks || gf_v2_inst.ring.count) FAIL("emit IO or progress");
    if (f || a->fence.reserved || a->fence.issued || a->fence.failed_after ||
        a->fence.failed_upto != 1 || a->state != GFX2_AD_LOST || stops != 1 ||
        gfx2_surfs[0].last_write != 1 || gfx2_surfs[0].state != GFX2_ST_LOST) FAIL("failed issue fence");
    return 0;
}

static int prefix_before_packet(void)
{
    struct gfx2_adapter *a = setup();
    clock_fault = 3; /* First emit and commit have separate clock reads. */
    GFX2_Op ops[] = {fill(gfx2_surfs[0].sid), fill(gfx2_surfs[1].sid)};
    u32 done = 99, f = 99;
    if (gfx2_submit(0, ops, 2, a->gen, &done, &f) != OS32_ERR_IO ||
        clocks != 3 || packets != 6 || bad_packet || marks != 1 || kicks || stops != 1 ||
        done != 1 || f != 1 || a->fence.issued != 1 || a->fence.reserved ||
        gfx2_surfs[0].last_write != 1 || gfx2_surfs[1].last_write != 2) FAIL("unissued packet replaced prefix fence");
    return 0;
}

static int completed_prefix(void)
{
    struct gfx2_adapter *a = setup();
    a->heads = 1;
    a->head[0].scan_sid = gfx2_surfs[1].sid;
    GFX2_Op ops[] = {fill(gfx2_surfs[0].sid), fill(gfx2_surfs[1].sid)};
    u32 done, f;
    if (gfx2_submit(0, ops, 2, a->gen, &done, &f) || done != 2 || f != 2 ||
        gfx2_fence_wait(0, f, 10) != OS32_ERR_IO || a->state != GFX2_AD_LOST ||
        a->fence.completed != 1 || gfx2_fence_wait(0, 1, 10) ||
        gfx2_fence_wait(0, 2, 10) != OS32_ERR_STALE ||
        gfx2_surfs[0].state == GFX2_ST_LOST || gfx2_surfs[1].state != GFX2_ST_LOST) FAIL("completed prefix lost");
    return 0;
}

void issue_start(void)
{
    int rc = issue_failure(false);
    if (!rc) rc = issue_failure(true);
    if (!rc) rc = prefix_before_packet();
    if (!rc) rc = completed_prefix();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
