#include "gfx_hal.h"
#include "kdebug_resident_contract.h"
#include "trident_device_fake.h"
#include "sys/platform/powermac/platform_mem_stat.h"

struct kdebug kdebug;
extern int gfx_stats(void *out);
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
    if (gfx_stats(NULL) != OS32_ERR_INVAL) return 1;
    gfx_counters = (GfxCounters){17, 29, 37, 47};
    const u32 states[] = {KDEBUG_OFF, KDEBUG_INIT_FAILED, KDEBUG_RUNNING};
    for (unsigned i = 0; i < sizeof(states)/sizeof(states[0]); ++i) {
        kdebug.state = states[i];
        int rc = gfx_stats(&out);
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

void _start(void)
{
    int rc = snapshot();
    if (!rc) rc = fill();
    if (!rc) rc = loader_state();
    if (!rc) rc = engine_timeout();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc) : "memory");
    __builtin_unreachable();
}
