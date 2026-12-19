#include "mode_endpoint.h"
#include "appslot.h"
#include "redir_access.h"
#include "session.h"

struct parent_image {
    u32 color, dp, wp, saved, draw;
    struct gfx2_rect dirty;
};

static const struct parent_image parent = {0x173, 1, 0, 3, 7, {2, 3, 4, 5}};
static struct parent_image live, saved;
static const struct parent_image *restoring;
static u32 stop_calls, drop_calls, restore_calls, sid_at_restore, published_sid;
static u32 child_refs_at_restore, parent_refs_at_publish;
static const GfxMode old_mode = {.hw_mode = 1, .width = 640, .height = 400};
static GfxBackend old_v1 = {.selected_mode = &old_mode};
static int published_parent;
static AppSlot child = {.exec_gen = 7};

struct gfx2_adapter *gfx2_active(void) { return &adapter; }
int appslot_gfx_owner(void) { return APP_ID_MIN; }
int con_sink_is_enabled(void) { return 1; }
AppSlot *appslot_get(int id) { return id == APP_ID_MIN ? &child : NULL; }
int caller_access_get_user(struct caller_access *caller)
{
    *caller = (struct caller_access){.origin = CALLER_USER, .app_id = APP_ID_MIN};
    return 1;
}
static int gfx_started;
int shutdown_display(bool started) { __builtin_trap(); }

#include GFX2_LEAVE_BODY

static int restore(const GFX2_ModeInfo *mode, const struct gfx2_surf *scan)
{
    ++restore_calls;
    sid_at_restore = adapter.head[0].scan_sid;
    child_refs_at_restore = gfx2_surfs[NEXT_SCAN].scan_ref;
    if (mode->id != 1 || scan->sid != PARENT_SCAN) return OS32_ERR_INVAL;
    live = *restoring; /* device applies the supplied parent image */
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

static int capture_parent(void **image)
{
    if (adapter.head[0].scan_sid != OLD_SCAN) return OS32_ERR_IO;
    saved = live;
    *image = &saved;
    return 0;
}

static int stop(void)
{
    stop_calls++;
    return 0;
}

static int start_child(u32 mode)
{
    live = (struct parent_image){0};
    return gfx2_mode_set(0, 0, 1, mode, NEXT_SCAN);
}

static int restore_parent(void *image)
{
    if (image != &saved || drop_calls || stop_calls != 2) return OS32_ERR_IO;
    restoring = image;
    mode_issue = restore;
    scan_changed = observe_binding;
    return gfx2_head_restore_v1(&adapter, 0);
}

static void drop(void *image) { drop_calls++; }
static void console(void) { __builtin_trap(); }

static int mismatch(u32 mode) { return 1; }

static int trial(void)
{
    const struct gfx2_session_ops ops = {capture_parent, stop, start_child, restore_parent, drop, console, mismatch};
    init_scans();
    live = parent;
    if (gfx2_mode_set(0, 0, 1, 1, OLD_SCAN) ||
        gfx2_session_start(&ops, APP_ID_SHELL, APP_ID_MIN, child.exec_gen, 2)) return 3;
    gfx2_surfs[PARENT_SCAN] = gfx2_surfs[OLD_SCAN];
    gfx2_surfs[PARENT_SCAN].sid = PARENT_SCAN;
    gfx2_surfs[PARENT_SCAN].flags = GFX2_SF_ALIAS;
    gfx2_surfs[PARENT_SCAN].role = GFX2_ROLE_DISPLAY;
    adapter.v1 = &old_v1;
    if (gfx2_display_leave(0) || gfx2_display_leave(0) || stop_calls != 2 ||
        restore_calls || drop_calls ||
        publications != 2 || adapter.head[0].scan_sid != NEXT_SCAN) return 2;

    if (gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, child.exec_gen) != 1 ||
        gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, child.exec_gen) ||
        stop_calls != 2 || restore_calls != 1 || drop_calls != 1 ||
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
