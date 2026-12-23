#include "../fail.h"
#include "sys/dev/video/geforce/geforce_module.h"
#include "sys/dev/video/geforce/gf_v2.h"
#include "sys/dev/video/geforce/display/api.h"

static int height, changes, binds;
static struct geforce_platform platform;
static GfxBackend backend;
static GeforceModuleContext module = {.height = &height, .backend = &backend, .platform = &platform};
const GeforceModuleContext *geforce_context = &module;
struct gf_v2 gf_v2_inst;
struct gf4_state gf4_display_state;
void gfx_policy_scan_changed(void) { changes++; }
void gf_hook_scan_bind(bool active, const struct gf3_surface *s) { if (active && s) binds++; }

static int run(void)
{
    static struct gfx2_surf owner;
    struct gf3_surface s = {.width = 640, .height = 480, .pitch = 640, .fmt = GF3_INDEX8,
                            .reservation_id = 7, .generation = 11};
    gf_v2_inst.node[0].value = (struct gf_vram_reservation){.owner = &owner, .reservation_id = 7, .generation = 11};
    gf_hook_scan_changed(0, &s, 1);
    if (changes || binds || height || backend.selected_mode) FAIL("v2 scan does not replace the v1 front");
    s.generation++;
    gf_hook_scan_changed(0, &s, 1);
    if (changes != 1 || binds != 1 || height != 480 || !backend.selected_mode ||
        backend.selected_mode->width != 640) FAIL("GF scan front");
    gf4_display_state.nmodes = 2;
    gf4_display_state.modes[0] = (struct gf4_mode){.id = 7, .fmt = GF3_INDEX8,
        .t.hd = 320, .t.vd = 200, .pitch = 320};
    gf4_display_state.modes[1] = (struct gf4_mode){.id = 42, .fmt = GF3_INDEX8,
        .t.hd = 640, .t.vd = 480, .pitch = 640};
    gf_hook_scan_changed(0, &s, 42);
    if (backend.mode_count != 2 || !backend.modes || backend.default_mode != 1) FAIL("GF scan modes");
    for (u32 i = 0; i < 2; ++i) {
        const struct gf4_mode *m = &gf4_display_state.modes[i];
        if (backend.modes[i].width != m->t.hd || backend.modes[i].height != m->t.vd ||
            backend.modes[i].format != GFX_FMT_PACKED8 || backend.modes[i].pitch != m->pitch)
            FAIL("GF scan modes format and dimensions");
    }
    return 0;
}
void _start(void)
{
    __asm__ volatile("int $0x80" : : "a"(1), "b"(run()));
    __builtin_unreachable();
}
