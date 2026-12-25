#include "layer_private.h"
#include "gfx_hal.h"
#include "kdebug_resident_contract.h"
#include "sys/net/nic.h"
#include "trident_device_fake.h"
#include "sys/platform/powermac/platform_mem_stat.h"

#include "gfx_measure_wire.h"
#include "session.h"
#include "pc98.h"
#include "gfx_internal.h"
#undef _out
#define _out(reg, value) ((void)0)
#include "sys/platform/pc98/video/planar_present.c"

extern i32 kdebug_call(u32 op, void *buf, u32 size);
#include "../fail.h"
struct kdebug kdebug;

static int detected;
int platform_np2_detect(void) { return detected; }
int platform_np2_get_version(char *buf, int size)
{
    if (size != 2) FAIL("version_capacity");
    buf[0] = 'v';
    buf[1] = 0;
    return 1;
}
static struct trident_fake device;
static struct trident_device driver;
static struct trident_fake_event trace[16];
static u8 vram[TRI_FAKE_REAL_BYTES];

void serial_puts(const char *s) { (void)s; }

static unsigned owner_lookups;
u32 ledger_owner_pages(u32 owner)
{
    ++owner_lookups;
    return owner == 7 ? 12 : 0;
}

static int loader_state(void)
{
    kdebug.owner = 7;
    kdebug.pages = 9;
    kdebug.open_count = 1;
    kdebug.pair_crc = 0xabcd;
    const u32 states[] = {KDEBUG_INIT_FAILED, KDEBUG_RUNNING};
    for (unsigned i = 0; i < 2; ++i) {
        MemStat st = {0};
        kdebug.state = states[i];
        platform_mem_stat_diag(&st);
        if (st.kdebug_state != (PM_LOAD_KDEBUG ? states[i] : KDEBUG_OFF) ||
            st.kdebug_pages != 9 * PM_LOAD_KDEBUG ||
            st.kdebug_pair_crc != 0xabcd * PM_LOAD_KDEBUG ||
            st.kdebug_open_count != PM_LOAD_KDEBUG ||
            st.kdebug_owner_pages != 12 * PM_LOAD_KDEBUG * i ||
            owner_lookups != PM_LOAD_KDEBUG * i) return 6;
    }
    return 0;
}

static int snapshot(void)
{
    GFX_Stats out = {11, 22, 33, 44};
    if (EXPECT_MEASURE && kdebug_call(GFX_STATS_QUERY, NULL, sizeof(out)) != OS32_ERR_INVAL) return 9;
    gfx_counters = (GfxCounters){17, 29, 37, 47};
    const u32 states[] = {KDEBUG_OFF, KDEBUG_INIT_FAILED, KDEBUG_RUNNING};
    for (unsigned i = 0; i < sizeof(states)/sizeof(states[0]); ++i) {
        kdebug.state = states[i];
        int rc = kdebug_call(GFX_STATS_QUERY, &out, sizeof(out));
        if (EXPECT_MEASURE && states[i] == KDEBUG_RUNNING) {
            if (rc || out.present_bytes != 17 || out.hw_ops != 29 ||
                out.io_accesses != 37 || out.commits != 47) return 2;
        } else if (rc != OS32_ERR_NOSYS || out.present_bytes != 11 ||
                   out.hw_ops != 22 || out.io_accesses != 33 || out.commits != 44) {
            return 3;
        }
    }
    return 0;
}

static int fill(void)
{
    const struct tri_surface surface = {.width=16, .height=8, .pitch=16, .cpp=1};
    if (trident_fake_reset(&device, vram, sizeof(vram), trace, 16)) return 4;
    trident_fake_bind(&device, &driver);
    driver.accel.initialized = true;
    driver.accel.pattern_location = surface.pitch;
    if (tri_fill(&driver, &surface, 1, 2, 3, 4, 0x16, 3)) return 4;
    const u32 offsets[] = {0x2127, 0x212c, 0x2128, 0x2140, 0x2138, 0x2124, 0x2122, 0x2120};
    if (device.trace_count != 8 || trace[1].value != 0x16161616 ||
        trace[3].value != 0x30002 || trace[4].value != 0x20001) return 4;
    for (unsigned i = 0; i < 8; ++i)
        if (trace[i].offset != offsets[i] || trace[i].write != (i < 7)) return 4;
    if (driver.accel.hw_ops != EXPECT_MEASURE ||
        driver.accel.io_accesses != 8 * EXPECT_MEASURE) return 5;

    trident_fake_fail(&device, device.operations + 6, TRI_E_ACCESS);
    if (tri_fill(&driver, &surface, 1, 2, 3, 4, 0x16, 3) != TRI_E_ACCESS ||
        device.trace_count != 14 || trace[13].rc != TRI_E_ACCESS) return 4;
    if (driver.accel.hw_ops != EXPECT_MEASURE ||
        driver.accel.io_accesses != 14 * EXPECT_MEASURE) return 5;
    return 0;
}

static unsigned busy_reads, reset_writes;
static int reset_rc;

static int busy_status(void *ctx, enum trident_space space, u32 off, u8 *out)
{
    if (space != TRI_SPACE_REGS || off != 0x2120)
        return trident_fake_io.read8(ctx, space, off, out);
    *out = busy_reads ? 0x80 : 0;
    if (busy_reads != U32_MAX && busy_reads) --busy_reads;
    return 0;
}

static int reset_write(void *ctx, enum trident_space space, u32 off, u8 value)
{
    if (space == TRI_SPACE_REGS && off == 0x2120 && !value) {
        ++reset_writes;
        if (reset_rc) return reset_rc;
    }
    return trident_fake_io.write8(ctx, space, off, value);
}

static int engine_timeout(void)
{
    const struct tri_surface surface = {.width=16, .height=8, .pitch=16, .cpp=1};
    struct trident_io io = trident_fake_io;
    io.read8 = busy_status;
    io.write8 = reset_write;
    driver.io = &io;
    busy_reads = 2;
    if (tri_fill(&driver, &surface, 1, 2, 3, 4, 0x16, 3) || reset_writes) return 8;
    busy_reads = U32_MAX;
    int expired = tri_fill(&driver, &surface, 1, 2, 3, 4, 0x16, 3);
    if (reset_writes != 1) return 8;
    reset_rc = TRI_E_ACCESS;
    if (tri_fill(&driver, &surface, 1, 2, 3, 4, 0x16, 3) != TRI_E_ACCESS ||
        reset_writes != 2) return 8;
    return expired == TRI_E_TIMEOUT ? 0 : 7;
}

static u8 planes[4][160], draw[4][160], saved[4][160], dirty[160];
static int calls, fail;
void gfx_vsync_wait(void) {}
void display_flip_pages(int d, int a) {}
u8 *display_planar_plane(unsigned i) { return planes[i]; }
void *kmemset(void *dst, int value, u32 n)
{
    return __builtin_memset(dst, value, n);
}

void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; ++i) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}
int gfx2_draw_wait(struct gfx2_binding *b) { return 0; }
struct gfx2_adapter *gfx2_adapter_get(u32 a) { return NULL; }
void gfx2_adapter_lost(struct gfx2_adapter *a, int held) {}

static struct gfx2_adapter active_adapter;
struct gfx2_adapter *gfx2_active(void) { return &active_adapter; }
int layer_rows_hit(const struct layer_head *h, int y0, int y1) { return 0; }
void layer_compose_row(struct layer_head *h, int x, int y, u32 n, u8 *px) { __builtin_trap(); }

static int transfer(void *ctx, const struct gfx2_rect *r)
{
    if (++calls == fail) return OS32_ERR_BUSY;
    return pc98_native_present(ctx, r);
}

int layer_present(struct layer_head *h, const GXRect *r)
{
    struct gfx2_rect dst = {r->x, r->y, r->w, r->h};
    int rc = transfer(h->bind_ctx, &dst);
    h->done = rc ? 0 : r->h;
    return rc;
}

static int query_draw(void)
{
    GFX_Stats out = {1,2,3,4};
    kdebug.state = KDEBUG_OFF;
    if (kdebug_call(GFX_STATS_QUERY, &out, 16) != OS32_ERR_NOSYS ||
        out.present_bytes != 1 || out.hw_ops != 2 || out.io_accesses != 3 || out.commits != 4) return 9;
    if (!EXPECT_MEASURE) return 0;
    kdebug.state = KDEBUG_RUNNING;
    if (kdebug_call(GFX_STATS_QUERY, NULL, 16) != OS32_ERR_INVAL ||
        kdebug_call(GFX_STATS_QUERY, &out, 15) != OS32_ERR_INVAL ||
        kdebug_call(GFX_STATS_QUERY, &out, 17) != OS32_ERR_INVAL) return 9;
    struct pc98_planar_ctx ctx = {.height = 2};
    for (int p = 0; p < 4; ++p) {
        ctx.draw[p] = draw[p];
        ctx.saved[p] = saved[p];
    }
    const struct native_ops ops = {.present = transfer};
    struct gfx2_binding b = {.ops = &ops, .dirty = dirty, .screen = {
        .ctx = &ctx, .draw = {.w = 640, .h = 2}}};
    struct layer_head layers = {.bind_ctx = &ctx};
    b.layers = &layers;
    GXRect all = {0,0,640,2};
    struct gfx2_rect full = {0,0,640,2}, first = {0,0,8,1}, second = {16,0,16,1};
    gfx_counters = (GfxCounters){0,17,19,0};
    if (gfx2_commit_bound(&b, all)) return 10;
    gfx2_dirty_mark(&b, &full);
    if (gfx2_commit_bound(&b, (GXRect){640,0,8,1}) || calls ||
        gfx_counters.commits || gfx_counters.present_bytes) return 10;
    if (gfx2_commit_bound(&b, all) || kdebug_call(GFX_STATS_QUERY, &out, 16) ||
        out.commits != 1 || out.present_bytes != 640 || out.hw_ops != 17 || out.io_accesses != 19) return 11;
    gfx2_dirty_mark(&b, &first);
    gfx2_dirty_mark(&b, &second);
    if (gfx2_commit_bound(&b, all) || calls != 3 ||
        gfx_counters.commits != 2 || gfx_counters.present_bytes != 652) return 12;
    gfx2_dirty_mark(&b, &first);
    gfx2_dirty_mark(&b, &second);
    fail = 5;
    if (gfx2_commit_bound(&b, all) != OS32_ERR_BUSY ||
        gfx_counters.commits != 3 || gfx_counters.present_bytes != 656) return 14;
    gfx2_dirty_mark(&b, &(struct gfx2_rect){0,0,20,2});
    if (gfx2_commit_bound(&b, (GXRect){3,0,10,2}) ||
        gfx_counters.commits != 4 || gfx_counters.present_bytes != 672) return 13;
    return 0;
}

void _start(void)
{
    char version[3] = "??";
    version[2] = '!';
    FAIL_IF(kdebug_call(KDEBUG_OP_HOST_EMU, version, 2) || version[0], "host_absent");
    detected = 1;
    FAIL_IF(kdebug_call(KDEBUG_OP_HOST_EMU, version, 2) != 1 ||
            version[0] != 'v' || version[1] || version[2] != '!', "host_version");
    int rc = snapshot();
    if (!rc) rc = query_draw();
    if (!rc) rc = fill();
    if (!rc) rc = loader_state();
    if (!rc) rc = engine_timeout();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc) : "memory");
    __builtin_unreachable();
}
