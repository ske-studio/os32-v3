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
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
