/* Public kernel gate for internal exit and the one-shot trim epoch. */
#include "gui.h"
#include "appslot.h"

/* The wire fixture runs without system.cfg. */
const char *os32_msg(unsigned long id, const char *en) { return en; }

/* Wire probes never enter Settings. Fail if a probe starts using its services. */
void os32_msg_walk(const char *fmt, const void *args, int n, const void *sink, void *ctx)
{
    __builtin_trap();
}
int gx_head_now(void *gx, void *head) { __builtin_trap(); }
int gfx2_draw_mode_pick(GX *g, const GFX2_ModeWant *want, GFX2_ModeInfo *out) { __builtin_trap(); }
int bootjson_mode(const char *key, unsigned n, unsigned *w, unsigned *h, unsigned *bpp, unsigned *hz)
{
    __builtin_trap();
}

int res_owner_get(void) { return 2; }
void ring3_wm_enter(void) {}
void ring3_wm_leave(void) {}
i32 exec_trim_done(u32 epoch)
{
    return appslot_trim_done(2, epoch) ? 0 : OS32_ERR_INVAL;
}

int wire_gate(void)
{
    AppSlot *slot = appslot_at(2);
    slot->state = APP_STATE_RUNNING;
    slot->trim_pending = 1;
    slot->trim_epoch = 37;
    return gui_call(80, 0) == OS32_ERR_INVAL &&
           gui_call(81, 38) == OS32_ERR_INVAL && !gui_call(81, 37) &&
           gui_call(81, 37) == OS32_ERR_INVAL;
}
