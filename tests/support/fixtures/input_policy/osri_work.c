#include "pc98.h"
#include "sys/hal/gfx/gfx_internal.h"
static u16 attributes[TVRAM_COLS * TVRAM_ROWS];
#define P2V_IO(address) ((void)(address), attributes)
#include "sys/platform/pc98/video/backend_pc98_osri.c"
#include "io_clock.h"
#include "boot_splash.h"
#include "platform_splash.h"
#include "vfs.h"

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
static unsigned drops, phase, red, timeout_phase;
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
void gfx_shutdown(void) { ++shutdowns; }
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
void gfx_present_raster(GFX_RasterPalTable *table) { boot_frame(); }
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
            if (tick_count != expected || key != (test == 4 ? 'a' : -1) ||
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
int sys_time_now(u32 *lo, u32 *hi) { *lo = sample; *hi = 0; return 0; }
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
void palette_get(int i, u8 *r, u8 *g, u8 *b) { *r = *g = *b = palette[i]; }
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
    if (mode != VIEWER) {
        if (!(sample++ & 1)) return 0;
        if (mode == DYNAMIC && sample > 2) boot_frame();
        return GDC_STAT_VSYNC;
    }
    if (port != GDC_GFX_STAT) __builtin_trap();
    if (legacy) {
        if (phase == timeout_phase) sample += SPLASH_RASTER_SYNC_TIMEOUT_US + 1;
        switch (phase++) {
        case 0:
            if (red) ++bad; /* Restored before waiting for the next rise. */
            ++frames;
            return 0;
        case 1: return GDC_STAT_VSYNC;
        case 2:
            if (red != 7) ++bad;
            if (frames > drops) return GDC_STAT_VSYNC;
            phase = 0;
            return 0;
        case 3: return 0;
        case 4: return GDC_STAT_VSYNC;
        default: __builtin_trap();
        }
    }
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
    if (legacy) {
        if (port == PAL_IDX_PORT) selected = value;
        if (port == PAL_R_PORT && selected == 4) red = value;
        return;
    }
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
    *s = (struct SplashRaster){.checked = 1, .dynamic_ok = 1, .high_us = 40,
        .line_num_us = 40, .line_den = 1};
    legacy = 1;
    const PC98Row row = {.line = 0, .index = 4, .r = 7};
    const u32 rgb[16] = {0};
    timeout_phase = 5;
    for (drops = 0; drops <= 4; ++drops) {
        frames = phase = sample = 0;
        int rc = pc98_raster_play(&row, 1, rgb);
        if (rc != (drops == 4 ? OS32_ERR_IO : 0) || bad || red ||
            frames != (drops == 4 ? 4 : drops + 1)) return 8;
    }
    drops = 0;
    for (timeout_phase = 1; timeout_phase <= 4; timeout_phase += 3) {
        frames = phase = sample = 0;
        if (pc98_raster_play(&row, 1, rgb) != OS32_ERR_IO ||
            frames != 1 || red || bad) return 9;
    }
    return boot_probe();
}
