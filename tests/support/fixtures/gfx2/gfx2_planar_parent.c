#include "mode_endpoint.h"
#include "expected_red.h"

struct parent_image {
    u32 color, dp, wp, saved, draw;
    struct gfx2_rect dirty;
};

static const struct parent_image parent = {0x173, 1, 0, 3, 7, {2, 3, 4, 5}};
static struct parent_image live;
static u32 restore_calls, sid_at_restore, published_sid, child_refs_at_restore, parent_refs_at_publish;
static const GfxMode old_mode = {.hw_mode = 1, .width = 640, .height = 400};
static GfxBackend old_v1 = {.selected_mode = &old_mode};
static int published_parent;

static int restore(const GFX2_ModeInfo *mode, const struct gfx2_surf *scan)
{
    ++restore_calls;
    sid_at_restore = adapter.head[0].scan_sid;
    child_refs_at_restore = gfx2_surfs[NEXT_SCAN].scan_ref;
    if (mode->id != 1 || scan->sid != PARENT_SCAN) return OS32_ERR_INVAL;
    live = parent; /* device applies the supplied parent image */
    return 0;
}

static void observe_binding(void)
{
    published_sid = adapter.head[0].scan_sid;
    parent_refs_at_publish = gfx2_surfs[PARENT_SCAN].scan_ref;
    published_parent = live.color == 0x173 && live.dp == 1 && !live.wp &&
                       live.saved == 3 && live.draw == 7 &&
                       live.dirty.x == 2 && live.dirty.y == 3 &&
                       live.dirty.w == 4 && live.dirty.h == 5;
}

static int trial(void)
{
    init_scans();
    /* The legacy restore path is an executable control for provider order.
     * Dedicated parent ownership/drop has no callback until leave is wired. */
    if (gfx2_mode_set(0, 0, 1, 1, OLD_SCAN) || gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN)) return 3;
    mode_issue = restore;
    scan_changed = observe_binding;
    gfx2_surfs[PARENT_SCAN] = gfx2_surfs[OLD_SCAN];
    gfx2_surfs[PARENT_SCAN].sid = PARENT_SCAN;
    gfx2_surfs[PARENT_SCAN].flags = GFX2_SF_ALIAS;
    gfx2_surfs[PARENT_SCAN].role = GFX2_ROLE_DISPLAY;
    adapter.v1 = &old_v1;
    if (gfx2_display_leave(0) != OS32_ERR_NOSYS || restore_calls ||
        publications != 2 || adapter.head[0].scan_sid != NEXT_SCAN) return 2;
    EXPECTED_RED("K0b/K1a parent leave: no restore, binding transfer or parent drop on NOSYS");

    if (gfx2_head_restore_v1(&adapter, 0) || restore_calls != 1 ||
        sid_at_restore != NEXT_SCAN || child_refs_at_restore != 1 ||
        published_sid != PARENT_SCAN || !published_parent || parent_refs_at_publish != 1 ||
        gfx2_surfs[NEXT_SCAN].scan_ref || publications != 3) return 4;
    return 0;
}

void _start(void)
{
    int rc = trial();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
