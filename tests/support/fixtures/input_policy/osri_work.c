#include "pc98.h"
#include "sys/hal/gfx/gfx_internal.h"
static u16 attributes[TVRAM_COLS * TVRAM_ROWS];
#define P2V_IO(address) ((void)(address), attributes)
#include "sys/platform/pc98/video/backend_pc98_osri.c"
#include "io_clock.h"
#include "boot_splash.h"
#include "platform_splash.h"
#include "vfs.h"
#include "pegc.h"
#include "sys/platform/pc98/video/planar_native.h"
#include "sys/hal/gfx/pc98_display.h"

unsigned input_test_irq;
volatile u32 kctx_irq_depth, tick_count;
int gfx_current_height = GFX_HEIGHT, gfx_flip_enabled;
static struct SplashRaster raster = {.checked = 1, .dynamic_ok = 1};
static struct OsriImage image;
static struct PlV2Plan plan;
static u16 saved_text[OSRI_TEXT_CELLS];
static unsigned frames, serviced, bad, cleared, presented;
static unsigned sample, writes, row_writes, selected;
static int legacy;
/* Table model: first rise at 10 us. Each clock read advances one us.
 * jump_at simulates an IRQ just before CLI, wake_at during the open wait. */
static unsigned period, high, den, full, reads, rises, polls, indices;
static unsigned wake_at, wake_to, end_cli, end_reads;
static unsigned lost_fall, no_h, jump_at, jump_to, high_seen;
static unsigned ports[900], values[900], times[900];
static u8 dac[16][3], shadow[16][3];
static struct gfx2_adapter adapter;
static struct pc98_planar_ctx context;
static u8 plane[GFX_PLANE_SZ], pixels[4 * GFX_PLANE_SZ];
int gfx_display_page, vram_scroll_y;
u32 gfx2_pal[256];
int gfx2_planar_bound(void) { return 1; }
struct gfx2_adapter *gfx2_active(void) { return &adapter; }
u8 *display_planar_plane(unsigned i) { return plane; }
void pc98_select_origin(int y, int height, int page) {}
int planar_apply_palette(void *p, u32 first, u32 n, const u32 *rgb) { ++bad; return 0; }
int legacy_run(u32 op, const PC98Args *args);
void palette_shadow_set(int i, u8 r, u8 g, u8 b)
{
    if (input_test_irq) ++bad;
    shadow[i][0] = r; shadow[i][1] = g; shadow[i][2] = b;
}
void display_palette4_write(int i, u8 r, u8 g, u8 b)
{
    outp(PAL_IDX_PORT, i);
    outp(PAL_G_PORT, g & 15);
    outp(PAL_R_PORT, r & 15);
    outp(PAL_B_PORT, b & 15);
}

static unsigned lines(unsigned n) { return n * 100000 / den; }
static void restart(void)
{
    sample = writes = polls = indices = rises = high_seen = 0;
    wake_at = wake_to = end_cli = end_reads = 0;
    no_h = lost_fall = jump_at = jump_to = 0;
}
static unsigned status(unsigned port)
{
    if (port == PEGC_HSYNC_PORT) {
        ++reads;
        return den == 3147;
    }
    ++polls;
    if (input_test_irq && ((wake_to && sample >= wake_to && !high_seen) ||
        (jump_to && sample == jump_to + 1))) ++end_reads;
    unsigned pos = (sample + period - 10) % period;
    unsigned v = pos < high;
    if (v && !high_seen) ++rises;
    high_seen = v;
    if (lost_fall && input_test_irq && v) return 0;
    return (v ? GDC_STAT_VSYNC : 0) | (!no_h && (sample & 1) ? GDC_STAT_HBLANK : 0);
}

static void record(unsigned port, unsigned value)
{
    if (port == GDC_ACCESS_PAGE) return;
    if (!input_test_irq || writes >= 900 || value > 15) { ++bad; return; }
    ports[writes] = port;
    times[writes] = sample;
    values[writes++] = value;
    if (port == PAL_IDX_PORT) { ++indices; selected = value; }
    else if (port == PAL_R_PORT) dac[selected][0] = value;
    else if (port == PAL_G_PORT) dac[selected][1] = value;
    else if (port == PAL_B_PORT) dac[selected][2] = value;
    else ++bad;
}

static u8 palette[OSRI_COLORS];

static int key = -1;
/* Boot uses a 50 Hz display and a 100 Hz clock. */
static enum { VIEWER, FIXED, DYNAMIC, LOGO, STILL } mode;
static int injected_key;
static unsigned inject_tick, shutdowns, releases;
int platform_splash_begin(void) { return 0; }
void platform_splash_clear(u8 color) {}
void platform_splash_fill_rect(int x, int y, int w, int h, u8 color) {}
void platform_splash_clear_pages(void) { ++cleared; }
int gfx_is_started(void) { return 1; }
int shutdown_display(bool started) { if (started) ++shutdowns; return 0; }
void tvram_clear(void) {}
void palette_init(void) {}
void kprintf(u8 attr, const char *fmt, ...) {}
int gfx_kernel_framebuffer(struct gfx_kernel_fb *fb) { return 0; }
int vfs_stat(const char *path, OS32_Stat *st) { return mode >= LOGO; }
int osri_load(const char *path, struct gfx_kernel_fb *fb, struct OsriImage *dst)
{
    dst->count = mode == DYNAMIC;
    return 0;
}
static void boot_frame(void)
{
    tick_count += 2;
    if (tick_count == inject_tick) key = injected_key;
}
static int logo_probe(GFX_RasterPalTable *table);
void gfx_present_raster(GFX_RasterPalTable *table)
{
    if (mode == LOGO && !inject_tick && tick_count <= 200 && logo_probe(table)) ++bad;
    boot_frame();
}
int platform_splash_wait_frame(u32 end) { boot_frame(); return 0; }
int __real_pl_v2_frame(struct SplashRaster *, const struct OsriImage *, const struct PlV2Plan *);
int __wrap_pl_v2_frame(struct SplashRaster *s, const struct OsriImage *im, const struct PlV2Plan *p)
{
    if (mode == VIEWER) return __real_pl_v2_frame(s, im, p);
    boot_frame();
    return PL_FRAME_OK;
}

static int boot_probe(void)
{
    raster.total_lines = 500;
    raster.line_num_us = 40;
    raster.line_den = 1;
    for (mode = FIXED; mode <= STILL; ++mode) {
        raster.dynamic_ok = mode != STILL;
        for (unsigned test = 0; test < (mode == DYNAMIC ? 6u : 5u); ++test) {
            tick_count = sample = cleared = shutdowns = releases = 0;
            key = test == 1 ? 'a' : -1;
            unsigned deadline = mode >= LOGO ? 300 : 800;
            inject_tick = test == 2 ? 40 : test == 5 ? 240 : test >= 3 ? deadline : 0;
            injected_key = test == 4 ? 'a' : 0x100 | OSRI_ESC_ASCII;
            boot_splash();
            unsigned expected = inject_tick ? inject_tick : deadline;
            if (bad || tick_count != expected || key != (test == 4 ? 'a' : -1) ||
                cleared != 1 || shutdowns != 1 ||
                releases != (mode >= LOGO ? 0u : mode == DYNAMIC ? 2u : 1u))
                return 10 * mode + test;
        }
    }
    return 0;
}

void *kmalloc(u32 bytes)
{
    if (bytes == sizeof image) return &image;
    return bytes == sizeof plan ? (void *)&plan : saved_text;
}
void kfree(void *p) { (void)p; ++releases; }
struct SplashRaster *__wrap_pc98_splash_raster_state(void) { return &raster; }
int __wrap_pl_run_timing(const struct SplashRaster *s) { return s != &raster; }
int sys_time_now(u32 *lo, u32 *hi) {
    if (legacy && input_test_irq && jump_at && sample >= jump_at) {
        sample = jump_to;
        jump_at = 0;
    }
    if (legacy && !input_test_irq && wake_at && sample >= wake_at) {
        sample = wake_to;
        wake_at = 0;
    }
    if (legacy && wake_to && sample >= wake_to && input_test_irq && !high_seen) ++end_cli;
    *lo = sample;
    if (legacy) ++sample;
    *hi = 0;
    return 0;
}
enum boundary_input { EMPTY, ESCAPE, ABORT, EXTEND };
static enum boundary_input boundary;
int gfx_osri_poll_abort(int caller)
{
    (void)caller;
    return (!image.count && frames == 3) || (boundary == ABORT && serviced) ||
           (boundary == EXTEND && serviced == 2);
}
int con_sink_is_enabled(void) { return 0; }
int input_trygetrawkey(void) { return -1; }
int input_peekkey(void) { return key; }
int input_trygetkey(void) { int ch = key; key = -1; return ch; }
void palette_set(int i, u8 r, u8 g, u8 b) { palette[i] = r; (void)g; (void)b; }
void palette_get(int i, u8 *r, u8 *g, u8 *b) {
    if (!legacy) { *r = *g = *b = palette[i]; return; }
    *r = shadow[i][0]; *g = shadow[i][1]; *b = shadow[i][2];
}
void gfx_add_dirty_rect(int x, int y, int w, int h)
{ if (x || y || w != GFX_WIDTH || h != GFX_HEIGHT) ++bad; }
void gfx_present_nosync(void) { ++presented; }
void gfx_clear_planar_pages(u32 size) { if (size == GFX_PLANE_SZ) ++cleared; }
static void service(void)
{
    if (input_test_irq || frames != raster.frame) ++bad;
    ++serviced;
    if (serviced == 1 && boundary == ESCAPE) key = OSRI_ESC_ASCII;
    if (serviced == 1 && boundary == EXTEND) key = 'a';
    ++tick_count;
}

/* The GDC supplies one new VSYNC then 400 pairs of HBLANK edges.
 * The planner and raster player perform the actual port writes. */
unsigned osri_status(unsigned port)
{
    if (legacy) return status(port);
    if (mode != VIEWER) {
        if (!(sample++ & 1)) return 0;
        if (mode == DYNAMIC && sample > 2) boot_frame();
        return GDC_STAT_VSYNC;
    }
    if (port != GDC_GFX_STAT) __builtin_trap();
    unsigned length = image.count ? 5 + 2 * SPLASH_RASTER_VISIBLE_LINES : 2;
    unsigned phase = sample++ % length;
    if (!phase) {
        if (++frames != serviced || frames > 3 || input_test_irq) __builtin_trap();
        if (!presented || attributes[0] || palette[1]) ++bad;
    }
    if (phase == 1 || (image.count && (phase == 2 || phase == 3)))
        return GDC_STAT_VSYNC;
    return phase >= 5 && (phase - 5) % 2 ? GDC_STAT_HBLANK : 0;
}

void osri_out(unsigned port, unsigned value)
{
    if (legacy) { record(port, value); return; }
    if (mode != VIEWER) return;
    if (port == GDC_ACCESS_PAGE) return;
    unsigned pos = writes++ % (image.count ? 68 : 64);
    if (pos < 64) {
        const unsigned ports[] = {PAL_IDX_PORT, PAL_G_PORT, PAL_R_PORT, PAL_B_PORT};
        if (port != ports[pos % 4] || value != (pos % 4 ? 0 : pos / 4)) ++bad;
    } else {
        const unsigned ports[] = {PAL_IDX_PORT, PAL_G_PORT, PAL_R_PORT, PAL_B_PORT};
        const unsigned values[] = {4, 2, 1, 3};
        if (!input_test_irq || port != ports[pos - 64] || value != values[pos - 64]) ++bad;
        ++row_writes;
    }
    if (port == PAL_IDX_PORT) selected = value;
    else if (selected >= OSRI_COLORS) ++bad;
}
static int table_probe(struct SplashRaster *s);
int probe(void)
{
    if (idle_work_register(service)) return 1;
    raster.total_lines = SPLASH_RASTER_VISIBLE_LINES;
    raster.line_num_us = SPLASH_RASTER_LINE_NUM_US;
    raster.line_den = SPLASH_RASTER_24K_DEN;
    for (unsigned dynamic = 0; dynamic < 2; ++dynamic) {
        image.count = dynamic;
        image.version = OSRI_VERSION_2;
        image.band = 1;
        image.event[0] = (struct OsriEvent){.line = 1, .index = 4, .rgb444 = 0x123};
        raster.frame = sample = writes = row_writes = 0;
        palette[1] = 7;
        attributes[0] = 0x55;
        frames = serviced = cleared = presented = 0;
        struct OsriViewRun ctl = {.duration_ms = 50, .start = tick_count};
        int rc = pc98_osri_show(&image, &ctl);
        if (rc != (dynamic ? GFX_OSRI_SHOW_DONE : GFX_OSRI_SHOW_CANCELLED) ||
            bad || frames != 3 || raster.frame != 3 || writes != 3 * (dynamic ? 68 : 64) ||
            row_writes != (dynamic ? 12 : 0) || cleared != 1 || presented != 1 ||
            attributes[0] != 0x55 || palette[1] != 7) return 2;
    }
    for (boundary = EMPTY; boundary <= EXTEND; ++boundary) {
        raster.frame = frames = serviced = sample = writes = row_writes = 0;
        struct OsriViewRun ctl = {.duration_ms = 20, .start = tick_count};
        int rc = pc98_osri_show(&image, &ctl);
        if (frames != (boundary == EXTEND ? 1u : 0u) || bad ||
            rc != (boundary == EMPTY ? OS32_ERR_AGAIN : GFX_OSRI_SHOW_CANCELLED))
            return 3 + boundary;
    }
    /* Use the player's own state, bypassing the viewer's wrapped state.
     * Disable IRQs just for lookup to skip initial mode measurement. */
    extern struct SplashRaster *__real_pc98_splash_raster_state(void);
    input_test_irq = 1;
    struct SplashRaster *s = __real_pc98_splash_raster_state();
    input_test_irq = 0;
    legacy = 1;
    int error = table_probe(s);
    legacy = 0;
    return error ? error : boot_probe();
}

static struct SplashRaster *player;
static int logo_probe(GFX_RasterPalTable *table)
{
    legacy = 1;
    restart();
    unsigned k = table->entries[0].pal_idx;
    if (!tick_count) {
        palette_shadow_set(k, 8, 0, 8);
        dac[k][0] = dac[k][2] = 8;
        dac[k][1] = 0;
    }
    unsigned expected = 0, expected_indices = 0;
    unsigned r = dac[k][0], g = dac[k][1], b = dac[k][2];
    for (int i = 0; i < table->count; ++i) {
        GFX_RasterPalEntry *next = &table->entries[i];
        unsigned changes = (r != next->r) + (g != next->g) + (b != next->b);
        expected += changes;
        expected_indices += !!changes;
        r = next->r; g = next->g; b = next->b;
    }
    int rc = pc98_splash_raster_table(player, table);
    legacy = 0;
    GFX_RasterPalEntry *e = &table->entries[99];
    return rc || input_test_irq || indices != expected_indices ||
           writes != indices + expected || dac[k][0] != e->r || dac[k][1] != e->g ||
           dac[k][2] != e->b || (!tick_count ? indices != 88 || writes != 179 :
           indices < 88 || indices > 89 || writes - indices < 90 || writes - indices > 92);
}

static int profile(struct SplashRaster *s)
{
    PC98Row pair[] = {{0,4,7,0,0}, {399,4,0,0,0}};
    unsigned fast = den == 3147;
    unsigned blank = fast ? 49 : 40, vs = fast ? 2 : 8;
    unsigned porch = fast ? 34 : 25;
    period = lines(400 + blank);
    high = lines(full ? blank : vs);
    pc98_splash_raster_reset();
    restart();
    reads = 0;
    if (pc98_raster_play(pair, 2, gfx2_pal) || reads != 1 || rises != 10 ||
        !s->dynamic_ok || s->active0_lines != (full ? 0 : porch) ||
        writes != 4 || s->frame != 1 || s->unapplied || input_test_irq) return 51;
    restart();
    lost_fall = 1;
    if (pc98_raster_play(pair, 2, gfx2_pal) || s->frame != 2 || s->dropped != 1 ||
        s->unapplied != (full ? 1 : 2) || writes != (full ? 4 : 0) ||
        rises != (full ? 2 : 1) || dac[4][0] || input_test_irq) return 52;
    restart();
    if (pc98_raster_play(pair, 2, gfx2_pal) || reads != 1 || rises != 1 ||
        writes != 4 || times[1] != times[0] || times[3] != times[2] ||
        sample != times[3] + 1 || s->frame != 3) return 53;
    restart();
    no_h = 1;
    u32 before = s->unapplied;
    if (pc98_raster_play(pair, 2, gfx2_pal) || writes != 4 || rises != 2 + full ||
        s->unapplied != before + 1 || values[1] != 7 || values[3] || dac[4][0]) return 55;

    adapter.head[0].binding.screen.ctx = &context;
    for (int i = 0; i < 4; ++i) context.saved[i] = plane;
    for (int h = 200; h <= 400; h += 200) {
        gfx_current_height = context.height = h;
        PC98Args args = {.begin = {(u32)pixels, sizeof pixels, 640, h}};
        gfx2_pal[15] = 0xffffff;
        if (legacy_run(PC98_BEGIN, &args)) return 56;
        for (unsigned m = 0; m < 8; ++m) {
            PC98Row row = {0,4,m & 1, m & 2, m & 4};
            args.raster = (PC98Raster){(u32)&row, 1};
            restart();
            unsigned size = !!m + !!row.r + !!row.g + !!row.b;
            if (legacy_run(PC98_RASTER, &args) || writes != 2 * size ||
                rises != 1 + !!m || input_test_irq || reads != 1 || bad) return 57;
            if (!m) { if (polls != 10) return 58; continue; }
            if (full ? times[0] != 12 : times[0] != 14 + high + lines(1)) return 59;
            if (times[size] < period + 10 || times[size] != period + 12) return 60;
            for (unsigned j = 0; j < writes; j += size) {
                unsigned p = j;
                if (ports[p] != PAL_IDX_PORT || values[p++] != 4) return 61;
                if (row.g && (ports[p] != PAL_G_PORT || values[p++] != (j ? 0 : row.g))) return 62;
                if (row.r && (ports[p] != PAL_R_PORT || values[p++] != (j ? 0 : row.r))) return 63;
                if (row.b && (ports[p] != PAL_B_PORT || values[p++] != (j ? 0 : row.b))) return 64;
            }
        }
        PC98Row diag[] = {{0,15,15,0,0},{h == 200 ? 398 : 399,15,0,15,0}};
        args.raster = (PC98Raster){(u32)diag, 2};
        restart();
        if (legacy_run(PC98_RASTER, &args) || legacy_run(PC98_END, NULL) ||
            bad || writes != 9 || indices != 3 || reads != 1) return 65;
        const unsigned order[] = {PAL_IDX_PORT,PAL_G_PORT,PAL_B_PORT,PAL_IDX_PORT,
            PAL_G_PORT,PAL_R_PORT,PAL_IDX_PORT,PAL_R_PORT,PAL_B_PORT};
        const unsigned data[] = {15,0,0,15,15,0,15,15,15};
        for (int i = 0; i < 9; ++i)
            if (ports[i] != order[i] || values[i] != data[i]) return 66;
        gfx2_pal[15] = 0;
    }
    for (int n = 7; n <= 16; n += n == 7 ? 1 : 8) {
        PC98Row many[16];
        for (int i = 0; i < n; ++i) many[i] = (PC98Row){2*i,i,1,2,3};
        restart();
        if (pc98_raster_play(many, n, gfx2_pal) || writes != 8*n || rises != 2 ||
            times[4*n] < period + 10 || times[writes-1] != times[4*n]) return 67;
        for (int i = 0; i < n; ++i)
            if (dac[i][0] || dac[i][1] || dac[i][2]) return 68;
    }
    unsigned limit = 8 + lines(full ? blank : vs + porch) - 2 - (200000 + den - 1)/den;
    for (unsigned restore = 0; restore <= 1; ++restore) {
        for (unsigned equal = 0; equal <= 1; ++equal) {
            restart();
            jump_at = restore ? period + 10 : full ? 10 : 11 + high;
            jump_to = restore * period + limit - 1 + equal;
            unsigned missed = equal && !restore;
            before = s->dropped;
            if (pc98_raster_play(pair, 1, gfx2_pal) || jump_at || input_test_irq ||
                writes != (missed ? 0 : 4) || rises != (missed ? 1 : 2 + restore * equal) ||
                s->dropped != before + missed || dac[4][0]) return 69;
        }
    }
    return 0;
}

static int table_probe(struct SplashRaster *s)
{
    player = s;
    PC98Row invalid[] = {{0,0,0,0,0},{1,4,0,0,0}};
    if (pc98_raster_play(invalid, 2, gfx2_pal) != OS32_ERR_INVAL || reads) return 70;
    input_test_irq = 1;
    if (pc98_raster_play(invalid, 1, gfx2_pal) != OS32_ERR_IO || !input_test_irq || reads) return 79;
    input_test_irq = 0;
    invalid[1].line = 399;
    invalid[1].g = 16;
    if (pc98_raster_play(invalid, 2, gfx2_pal) != OS32_ERR_INVAL || reads) return 71;
    for (unsigned i = 0; i < 4; ++i) {
        den = i & 1 ? 3147 : 2483;
        full = i >> 1;
        int rc = profile(s);
        if (rc) return rc;
    }
    PC98Row rows[] = {{0,4,1,0,0},{2,5,0,2,0},{4,4,1,0,3},{6,4,1,0,3}};
    restart();
    if (pc98_raster_play(rows, 4, gfx2_pal) || writes != 11 ||
        ports[5] != PAL_B_PORT || values[5] != 3 || bad) return 72;
    restart();
    jump_at = 11 + high;
    jump_to = 10 + high + lines(3);
    u32 late = s->late;
    if (pc98_raster_play(rows, 2, gfx2_pal) || s->late != late + 1 || writes != 8) return 73;
    restart();
    jump_at = 11 + high;
    jump_to = 11 + high + lines(400);
    u32 before = s->unapplied;
    if (pc98_raster_play(rows, 2, gfx2_pal) || s->unapplied != before + 1 ||
        writes != 4 || input_test_irq || end_reads) return 74;
    restart();
    wake_at = 14 + high;
    wake_to = 11 + high + lines(400);
    before = s->unapplied;
    if (pc98_raster_play(rows, 2, gfx2_pal) || s->unapplied != before + 1 ||
        writes != 4 || end_cli || end_reads || wake_at) return 78;
    GFX_RasterPalTable t = {.count=2, .entries={{0,4,17,0,0},{399,4,0,0,0}}};
    restart();
    lost_fall = 1;
    if (pc98_splash_raster_table(s, &t) || writes != 2 || dac[4][0] != 1) return 75;
    restart();
    if (pc98_splash_raster_table(s, &t) || writes != 2 || dac[4][0] || rises != 1) return 76;
    t.entries[1].line = 1;
    if (pc98_splash_raster_table(s, &t) != SPLASH_RASTER_NO_SYNC || bad) return 77;
    return 0;
}
