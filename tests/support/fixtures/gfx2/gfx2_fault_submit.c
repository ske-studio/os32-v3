#define _start backing_fixture_entry
#include "gfx2_backing.c"
#undef _start
#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/accel.h"

#include "sys/dev/video/geforce/geforce_module.h"
const GeforceModuleContext *geforce_context;

void fault_device_ops(GfxBackendV2 *);
static struct gf_foundation foundation;
static struct gf2_chan channel;
static struct gf3_ctx accel;
static struct gf_vram_reservation_node nodes[2];
static u32 ring_words[512];
static const u32 empty_word = 0xdeadbeef;
static u8 staging[4096], output[4];
enum fault { NO_FAULT, KICK_FAIL, GET_FAIL, AFTER_PACKET, DMA_FAIL };
static enum fault injection;
static u32 prefix_end, puts, gets, dma_waits, stops, releases;

int serial_gate_active(void) { return 1; }
void serial_puts_polled(const char *s) {}
int gf2_fault_check(struct gf2_chan *c) { return 0; }
void *memset(void *p, int c, unsigned n) { return kmemset(p, c, n); }
static int clock_us(void *ctx, u32 *now) { *now = 1; return 0; }
static int mmio_put(void *ctx, u32 bar, u32 reg, u32 width, u32 val)
{
    puts++;
    return injection == KICK_FAIL || injection == AFTER_PACKET;
}
static int mmio_get(void *ctx, u32 bar, u32 reg, u32 width, u32 *val)
{
    gets++;
    return -1;
}
static int prefix(void *ctx, u32 f, u32 dl)
{
    prefix_end = channel.cur;
    channel.free = injection == AFTER_PACKET ? 2 : 0;
    return 0;
}
int gf2_fence_emit(struct gf2_chan *ch, struct gf2_fence *f, u32 dl)
{
    *f = (struct gf2_fence){ch->epoch, 1};
    return 0;
}
int gf2_fence_wait(struct gf2_chan *ch, struct gf2_fence f, u32 dl)
{
    dma_waits++;
    if (!ch->staging_pending || ch->cur < GF2_PUSH_SKIPS + 16 ||
        ring_words[GF2_PUSH_SKIPS + 1] != GF3_HANDLE_VRAM_DMA ||
        ring_words[GF2_PUSH_SKIPS + 2] != GF3_HANDLE_PCI_DMA ||
        ring_words[GF2_PUSH_SKIPS + 4] != 4096 + 64 + 3 || output[0] != 0xab)
        return GF2_EINVAL;
    staging[0] = 0x51;
    staging[1] = 0x52;
    return injection == DMA_FAIL ? GF2_EFAULT : 0;
}
static int stop_device(void *ctx)
{
    stops++;
    return gf_v2_stop(ctx);
}

static unsigned stage_allocs, stage_frees;
static int dma_alloc(u32 bytes, u32 align, u32 mask, struct gf2_dma_buf *buf)
{
    stage_allocs++;
    *buf = (struct gf2_dma_buf){.va = staging, .size = sizeof(staging)};
    return 0;
}
static int dma_free(struct gf2_dma_buf *buf) { stage_frees++; return 0; }
static const struct gf2_dma_ops dma = {.alloc = dma_alloc, .free = dma_free};

static int release(void *ctx, struct gfx2_surf *s) { releases++; return 0; }

static struct gfx2_adapter *setup(enum fault fault)
{
    static GfxBackendV2 ops;
    struct gfx2_adapter *a = &gfx2_adapters[0];
    injection = fault;
    puts = gets = dma_waits = stops = releases = 0;
    for (u32 i = 0; i < sizeof(ring_words) / sizeof(ring_words[0]); i++) ring_words[i] = empty_word;
    foundation.imem.vram_bytes = 16384;
    foundation.io.timing.clock_us = clock_us;
    foundation.io.read = mmio_get;
    foundation.io.write = mmio_put;
    channel = (struct gf2_chan){.f = &foundation, .B = 16384, .epoch = 1,
        .state = GF2_RUN, .va = ring_words, .cur = GF2_PUSH_SKIPS, .put = GF2_PUSH_SKIPS,
        .free = 400, .max = 500, .dma_ops = &dma};
    stage_allocs = stage_frees = 0;
    if (gf2_dma_get(&channel)) return NULL;
    accel = (struct gf3_ctx){.ch = &channel, .epoch = 1, .ready = true};
    gf_v2_inst = (struct gf_v2){.g3 = &accel, .ch = &channel, .epoch = channel.epoch};
    ops = gfx2_v1_shim;
    fault_device_ops(&ops);
    ops.fence_emit = prefix;
    ops.stop = stop_device;
    ops.release = release;
    *a = (struct gfx2_adapter){.flags = GFX2_AF_ACTIVE, .gen = 1,
        .be = &ops, .ctx = &gf_v2_inst, .v1 = &v1};
    if (gf_vram_registry_init(&channel)) return NULL;
    for (unsigned i = 1; i <= 2; i++) {
        struct gf_vram_reservation_node *n = &nodes[i - 1];
        if (!n->value.owner && gf_vram_reserve(&channel, n, 4096 * i, 4096, n)) return NULL;
        gfx2_surfs[i] = (struct gfx2_surf){.sid = i, .owner = app.owner, .state = GFX2_ST_IDLE,
            .w = 64, .h = 64, .bytes = 4096, .pitch = 64, .fmt = GFX2_FMT_INDEX8,
            .gpu_off = i * 4096, .heap_off = i * 4096, .pool = GFX2_POOL_VRAM,
            .priv = {n->value.reservation_id, n->value.generation}};
    }
    return a;
}

static int packets(void)
{
    GFX2_Op ops[] = {{.op = GFX2_OP_FILL, .dst = 1, .dw = 1, .dh = 1, .rop = 0xf0},
                     {.op = GFX2_OP_FILL, .dst = 2, .dw = 1, .dh = 1, .rop = 0xf0}};
    unsigned legacy = 0, corrected = 0;
    for (enum fault f = KICK_FAIL; f <= AFTER_PACKET; f++) {
        u32 done, fence;
        struct gfx2_adapter *a = setup(f);
        if (!a) return 10;
        int rc = gfx2_submit(0, ops, 2, 1, &done, &fence);
        /* The target fill starts with a one-word GDI SET_OPERATION (COPY). */
        const u32 method = (1u << GF2_METHOD_COUNT_SHIFT) |
                           (GF3_SUBC_GDI << GF2_METHOD_SUBCHANNEL_SHIFT) | 0x02fcu;
        if (rc != OS32_ERR_IO || done != 1 || puts != 1 || gets != (f == GET_FAIL) ||
            prefix_end <= GF2_PUSH_SKIPS || prefix_end + 1 >= channel.max) return 11;
        if (f == AFTER_PACKET) {
            if (channel.cur != prefix_end + 2 || ring_words[prefix_end] != method ||
                ring_words[prefix_end + 1] != 3) return 11;
        } else if (channel.cur != prefix_end || ring_words[prefix_end] != empty_word) return 11;
        if (a->fence.reserved) return 15;
        u32 expected = f == AFTER_PACKET ? 2 : 1;
        if (fence == expected && gfx2_surfs[2].last_write == (expected == 2 ? 2 : 0)) corrected++;
        else if (fence == 1 && gfx2_surfs[2].last_write == 2) legacy++;
        else return 12;
    }
    if (legacy && corrected) return 12;
    return legacy ? 20 : 0;
}

static int backing_held(struct gfx2_adapter *a, struct gf_vram_reservation source)
{
    struct gf_vram_reservation_node retry = {0};
    struct gf_vram_reservation found;
    u32 off = U32_MAX;
    if (gfx2_heap_alloc(&a->heap, source.bytes, PAGE_SIZE, &off) != OS32_ERR_NOSPC ||
        off != U32_MAX) return 0;
    if (gf_vram_reserve(&channel, &retry, source.off, source.bytes, &retry) != GF2_EEXIST ||
        retry.value.owner) return 0;
    return !gf_vram_match(&channel, source.owner, source.reservation_id, source.generation,
                          source.off, source.bytes, &found);
}

static int download(void)
{
    for (unsigned fail = 0; fail <= 1; fail++) {
        struct gfx2_adapter *a = setup(fail ? DMA_FAIL : NO_FAULT);
        u32 done, fence;
        GFX2_Op op = {.op = GFX2_OP_READBACK, .src = 1, .sx = 3, .sy = 1,
            .sw = 2, .sh = 1, .pitch = 4, .data = (uptr)output};
        if (!a) return 10;
        const struct gf_vram_reservation source = nodes[0].value;
        u32 off;
        if (gfx2_heap_init(&a->heap, source.off, source.bytes) ||
            gfx2_heap_alloc(&a->heap, source.bytes, PAGE_SIZE, &off) || off != source.off) return 10;
        kmemset(output, 0xab, sizeof(output));
        int rc = gfx2_submit(0, &op, 1, 1, &done, &fence);
        if (fence || dma_waits != (fail && stops ? 2 : 1) || output[2] != 0xab || output[3] != 0xab) return 13;
        if (!fail) {
            if (rc || done != 1 || output[0] != 0x51 || output[1] != 0x52 || stops) return 13;
        } else if (rc != OS32_ERR_IO || done || stops != 1 || a->state != GFX2_AD_LOST_HELD ||
                   output[0] != 0xab || output[1] != 0xab || !channel.staging_pending ||
                   gfx2_surface_free(1) != OS32_ERR_BUSY || releases ||
                   gf2_dma_get(&channel) != GF2_ESTATE || stage_allocs != 1 || stage_frees) return 14;
        if (fail) {
            AppSlot slot = {.cpl3 = 1, .as = &app};
            exec_teardown_app(&slot);
            if (releases || stage_allocs != 1 || stage_frees ||
                gfx2_surfs[1].state != GFX2_ST_QUAR) return 14;
            if (!backing_held(a, source)) return 16;
            if (!slot.as && !slot.cpl3 && !held_exits &&
                destroys == 1 && reclaims == 1 && freed_as == 1) return 21;
            return 22;
        }
    }
    return 0;
}

void _start(void)
{
    int rc = packets();
    if (rc == 20) {
        const char msg[] = "EXPECTED RED D3-D: no packet-start propagation\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
        rc = 0;
    }
    if (!rc) rc = download();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
