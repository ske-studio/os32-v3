#include "sys/kern/mm/pgalloc.h"
#include "sys/kern/console/console_dual.h"
#include "display_text.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "display_provider.h"

static int text_ready;
static u32 text_gen, text_epoch;
void pm_console_text_state(int root, int font, int target, u32 generation)
{
    int ready = root && font && target;
    if (ready != text_ready || generation != text_gen) text_epoch++;
    text_ready = ready;
    text_gen = generation;
}
int pm_console_text_ready(void)
{
    struct gfx2_adapter *a = gfx2_active();
    return text_ready && a && text_gen == a->gen;
}
u32 display_dual_key(void)
{
    struct gfx2_adapter *a = gfx2_active();
    return text_epoch * 32 + pm_console_text_ready() * 16 + display_provider_fallback()->probe() + (a ? a->gen * 4 + a->state * 2 : 0);
}
int display_dual_outputs(struct con_out *out, int max)
{
    struct gfx2_adapter *a = gfx2_active();
    if (!out || max <= 0) return 0;
    int live = pm_console_text_ready() && display_provider_fallback()->probe() && a && a->state == GFX2_AD_OK;
    out[0] = (struct con_out){.adapter = a ? a->index : 0,
        .conn_status = CON_CONN_ON, .running = live, .role = CON_OUT_TEXT, .live = live};
    return 1;
}
int display_dual_diag(struct con_out *out, int max) { return display_dual_outputs(out, max); }
