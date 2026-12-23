/* Probe a banked PEGC, draw into its selected linear window and restore CUI. */
#include "io.h"
#include "memmap.h"
#include "pegc.h"
#include <stdarg.h>
static u32 read_port(u32 port);
static void write_port(u32 port, u32 value);
static void *map_io(u32 address);
#define inp read_port
#define outp write_port
#undef io_wait
#define io_wait() ((void)0)
#undef P2V_IO
#define P2V_IO map_io
#include "sys/platform/pc98/video/backend_pegc.c"

static u8 display[2][PEGC_PITCH * PEGC_HEIGHT_480], shadow[sizeof(display[0])];
static u8 text_char[8192], text_attr[8192], bios[4096];
static u16 bank, linear;
static u8 packed, bad_io;
static u32 bank_accesses, state_selects, palette_writes, cursors, status_reads;
static u32 hsync, hsync_writes[2], sync_writes;
static unsigned alias_logs, enter_log, exit_log, restored;
static unsigned connected, selector, unlocked;
static int mirrored;
static u32 port_events[4096], port_count;

static void note_port(u32 port, u32 value)
{
    if (port_count < sizeof(port_events) / sizeof(port_events[0]))
        port_events[port_count++] = (port << 16) | value;
    else bad_io = 1;
}

static void write_port(u32 port, u32 value)
{
    if (port == MODE_FF2_PORT) unlocked = value == PEGC_FF2_UNLOCK;
    if (port == PEGC_STAT_PORT) {
        selector = value;
        ++state_selects;
        if (state_selects > 4) return; /* extra status selections belong to snapshots */
    }
    if (port == PEGC_HSYNC_PORT) {
        if (sync_writes < 2) hsync_writes[sync_writes] = value;
        ++sync_writes;
        hsync = value;
    }
    if (port == PAL_IDX_PORT) ++palette_writes;
    note_port(port, value);
}

static u32 read_port(u32 port)
{
    if (port == PEGC_HSYNC_PORT) return hsync;
    if (port == PEGC_SYS16M_PORT) return 0;
    if (port == PEGC_STAT_PORT && selector == PEGC_STAT_SEL_UNLOCK) return unlocked;
    if (port == PEGC_STAT_PORT) return PEGC_STAT_BIT | PEGC_STAT_RD_GDCCLK2;
    ++status_reads;
    return GDC_STAT_FEMP | ((status_reads & 1) ? GDC_STAT_VSYNC : 0);
}

static void *map_io(u32 address)
{
    if (address == PEGC_MMIO_BANK0) { ++bank_accesses; return &bank; }
    if (address == PEGC_MMIO_LINEAR) return &linear;
    if (address == PEGC_MMIO_PIXFMT) return &packed;
    if (address == TVRAM_CHAR_BASE) return text_char;
    if (address == TVRAM_ATTR_BASE) return text_attr;
    if (address == PEGC_BANK_WIN0 + PEGC_ALIAS_OFFSET)
        return &display[connected][bank * PEGC_BANK_SIZE + PEGC_ALIAS_OFFSET];
    for (unsigned n = 0; n < 2; ++n) {
        u32 base = n ? PEGC_LINEAR_ALT_BASE : PEGC_LINEAR_BASE;
        if (mirrored && address == base + PEGC_ALIAS_OFFSET) return &display[connected][PEGC_ALIAS_OFFSET];
        if (address >= base && address - base < sizeof(display[n]))
            return display[n] + (address - base);
    }
    bad_io = 1;
    return &bad_io;
}

#ifdef PEGC_HOST_DRAW
void pegc_host_drop_sync(void) { pegc_sync_drop(); }
int pegc_host_bind_sync(void) { return pegc_sync_bind(); }
void *pegc_host_window(u32 base) { return map_io(base); }
u8 *pegc_host_front(void) { return display[connected]; }
void pegc_host_setup(void)
{
    bios[PEGC_BIOS_ARCH_FLAG] = PEGC_BIOS_ARCH_EXTGFX;
    bios[PEGC_BIOS_MODE_FLAG] = PEGC_BIOS_MODE_EXTGFX;
    connected = 1;
}
int pegc_host_dac(u32 index, u32 color)
{
    if (port_count < 4) return 0;
    unsigned offset = port_count - 4;
    while (offset && port_events[offset] != ((PAL_IDX_PORT << 16) | index)) --offset;
    const u32 *p = port_events + offset;
    return p[0] == ((PAL_IDX_PORT << 16) | index) &&
        p[1] == ((PAL_G_PORT << 16) | ((color >> 8) & 255)) &&
        p[2] == ((PAL_R_PORT << 16) | (color >> 16)) &&
        p[3] == ((PAL_B_PORT << 16) | (color & 255));
}
const u8 *v86_bios_real_lowmem(void) { return bios; }
int np2_detect(void) { return 1; }
int pgalloc_range_has_ram(u32 first, u32 end) { return 0; }
void cpu_delay_us(u32 us) { ++tick_count; }
#else
GfxCounters gfx_counters;
int gfx_current_height, gfx_flip_enabled, gfx_display_page;
/* This raw-v1 probe never requests DRAW. Its native entries are link-only. */
const struct native_ops pegc_native_ops;
void pegc_draw_release(void *ctx) { __builtin_trap(); }
const GfxBackendV2 pegc_backend_v2;
volatile u32 tick_count;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];
struct ledger_surface *ledger_surface_find(u32 backend, u32 role)
{
    return backend == LEDGER_SF_PEGC && role == LEDGER_ROLE_DISPLAY ? ledger_surfaces : 0;
}
int ledger_surface_create(const struct ledger_surface *sf, u32 *sid)
{
    ledger_surfaces[0] = *sf;
    return 1;
}
int ledger_surface_release(u32 sid) { return sid == 0; }
int pgalloc_range_has_ram(u32 first, u32 end) { return 0; }
const u8 *v86_bios_real_lowmem(void) { return bios; }
static int emulator = 1;
int np2_detect(void) { return emulator; }
int con_sink_is_enabled(void) { return 0; }
void console_hw_cursor_enable(void) { ++cursors; }
void cpu_delay_us(u32 us) { ++tick_count; }
int serial_gate_active(void) { return 0; }
static int same(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}
void serial_puts_polled(const char *s)
{
    if (same(s, "[pegc] alias=")) ++alias_logs;
    if (same(s, "[pegc] enter 09a8=")) ++enter_log;
}
void kprintf(u8 attr, const char *fmt, ...)
{
    const char *prefix = "[pegc] %s ";
    while (*prefix && *fmt == *prefix) { ++fmt; ++prefix; }
    if (!*prefix) {
        va_list args;
        va_start(args, fmt);
        const char *tag = va_arg(args, const char *);
        if (same(tag, "exit ")) ++exit_log;
        va_end(args);
    }
}
void *kmemset(void *p, int value, u32 len)
{
    if (p == display[s_window_base == PEGC_LINEAR_ALT_BASE])
        restored = display[connected][PEGC_ALIAS_OFFSET] == 0x73 &&
                   display[!connected][PEGC_ALIAS_OFFSET] == 0x47;
    for (u32 i = 0; i < len; ++i) ((u8 *)p)[i] = value;
    return p;
}
void *kmemcpy(void *dst, const void *src, u32 len)
{
    for (u32 i = 0; i < len; ++i) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}
static PaletteEntry palette[16];
const PaletteEntry *palette_get_all(void) { return palette; }
void palette_shadow_set(int idx, u8 r, u8 g, u8 b) { }
int gfxsync_bind(const char *key, const GfxSyncTarget *target, GfxSyncCtx **out)
{
    *out = (GfxSyncCtx *)target->va;
    return 0;
}
int gfxsync_mode(const GfxSyncCtx *ctx) { return GFXSYNC_SHADOW; }
void gfxsync_unbind(GfxSyncCtx *ctx) { }
int gfx2_sync_publish(u32 kind, u32 head, GfxSyncCtx *ctx) { return 0; }

static unsigned resets;
void pc98_splash_raster_reset(void) { ++resets; }
static int exercise(unsigned alt)
{
    bank = 9;
    connected = alt;
    for (u32 i = 0; i < sizeof(display[0]); ++i)
        display[0][i] = display[1][i] = 0x47;
    display[alt][PEGC_ALIAS_OFFSET] = 0x73;
    bios[PEGC_BIOS_ARCH_FLAG] = PEGC_BIOS_ARCH_EXTGFX;
    bios[PEGC_BIOS_MODE_FLAG] = PEGC_BIOS_MODE_EXTGFX;
    s_probed = s_probe_ok = s_hw_ok = 0;
    s_boot_recorded = 0;
    hsync = PEGC_HSYNC_24KHZ;
    s_window_base = PEGC_LINEAR_BASE;
    s_bb_phys = (u32)(uptr)shadow;
    gfx_counters = (GfxCounters){0};
    palette_writes = cursors = sync_writes = state_selects = status_reads = 0;
    alias_logs = enter_log = exit_log = restored = bank_accesses = 0;
#ifdef TEST_BOOT_SYNC
    if (!emulator) {
        if (pegc_probe() || !s_hw_ok || !s_boot_recorded ||
            s_boot_hsync != PEGC_HSYNC_24KHZ || sync_writes || s_active) return 5;
        return 0;
    }
#endif
    if (!pegc_probe() || bank || bank_accesses != 1 + alt ||
        s_window_base != (alt ? PEGC_LINEAR_ALT_BASE : PEGC_LINEAR_BASE)) return 1;
    bank_accesses = 0;
    resets = 0;
    gfx_backend_pegc.init();
    if (resets != 1 || !s_active || linear != PEGC_LINEAR_ON || packed != PEGC_PIXFMT_PACKED ||
        palette_writes != 256 || !restored) return 1;
    int x = 3, y = 2, width = 9, height = 3;
    for (u32 i = 0; i < sizeof(shadow); ++i) shadow[i] = 1 + i % 253;
    if (gfx_backend_pegc.present_rect(x, y, width, height) ||
        gfx_backend_pegc.present_rect(-width, y, width, height) >= 0) return 1;
    for (unsigned row = 0; row < PEGC_HEIGHT_480; ++row)
        for (unsigned col = 0; col < PEGC_PITCH; ++col) {
            unsigned off = row * PEGC_PITCH + col;
            u8 expect = row >= y && row < y + height && col >= x && col < x + width
                ? shadow[off] : 0;
            if (display[alt][off] != expect || display[!alt][off] != 0x47) return 1;
        }
    gfx_backend_pegc.shutdown();
    if (resets != 2 || bad_io || s_active || linear != PEGC_LINEAR_OFF || cursors != 1 ||
        gfx_current_height != GFX_HEIGHT || sync_writes != 2 ||
        hsync_writes[0] != PEGC_HSYNC_31KHZ || hsync_writes[1] != PEGC_HSYNC_24KHZ) return 1;
#ifdef KDEBUG_MEASURE
    if (bank || bank_accesses != 1 || alias_logs != 1 || enter_log != 1 || exit_log != 1 ||
        state_selects != 16 || gfx_counters.commits != 1 ||
        gfx_counters.present_bytes != width * height ||
        !gfx_counters.io_accesses || pegc_gdc_fifo_timeouts || pegc_vsync_timeouts) return 2;
#else
    if (bank || bank_accesses || alias_logs || enter_log || exit_log || state_selects != 4 ||
        gfx_counters.commits || gfx_counters.present_bytes || gfx_counters.io_accesses) return 3;
#endif
    return 0;
}

#ifdef KDEBUG_MEASURE
/* Both candidate windows alias the selected bank on this board. The preference
 * determines which candidate wins the real probe and receives the stripes. */
static int check_diagnostic_modes(void)
{
    mirrored = 1;
    s_sys16m_ram = 0;
    for (unsigned alt = 0; alt < 2; ++alt) {
        gfx_diag_altwin = alt;
        u8 saved = display[connected][PEGC_ALIAS_OFFSET];
        if (!pegc_linear_selftest() || display[connected][PEGC_ALIAS_OFFSET] != saved ||
            s_window_base != (alt ? PEGC_LINEAR_ALT_BASE : PEGC_LINEAR_BASE)) return 4;
    }
    gfx_diag_stripes = 1;
    u32 start = tick_count;
    pegc_diag_stripes();
    if (tick_count - start < PEGC_DIAG_SECONDS * PIT_HZ) return 4;
    for (unsigned y = 0; y < PEGC_HEIGHT_480; ++y)
        for (unsigned x = 0; x < PEGC_PITCH; ++x)
            if (display[1][y * PEGC_PITCH + x] != (x / 16 % 16)) return 4;
    return 0;
}
#endif

void _start(void)
{
#ifdef TEST_BOOT_SYNC
    emulator = 0;
    int rc = exercise(0);
    emulator = 1;
    if (!rc) rc = exercise(0);
#else
    int rc = exercise(0);
#endif
    if (!rc) rc = exercise(1);
    if (!rc) {
        u32 size = port_count * sizeof(port_events[0]);
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(port_events), "d"(size) : "memory");
    }
#ifdef KDEBUG_MEASURE
    if (!rc) rc = check_diagnostic_modes();
#endif
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
#endif
