#include "gfx_dirty.h"
#include "gfx_hal.h"
#include "gfx_present_contract.h"
#include "display_restore.h"

enum { ROWS = 2 };
static u8 client[GVRAM_PLANES][ROWS * GFX_BPL];
static u8 pages[2][GVRAM_PLANES][ROWS * GFX_BPL];
u8 *bb_b = client[0], *bb_r = client[1], *bb_g = client[2], *bb_i = client[3];
int gfx_current_height = ROWS, gfx_flip_enabled = 1, gfx_display_page, vram_scroll_y;
DirtyRectQueue dirty_queue, prev_dirty;
GfxCounters gfx_counters;
static int flips, bad, waits;

u8 *display_planar_plane(unsigned index) { return pages[gfx_display_page ^ 1][index]; }
void display_flip_pages(int display, int access)
{
    if (display != (flips + 1) % 2 || access != (display ^ 1)) bad = 1;
    ++flips;
}
void display_wait_vsync(void) { ++waits; }
int v1_bridge_begin(u32 role, u32 access) { return 0; }
void v1_bridge_end(u32 role, u32 access, u32 fence) {}

#ifdef GFX_MEASURE_DIAG
#include "platform_gfx_init.h"
GfxBackend gfx_backend_pc98;
GfxBackend *g_backend = &gfx_backend_pc98;
void serial_puts_polled(const char *s) {}
static u32 clock_reads;
int sys_time_now(u32 *lo, u32 *hi) { *lo = ++clock_reads; *hi = 0; return 0; }
static int reports, variant, pass;
static int timing, span_count, prepare_us, copy_us;
static int pixel_minimum, undercount;
static i32 observe(u32 op, void *buf, u32 size)
{
    if (op != GFX_TRACE_EVENT) return GFX_TRACE_NORMAL;
    const struct gfx_trace_event *e = buf;
    if (timing) {
        if (e->kind == GFX_S1_COST) {
            span_count = e->y;
            prepare_us = e->w;
            copy_us = e->bytes;
        }
        return 0;
    }
    if (e->kind == GFX_S1_PLANE_TOTALS) {
        if (variant) {
            int all = variant == 1 || (!pass && variant >= 5);
            int other = all ? 4 : (variant == 2 || variant == 5) ? 2 : 0;
            int last = all ? 4 : (variant == 4 || variant == 7) ? 1 : 2;
            if (e->h < pixel_minimum) undercount = 1;
            if (e->x != other || e->y != other || e->w != other || e->h != last ||
                e->detail != (u32)(gfx_display_page ^ 1)) bad = 5;
            reports++;
            return 0;
        }
        int bytes = reports < 2 ? 4 : ROWS * GFX_BPL;
        if (e->detail != (reports == 0) || e->x != bytes || e->y != bytes ||
            e->w != bytes || e->h != bytes || e->frame != (u32)reports + 1) bad = 4;
        reports++;
    }
    return 0;
}
struct kdebug kdebug = {.ops.dbg_call = observe};
#endif

void _start(void)
{
    for (unsigned p = 0; p < GVRAM_PLANES; ++p)
        for (unsigned i = 0; i < sizeof(client[0]); ++i)
            client[p][i] = p + i + 1;
    /* One partial rectangle, then only retained history on the other page. */
    gfx_dirty_add(&dirty_queue, GFX_WIDTH, ROWS, 32, 1, 32, 1);
    gfx_planar_present_dirty(0);
    if (prev_dirty.count != 1 || dirty_queue.count || flips != 1) bad = 1;
    gfx_planar_present_dirty(1);
    if (prev_dirty.count || dirty_queue.count || flips != 2) bad = 1;
    for (unsigned page = 0; page < 2; ++page)
        for (unsigned p = 0; p < GVRAM_PLANES; ++p)
            for (unsigned i = 0; i < sizeof(client[0]); ++i) {
                u8 expected = (i >= GFX_BPL + 4 && i < GFX_BPL + 8) ? client[p][i] : 0;
                if (pages[page][p][i] != expected) bad = 1;
            }
    gfx_planar_present_dirty(1); /* empty */
    if (flips != 2 || gfx_counters.commits != 2 || waits) bad = 1;
    gfx_flip_enabled = 0;
    gfx_dirty_add(&dirty_queue, GFX_WIDTH, ROWS, 0, 0, GFX_WIDTH, ROWS);
    gfx_planar_present_dirty(1); /* full, no flip */
    if (flips != 2 || waits != 1 || gfx_counters.commits != 3) bad = 1;
    for (unsigned p = 0; p < GVRAM_PLANES; ++p)
        for (unsigned i = 0; i < sizeof(client[0]); ++i)
            if (pages[1][p][i] != client[p][i]) bad = 1;
    unsigned rc = bad ? 1 : 0;
#ifdef KDEBUG_MEASURE
    if (!rc && (gfx_counters.present_bytes != GVRAM_PLANES * (8 + ROWS * GFX_BPL) ||
                gfx_counters.io_accesses != 4)) rc = 2;
#else
    if (!rc && (gfx_counters.present_bytes || gfx_counters.io_accesses)) rc = 3;
#endif
#ifdef GFX_MEASURE_DIAG
    if (reports != 3 || bad == 4) rc = 4;
    gfx_flip_enabled = 1;
    vram_scroll_y = 1;
    for (variant = 1; variant <= 7; variant++) {
        platform_gfx_s1_session(1 | variant << 8);
        gfx_dirty_add(&dirty_queue, GFX_WIDTH, ROWS, GFX_WIDTH-32, 1, 32, 1);
        for (pass = 0; pass < 2; pass++) {
            for (int p = 0; p < 4; p++)
                for (int x = GFX_BPL-4; x < GFX_BPL; x++)
                    pages[gfx_display_page^1][p][x] = client[p][GFX_BPL+x];
            pages[gfx_display_page^1][3][GFX_BPL-1] ^= 1;
            /* Independent PRE/CLIENT pixel evidence at the changed byte. */
            pixel_minimum = 0;
            if (pages[gfx_display_page^1][3][GFX_BPL-1] != client[3][ROWS*GFX_BPL-1])
                pixel_minimum = variant == 4 || variant == 7 ? 1 : 2;
            gfx_planar_present_dirty(0);
            if (pages[gfx_display_page][3][GFX_BPL-1] != client[3][ROWS*GFX_BPL-1]) bad = 5;
        }
        platform_gfx_s1_session(0);
    }
    if (!rc && undercount) rc = 9;
    if (!rc && (bad || reports != 17)) rc = 5;
    timing = 1;
    for (variant = 0; variant <= 7; variant++) {
        platform_gfx_s1_session(GFX_S1_TIMING | variant << 8);
        u32 reads = clock_reads;
        gfx_dirty_add(&dirty_queue, GFX_WIDTH, ROWS, 0, 1, 32, 1);
        gfx_planar_present_dirty(0);
        if (!rc && (clock_reads - reads != 6 || prepare_us || copy_us)) rc = 6;
        platform_gfx_s1_session(0);
    }
    /* A one-byte mismatch yields one isolated copy. All the row scanning is preparation. */
    dirty_queue.count = prev_dirty.count = 0;
    platform_gfx_s1_session(GFX_S1_BREAKDOWN | 7 << 8);
    for (int p = 0; p < 4; p++)
        for (int x = 0; x < 4; x++)
            pages[gfx_display_page^1][p][x] = client[p][GFX_BPL+x];
    pages[gfx_display_page^1][3][3] ^= 1;
    gfx_dirty_add(&dirty_queue, GFX_WIDTH, ROWS, 0, 1, 32, 1);
    /* Previous-only is required to exercise PREV_BYTE's sparse path. */
    prev_dirty = dirty_queue;
    dirty_queue.count = 0;
    gfx_planar_present_dirty(0);
    if (!rc && (span_count != 1 || copy_us != 1 || prepare_us != 5)) rc = 7;
    platform_gfx_s1_session(0);
    platform_gfx_s1_session(4 << 8); /* external byte method, no trace */
    gfx_dirty_add(&dirty_queue, GFX_WIDTH, ROWS, 0, 1, 32, 1);
    for (int p = 0; p < 4; p++)
        for (int x = 0; x < 4; x++)
            pages[gfx_display_page^1][p][x] = client[p][GFX_BPL+x];
    pages[gfx_display_page^1][3][3] ^= 1;
    u32 reads = clock_reads, bytes_before = gfx_counters.present_bytes;
    gfx_planar_present_dirty(0);
    if (!rc && (clock_reads != reads || gfx_counters.present_bytes - bytes_before != 1 ||
                pages[gfx_display_page][3][3] != client[3][GFX_BPL+3])) rc = 8;
#endif
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
