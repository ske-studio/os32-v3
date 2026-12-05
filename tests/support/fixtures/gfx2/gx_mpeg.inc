/* Enter through the SDK with a DRAW supplied by the device fixture. Submission,
 * registration and fence waiting use the same HAL as the raw control. */
#include "userland/lib/gfx/v2/gx_internal.h"

static u32 sdk_draw_sid, sdk_waited, sdk_wait_adapter;
static int sdk_enter(u32 mode,u32 *a,u32 *gen)
{
    *a = gfx2_active()->index;
    return gfx2_adapter_gen(*a,gen);
}
static u32 left_adapter, leave_calls;
static int sdk_leave(u32 adapter)
{
    left_adapter=adapter;
    leave_calls++;
    return 0;
}
static int sdk_identity(u32 *id,u32 *owner,u32 *gen)
{
    *id = gfx_screen_owner(); *owner = app.owner; *gen = app.generation;
    return 0;
}
static int sdk_session(u32 a,GFX2_SessionInfo *s)
{
    *s = (GFX2_SessionInfo){.transfer_fmt=GFX2_FMT_INDEX8,.colors=256};
    return gfx2_adapter_gen(a,&s->adapter_gen);
}
static int sdk_caps(u32 a,GFX2_Caps *c,u32 size)
{
    *c = (GFX2_Caps){.heads=1};
    return 0;
}
static int sdk_head(u32 a,u32 h,GFX2_HeadInfo *head)
{
    *head = (GFX2_HeadInfo){.attached=1,.head=h};
    return 0;
}
static int sdk_screen(u32 a,u32 h,u32 role,u32 *sid)
{
    if (h || role != GFX2_ROLE_DRAW) return OS32_ERR_INVAL;
    *sid = sdk_draw_sid;
    return 0;
}
static int sdk_palette(u32 a,u32 first,u32 n,u32 *p)
{
    if (!n) return 256;
    for (u32 i=0; i<n; i++) p[i]=i;
    return 0;
}
static int sdk_wait(u32 a,u32 f,u32 dl)
{
    sdk_wait_adapter = a;
    sdk_waited = f;
    return gfx2_fence_wait(a,f,dl);
}
static KernelAPI sdk_api = {
    .caller_identity=sdk_identity,.gfx2_display_enter=sdk_enter,.gfx2_display_leave=sdk_leave,.gfx2_adapter_gen=gfx2_adapter_gen,
    .gfx2_session_info=sdk_session,.gfx2_caps=sdk_caps,.gfx2_head_info=sdk_head,
    .gfx2_screen_surface=sdk_screen,.gfx2_surface_desc=gfx2_surface_desc,
    .gfx2_submit=gfx2_submit,.gfx2_fence_wait=sdk_wait,.gfx2_fence_query=gfx2_fence_query,
    .gfx2_palette_get=sdk_palette,
};
KernelAPI *kapi = &sdk_api;

static int sdk_prefix(struct gfx2_adapter *a,u32 sid)
{
    GX *owner, *borrow;
    GXSurface *screen;
    /* K1c supplies session_info. Until then the real slot must roll enter back. */
    sdk_api.gfx2_session_info=gfx2_session_info;
    owner=NULL;
    if (gfx2_draw_enter(0,&owner)!=OS32_ERR_NOSYS || owner ||
        leave_calls!=1 || left_adapter!=a->index) return 26;
    EXPECTED_RED("K1c: USER session_info is reserved; SDK enter leaves once and preserves out");
    sdk_api.gfx2_session_info=sdk_session;
    sdk_draw_sid = sid;
    if (gfx2_draw_enter(0,&owner) || gfx2_draw_borrow_display(owner,&borrow) ||
        gfx2_draw_screen(borrow,&screen)) return 21;
    reject_second = false;
    emitted = kicks = waits = 0;
    for (int i=0; i<FULL_BATCH+1; i++)
        if (gfx2_draw_fill(screen,(GXRect){0,0,1,1},(GXColor){GX_COLOR_INDEX,93})) return 22;
    if (emitted != FULL_BATCH || kicks != 1 || waits) return 23;
    if (gfx2_draw_flush(owner) || emitted != FULL_BATCH+1 || kicks != 2) return 24;
    u32 saved;
    if (gx_flush_prior(borrow,a->index,a->gen,&saved) || saved != marked || !saved ||
        gx_wait_prior(borrow,a->index,a->gen,saved) ||
        sdk_waited != marked || sdk_wait_adapter != a->index || waits ||
        emitted != FULL_BATCH+1 || kicks != 2) return 25;
    if (gx_flush_prior(owner,a->index,a->gen,&saved) || saved) return 25;
    return 0;
}
