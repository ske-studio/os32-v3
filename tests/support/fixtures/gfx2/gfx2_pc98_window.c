#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "sys/kern/exec/shell_service.h"
#include "sys/kern/exec/exec.h"

static void window_image(int populated)
{
    struct gfx2_binding *b = &gfx2_active()->head[0].binding;
    struct pc98_planar_ctx *ctx = b->screen.ctx;
    for (unsigned i = 0; i < GFX_PLANE_SZ; ++i) {
        if (b->dirty[i]) pc98_host_exit(6);
        for (unsigned p = 0; p < 4; ++p) {
            u8 expected = i || !populated ? 0 : (p & 1 ? 0x40 : 0x80);
            if (banks[dp][p][i] != expected || ctx->draw[p][i] != expected)
                pc98_host_exit(6);
        }
    }
}

void _start(void)
{
    u32 a, gen, draw, src, done, fence;
    const WmGfx *wm = 0;
    const u32 window = 1u << 16;
    pc98_base_init();
    gui = 1;
    appslot_gui_registration(1);
    if (gfx_enter_for(owner, 1, &a, &gen)) pc98_host_exit(1);
    shell_service_publish(1, 1);
    shell_service_wm_mark();
    if (g_shell_service.gfx_table_get(1, sizeof(*wm), &wm) != OS32_ERR_INVAL || wm)
        pc98_host_exit(2);
    ring3_wm_depth = 1;
    if (g_shell_service.gfx_table_get(1, sizeof(*wm), &wm) ||
        wm->screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(2);
    ring3_wm_depth = 0;
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->state = APP_STATE_RUNNING;
    child->cpl3 = child->gui = 1;
    child->parent = APP_ID_SHELL;
    appslot_switch_to(APP_ID_MIN);
    if (gfx2_surface_create(a, 2, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                           GFX2_USE_RENDER2D, &src)) pc98_host_exit(2);
    GFX2_SurfaceDesc desc;
    u8 values[] = {5, 16};
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA, .dst=src, .dw=2, .dh=1,
                   .pitch=2, .data=(u32)values};
    if (gfx2_surface_desc(src, &desc) || gfx2_submit(a, &put, 1, gen, &done, &fence) ||
        done != 1 || fence) pc98_host_exit(5);
    appslot_switch_to(APP_ID_SHELL);
    ring3_wm_depth = 1;
    GFX2_SurfaceDesc other;
    if (wm->surface_desc(src, &other) != OS32_ERR_INVAL || wm->bind_window(window, a, gen, src, desc.gen, 2, 1) ||
        wm->bind_window(window, a, gen, src, desc.gen, 1, 1) != OS32_ERR_INVAL)
        pc98_host_exit(5);
    GXRect rect = {0,0,2,1};
    if (wm->copy_window(window, (GXRect){0,0,0,1}, 0, 0) != OS32_ERR_INVAL ||
        wm->copy_window(window, (GXRect){0,0,1,0}, 0, 0) != OS32_ERR_INVAL ||
        wm->copy_window(window, (GXRect){0,0,-1,1}, 0, 0) != OS32_ERR_INVAL ||
        wm->copy_window(window, (GXRect){0,0,1,-1}, 0, 0) != OS32_ERR_INVAL) pc98_host_exit(6);
    window_image(0);
    if (wm->copy_window(window, rect, 0, 0) != OS32_ERR_INVAL) pc98_host_exit(6);
    window_image(0);
    ring3_wm_depth = 0;
    appslot_switch_to(APP_ID_MIN);
    values[1] = 10;
    if (gfx2_submit(a, &put, 1, gen, &done, &fence) || done != 1 || fence) pc98_host_exit(5);
    appslot_switch_to(APP_ID_SHELL);
    ring3_wm_depth = 1;
    if (wm->copy_window(window, rect, 0, 0)) pc98_host_exit(6);
    struct gfx2_binding *binding = &gfx2_active()->head[0].binding;
    struct pc98_planar_ctx *ctx = binding->screen.ctx;
    for (unsigned p = 0; p < 4; ++p)
        if (banks[dp][p][0] || ctx->draw[p][0] != (p & 1 ? 0x40 : 0x80))
            pc98_host_exit(6);
    if (binding->dirty[0] != 0xc0 || wm->present_draw(a, 0, 0, 0, 2, 1) ||
        binding->dirty[0]) pc98_host_exit(6);
    for (unsigned p = 0; p < 4; ++p)
        if (banks[dp][p][0] != (p & 1 ? 0x40 : 0x80)) pc98_host_exit(6);
    ring3_wm_depth = 0;
#if WINDOW_TRIP
    const int full = APP_ID_MIN + 1;
    AppSlot *slot = appslot_at(full);
    slot->state = APP_STATE_RUNNING;
    slot->parent = APP_ID_SHELL;
    slot->cpl3 = slot->gui = 1;
    slot->hdr_flags = OS32X_FLAG_GFX;
    slot->exec_gen = 7;
    if (appslot_gfx_arm(1)) pc98_host_exit(8);
    appslot_gfx_commit(full);
    appslot_switch_to(full);
    u32 child_a, child_gen;
    if (gfx_enter_for(full, 1, &child_a, &child_gen) || gfx_leave_for(full, child_a) ||
        gfx_resume_parent(APP_ID_SHELL, full, 7) != 1) pc98_host_exit(8);
    appslot_gfx_owner_exit(full);
    appslot_switch_to(APP_ID_SHELL);
    u32 restored;
    if (gfx2_active()->index != a || gfx2_active()->gen != gen ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &restored) || restored == draw)
        pc98_host_exit(8);
    ring3_wm_depth = 1;
    if (wm->copy_window(window, rect, 0, 0) || wm->copy_window(window, rect, 2, 0) ||
        wm->present_draw(a, 0, 0, 0, 4, 1) ||
        dp != gfx_display_page) pc98_host_exit(8);
    for (unsigned p = 0; p < 4; ++p)
        if (banks[dp][p][0] != (p & 1 ? 0x50 : 0xa0)) pc98_host_exit(8);
#else
    appslot_switch_to(APP_ID_MIN);
    if (gfx2_surface_free(src) || gfx2_surface_desc(src, &other) != OS32_ERR_STALE)
        pc98_host_exit(7);
    appslot_switch_to(APP_ID_SHELL);
    ring3_wm_depth = 1;
    if (wm->copy_window(window, rect, 0, 0) != OS32_ERR_STALE ||
        wm->unbind_window(window)) pc98_host_exit(7);
    window_image(1);
#endif
    pc98_host_exit(0);
}
