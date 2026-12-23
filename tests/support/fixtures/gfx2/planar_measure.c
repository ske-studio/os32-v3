#include "v2/layer_private.h"
#include "gfx_dirty.h"
#include "gfx_hal.h"
#include "gfx_present_contract.h"
#include "display_restore.h"
#include "v2/gfx2_int.h"

int gfx2_planar_bound(void) { return 0; }
struct gfx2_adapter *gfx2_active(void) { return NULL; }

int layer_repaint(struct layer_head *h, const GXRect *r) { __builtin_trap(); }

enum { ROWS = 2 };
static u8 client[GVRAM_PLANES][ROWS * GFX_BPL];
static u8 pages[2][GVRAM_PLANES][ROWS * GFX_BPL];
u8 *bb_b = client[0], *bb_r = client[1], *bb_g = client[2], *bb_i = client[3];
int gfx_current_height = ROWS, gfx_flip_enabled = 1, gfx_display_page, vram_scroll_y;
DirtyRectQueue dirty_queue, prev_dirty;
GfxCounters gfx_counters;
static int flips, bad, waits;

#ifdef GFX_MEASURE_DIAG
static const struct gfx_trace_event expected_planes[] = {
    {.x = 32, .y = 1, .w = 32, .h = 1, .bytes = 4, .detail = 1},
    {.x = 32, .y = 1, .w = 32, .h = 1, .bytes = 4, .detail = 0},
    {.x = 0, .y = 0, .w = GFX_WIDTH, .h = ROWS, .bytes = ROWS * GFX_BPL, .detail = 0},
};
static unsigned planes_seen, plane_bytes;
static int bad_plane;

static i32 observe(u32 op, void *buf, u32 size)
{
    if (op != GFX_TRACE_EVENT) return GFX_TRACE_NORMAL;
    const struct gfx_trace_event *event = buf;
    if (size != sizeof(*event)) {
        bad_plane = 1;
        return GFX_TRACE_NORMAL;
    }
    if (event->kind == GFX_TRACE_PLANE) {
        if (planes_seen >= sizeof(expected_planes) / sizeof(expected_planes[0])) {
            bad_plane = 1;
        } else {
            const struct gfx_trace_event *expected = &expected_planes[planes_seen++];
            if (event->x != expected->x || event->y != expected->y ||
                event->w != expected->w || event->h != expected->h ||
                event->bytes != expected->bytes || event->detail != expected->detail)
                bad_plane = 1;
            plane_bytes += event->bytes;
        }
    }
    return GFX_TRACE_NORMAL;
}
struct kdebug kdebug = {.ops.dbg_call = observe};
#endif

u8 *display_planar_plane(unsigned index)
{
    return pages[gfx_flip_enabled ? gfx_display_page ^ 1 : 0][index];
}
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
    if (gfx_planar_present_dirty(0)) bad = 1;
    if (prev_dirty.count != 1 || dirty_queue.count || flips != 1) bad = 1;
    if (gfx_planar_present_dirty(1)) bad = 1;
    if (prev_dirty.count || dirty_queue.count || flips != 2) bad = 1;
    for (unsigned page = 0; page < 2; ++page)
        for (unsigned p = 0; p < GVRAM_PLANES; ++p)
            for (unsigned i = 0; i < sizeof(client[0]); ++i) {
                u8 expected = (i >= GFX_BPL + 4 && i < GFX_BPL + 8) ? client[p][i] : 0;
                if (pages[page][p][i] != expected) bad = 1;
            }
    if (gfx_planar_present_dirty(1) >= 0) bad = 1; /* empty */
    if (flips != 2 || waits) bad = 1;
    gfx_flip_enabled = 0;
    gfx_dirty_add(&dirty_queue, GFX_WIDTH, ROWS, 0, 0, GFX_WIDTH, ROWS);
    if (gfx_planar_present_dirty(1)) bad = 1; /* full, no flip */
    if (flips != 2 || waits != 1) bad = 1;
    for (unsigned p = 0; p < GVRAM_PLANES; ++p)
        for (unsigned i = 0; i < sizeof(client[0]); ++i)
            if (pages[0][p][i] != client[p][i]) bad = 1;
    unsigned rc = bad ? 1 : 0;
#ifdef KDEBUG_MEASURE
    if (!rc && (gfx_counters.present_bytes != GVRAM_PLANES * (8 + ROWS * GFX_BPL) ||
                gfx_counters.commits != 3 || gfx_counters.io_accesses != 4)) rc = 2;
#else
    if (!rc && (gfx_counters.commits || gfx_counters.present_bytes || gfx_counters.io_accesses)) rc = 3;
#endif
#ifdef GFX_MEASURE_DIAG
    if (!rc && (bad_plane || planes_seen != sizeof(expected_planes) / sizeof(expected_planes[0]) ||
                plane_bytes * GVRAM_PLANES != gfx_counters.present_bytes)) rc = 4;
#endif
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
