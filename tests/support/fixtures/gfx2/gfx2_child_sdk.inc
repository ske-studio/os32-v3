/* One SDK context with an empty command queue. The display calls use the real HAL. */
#include "userland/lib/gfx/v2/gx_internal.h"

static int no_config(const char *key, char *out, u32 cap) { return 0; }
static int child_identity(u32 *app, u32 *ledger, u32 *generation)
{
    struct caller_access caller;
    if (!caller_access_get_user(&caller)) return OS32_ERR_INVAL;
    *app = caller.app_id;
    *ledger = caller.owner;
    *generation = appslot_get(*app)->exec_gen;
    return 0;
}

static void *child_alloc(u32 bytes)
{
    static u32 storage[8192], used;
    u32 words = (bytes + 3) / 4;
    if (words > 8192 - used) return NULL;
    used += words;
    return storage + used - words;
}

static void child_free(void *p) {}
int gfx2_draw_scroll(GX *g, int top) { __builtin_trap(); }
int gx_sync(GX *g) { return g->queue->count ? OS32_ERR_BUSY : 0; }

static KernelAPI child_api = {
    .caller_identity=child_identity, .mem_alloc=child_alloc, .mem_free=child_free,
    .bootcfg_get=no_config, .gfx2_display_enter=gfx2_display_enter, .gfx2_display_leave=gfx2_display_leave,
    .gfx2_session_info=gfx2_session_info, .gfx2_caps=gfx2_caps, .gfx2_head_info=gfx2_head_info,
    .gfx2_screen_surface=gfx2_screen_surface, .gfx2_surface_desc=gfx2_surface_desc,
};
KernelAPI *kapi = &child_api;

static int child_open(GX **g, u32 *adapter, u32 *gen)
{
    GXSurface *screen;
    int rc = gfx2_draw_enter(0, g);
    if (rc) return rc;
    *adapter = (*g)->a;
    *gen = (*g)->ag;
    return gfx2_draw_screen(*g, &screen);
}
