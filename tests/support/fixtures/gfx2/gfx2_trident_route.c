#include "../fail.h"
#include "sys/dev/video/trident/trident.h"

static unsigned enables, disables, modes;
const struct tri_mode tri_modes[TRI_MODE_COUNT] = {{.id = 1}};
int tri_mode_set(struct trident_device *d, const struct tri_mode *m)
{
    ++modes;
    d->active = true; /* mode_640.c sets vtSema during programming. */
    d->mode.selected = *m;
    d->mode.valid = true;
    return 0;
}
int trident_route_enable(struct trident_device *d) { ++enables; return 0; }
int trident_route_disable(struct trident_device *d) { ++disables; return 0; }
void trident_route_restore_text(void) {}
int trident_state_save(struct trident_device *d) { d->saved.valid = true; return 0; }
int trident_state_restore(struct trident_device *d) { return 0; }
int trident_identify(struct trident_device *d) { return 0; }
int trident_capacity_plan(struct trident_device *d) { return 0; }
int trident_pc98_init(struct trident_device *d) { return 0; }
int trident_screen_blank(struct trident_device *d, bool blank) { return 0; }
int trident_adjust_frame(struct trident_device *d) { return 0; }
int trident_crtc_lock(struct trident_device *d, u16 base, bool lock) { return 0; }
int trident_read8(struct trident_device *d, enum trident_space s, u32 off, u8 *v)
{
    *v = 1;
    return 0;
}
int trident_write8(struct trident_device *d, enum trident_space s, u32 off, u8 v) { return 0; }
int trident_present(struct trident_device *d, int x, int y, int w, int h) { return 0; }
int tri_sync(struct trident_device *d) { return 0; }
void trident_draw_drop(struct trident_device *d, bool pull) {}
int tri_video_stop(struct trident_device *d, bool release) { return 0; }
int trident_video_reset(struct trident_device *d) { return 0; }
int tri_vram_free(struct trident_device *d, struct tri_vram_block *b) { return 0; }
int tri_vram_init(struct trident_device *d, const struct tri_mode *m) { return 0; }
int tri_accel_init(struct trident_device *d, const struct tri_mode *m) { return 0; }
int tri_cursor_init(struct trident_device *d) { return 0; }
int tri_palette_load_default(struct trident_device *d) { return 0; }
int tri_palette_reload(struct trident_device *d) { return 0; }
static int configure(const struct tri_mode *m, u32 off, bool replace) { return 0; }

static int trial(void)
{
    static const struct trident_io io;
    static struct trident_resources res = {.ready = true, .configure = configure};
    static struct trident_device d = {.res = &res, .io = &io, .armed = true, .pinned = true};
    if (trident_screen_init(&d) || modes != 1 || enables != 1 || disables) FAIL("ScreenInit route");
    if (trident_enter(&d) || modes != 2 || enables != 1 || disables) FAIL("immediate Enter route");
    if (trident_leave(&d) || d.active || enables != 1 || disables != 1) FAIL("Leave route");
    if (trident_enter(&d) || modes != 3 || enables != 2 || disables != 1) FAIL("re-entry route");
    return 0;
}

void _start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(trial()));
    __builtin_unreachable();
}
