#include "gfx2_int.h"
#include "session.h"
#include "tests/support/fixtures/fm_control/check.h"

static struct gfx2_adapter adapter = {.heads = 1, .flags = GFX2_AF_ACTIVE};
struct gfx2_adapter *gfx2_adapter_get(u32 index) { return index ? NULL : &adapter; }
i32 gfx_screen_owner(void) { return 1; }
int gfx2_caller_get(struct gfx2_caller *c)
{
    c->app_id = 1;
    return 0;
}

struct pixels { u8 draw[2], scan[2], dirty, color; };
static struct pixels display = {{4, 5}, {1, 2}, 3, 7}, saved;
static int stops, restores, drops, console_calls, stop_rc;
static int capture(void **out) { saved = display; *out = &saved; return 0; }
static int stop(void) { stops++; return stop_rc; }
static int start(u32 mode)
{
    display = (struct pixels){{8, 8}, {8, 8}, 0, 9};
    return mode == 2 ? OS32_ERR_IO : 0;
}
static int restore(void *image)
{
    display = *(struct pixels *)image;
    restores++;
    return 0;
}
static void drop(void *image) { check(image == &saved, "wrong image"); drops++; }
static void console(void) { console_calls++; }
static const struct gfx2_session_ops ops = {capture, stop, start, restore, drop, console};

void _start(void)
{
    u32 sid = 0;
    /* D8 §2.2 requires retrieval of the restored DRAW. Supply a published
       fixture surface so this probes role lookup independently of binding. */
    gfx2_surfs[0] = (struct gfx2_surf){
        .flags = GFX2_SF_ALIAS, .role = 3, .sid = 64, .state = GFX2_ST_IDLE,
    };
    int rc = gfx2_screen_surface(0, 0, 3, &sid);
    check(rc == 0 && sid == 64, "published DRAW lookup");
    check(!gfx2_session_start(&ops, 1, 2, 17, 1), "child start");
    check(display.scan[0] == 8 && !drops, "parent image lifetime");
    check(!gfx_resume_parent(1, 2, 16), "wrong generation restored");
    check(gfx_resume_parent(1, 2, 17) == 1, "child exit");
    check(display.draw[0] == 4 && display.draw[1] == 5 &&
          display.scan[0] == 1 && display.scan[1] == 2 &&
          display.dirty == 3 && display.color == 7, "restored image");
    check(!gfx_resume_parent(1, 2, 17) && restores == 1 && drops == 1 &&
          stops == 2 && !console_calls, "duplicate restore");
    check(gfx2_session_start(&ops, 1, 2, 18, 2) == OS32_ERR_IO &&
          restores == 2 && drops == 2 && display.dirty == 3, "rollback");
    check(!gfx2_session_start(&ops, 1, 2, 19, 1), "start before stop failure");
    stop_rc = OS32_ERR_IO;
    check(gfx2_session_stop(2, 19) == OS32_ERR_IO, "unconfirmed fullscreen stop");
    int stopped = stops;
    check(gfx_resume_parent(1, 2, 19) == OS32_ERR_IO && stops == stopped &&
          restores == 2 && drops == 2 && console_calls == 1,
          "stop failure must keep suspended backing");
    passed();
}
