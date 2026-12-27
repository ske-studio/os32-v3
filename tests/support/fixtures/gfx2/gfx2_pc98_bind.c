#define GFX2_PC98_LEASE
#define GFX2_PC98_DEFINE_BASE
#include "gfx2_pc98_base.inc"
#include "appslot.h"
#include "display_provider.h"
#include "shell_service.h"
#include "surface_query.h"

int geforce_pc98_safe(void) { return 1; }

static void enum_case(u32 adapter)
{
    if (gfx2_mode_count(adapter, 0, 0) != 2) pc98_host_exit(5);
    GFX2_ModeInfo m;
    for (unsigned i = 0; i < 2; ++i)
        if (gfx2_mode_get(adapter, 0, 0, i, &m) || m.id != i + 1 ||
            m.w != 640 || m.h != (i ? 200 : 400)) pc98_host_exit(5);
    GFX2_ModeInfo last = m;
    if (gfx2_mode_get(adapter, 0, 0, 2, &m) != OS32_ERR_INVAL ||
        memcmp(&last, &m, sizeof(m))) pc98_host_exit(5);
}

static const WmGfx *wm;

static void check_locks(u32 display)
{
    void **va = (void **)user_ok;
    u32 *pitch = (u32 *)(va + 1);
    ring3_in_syscall = 1;
    if (gfx2_lock(display, 0, va, pitch) != OS32_ERR_INVAL) pc98_host_exit(6);
    ring3_in_syscall = 0;
    ring3_wm_depth = 1;
    if (wm->lock(display, 0, va, pitch) != OS32_ERR_INVAL) pc98_host_exit(6);
    ring3_wm_depth = 0;
}

static void shell_user(void)
{
    appslot_at(APP_ID_SHELL)->state = APP_STATE_RUNNING;
    appslot_at(APP_ID_SHELL)->hdr_flags = OS32X_FLAG_GFX;
    ring3_in_syscall = 1;
}

static void reacquire(void)
{
    struct user_io {
        struct surface_ref client, planes[4];
        struct lease_view lease;
        struct surface_lease_result bundle;
    } *io = (void *)user_ok;
    shell_user();
    unsigned before = maps;
    io->client = (struct surface_ref){0, ledger_surfaces[0].gen};
    if (surface_api_lease(LEDGER_ROLE_CLIENT, &io->client, LEDGER_PERM_RW, &io->lease) ||
        !io->lease.token || ledger_surfaces[0].lease_count != 1 || maps != before + 1 ||
        surface_api_unlease(io->lease.token)) pc98_host_exit(13);
    for (unsigned i = 0; i < 4; ++i)
        io->planes[i] = (struct surface_ref){i+1, ledger_surfaces[i+1].gen};
    kmemset(&io->bundle, 0xaa, sizeof(io->bundle));
    struct surface_lease_result initial = io->bundle;
    if (surface_api_bundle(LEDGER_ROLE_DISPLAY, io->planes, 4, LEDGER_PERM_RW, &io->bundle)
            != OS32_ERR_BUSY || memcmp(&initial, &io->bundle, sizeof(initial)) ||
        maps != before + 1) pc98_host_exit(13);
    for (unsigned i = 1; i <= 4; ++i)
        if (ledger_surfaces[i].lease_count) pc98_host_exit(13);
    ring3_in_syscall = 0;
}

static unsigned scroll_base(void)
{
    for (unsigned i = output_count; i > 0; --i)
        if (outputs[i-1].port == GDC_GFX_CMD && outputs[i-1].value == GDC_CMD_SCROLL &&
            i+7 < output_count && outputs[i+4].port == GDC_GFX_PARAM &&
            outputs[i+5].port == GDC_GFX_PARAM)
            return outputs[i+4].value | (outputs[i+5].value << 8);
    pc98_host_exit(6);
}

static int route_to_98(void)
{
    route_call_active = 1;
    int rc = pc98_route_to_98();
    route_call_active = 0;
    return rc;
}

static void route_cases(void)
{
    route_value = PC98_ROUTE_GF;
    cell_fault = 1;
    if (route_to_98() >= 0 || pc98_console_safe() ||
        restore_calls != 1 || cursor_calls) pc98_host_exit(9);
    cell_fault = 0;
    cell_accesses = 0;
    route_value = PC98_ROUTE_GF;
    if (route_to_98() || !pc98_console_safe() ||
        restore_calls != 2 || cursor_calls != 1) pc98_host_exit(9);
    route_value = PC98_ROUTE_GF;
    cell_accesses = 0;
    route_stuck = 1;
    if (route_to_98() >= 0 || pc98_console_safe() ||
        restore_calls != 2 || cursor_calls != 1) pc98_host_exit(9);
}

static void check_stretch(u32 adapter, u32 gen, u8 index, u32 expected)
{
    u32 result, src, dst, done, fence;
    if (gfx2_surface_create(adapter, 1, 1, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &src) ||
        gfx2_surface_create(adapter, 1, 1, GFX2_FMT_XRGB8888, GFX2_POOL_SYSMEM,
                            GFX2_USE_RENDER2D, &dst)) pc98_host_exit(8);
    GFX2_Op ops[] = {
        {.op=GFX2_OP_HOSTDATA, .dst=src, .dw=1, .dh=1, .data=(u32)&index, .pitch=1},
        {.op=GFX2_OP_STRETCH, .src=src, .dst=dst, .sw=1, .sh=1, .dw=1, .dh=1,
         .rop=GFX2_ROP_SRCCOPY},
        {.op=GFX2_OP_READBACK, .src=dst, .sw=1, .sh=1, .data=(u32)&result, .pitch=4}
    };
    if (gfx2_submit(adapter, ops, 3, gen, &done, &fence) || done != 3 || fence ||
        result != (0xff000000 | expected) || gfx2_surface_free(src) || gfx2_surface_free(dst))
        pc98_host_exit(8);
}

static void check_color(u32 a, u32 gen, unsigned index, u32 expected)
{
    u32 result;
    const PaletteEntry *shadow = &palette_get_all()[index];
    u8 r = expected >> 16, g = expected >> 8, b = expected;
    if (dac[index][0]*17 != r || dac[index][1]*17 != g || dac[index][2]*17 != b ||
        shadow->r*17 != r || shadow->g*17 != g || shadow->b*17 != b ||
        gfx2_palette_get(a, index, 1, &result) || result != expected) pc98_host_exit(8);
    check_stretch(a, gen, index, expected);
}

static void palette_case(u32 a, u32 gen)
{
    u32 colors[] = {0x090000, 0x090000};
    unsigned before = output_count;
    if (gfx2_palette(a, 15, 2, colors) || output_count != before+4 ||
        outputs[before].port != PAL_IDX_PORT || outputs[before].value != 15 ||
        outputs[before+1].port != PAL_G_PORT || outputs[before+2].port != PAL_R_PORT ||
        outputs[before+3].port != PAL_B_PORT) pc98_host_exit(8);
    check_color(a, gen, 15, 0x110000);
    check_stretch(a, gen, 16, 0x090000);
    colors[0] = 0x08f6f7;
    if (gfx2_palette(a, 1, 1, colors)) pc98_host_exit(8);
    check_color(a, gen, 1, 0x00eeff);
    gfx_set_palette_hal(1, 3, 2, 1);
    check_color(a, gen, 1, 0x332211);
    colors[0] = 0x090000;
    ring3_wm_depth = 1;
    if (wm->palette_replace(a, 1, colors)) pc98_host_exit(8);
    ring3_wm_depth = 0;
    check_color(a, gen, 0, 0x110000);
    if (gfx2_palette(a, 1, 1, colors)) pc98_host_exit(8);
    check_color(a, gen, 1, 0x110000);
}

#if PARENT_CASE
#include "gfx2_child_sdk.inc"
static void parent_case(void)
{
    u32 a, gen, draw, display, done, fence, value;
    unsigned rows = PARENT_CASE == 11 ? 200 : 400;
    unsigned bytes = rows * GFX_BPL;
    gui = 1;
    appslot_gui_registration(1);
    if (gfx_enter_for(owner, rows == 200 ? 2 : 1, &a, &gen)) pc98_host_exit(11);
    /* A partial DRAW must recover zeros outside it, even with a nonzero front. */
    banks[dp][1][1] = 0xff;
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(11);
    u32 parent_draw = draw;
    unsigned width = PARENT_CASE == 1 ? 640 : 1;
    unsigned height = PARENT_CASE == 1 ? 400 : 1;
    GFX2_Op fill = {.op=GFX2_OP_FILL, .dst=draw, .dw=width, .dh=height,
                    .fg.v=5, .rop=GFX2_ROP_PATCOPY};
    value = 0xff0000;
    if (gfx2_palette(a, 2, 1, &value) || gfx2_submit(a, &fill, 1, gen, &done, &fence) ||
        gfx2_present_draw(a, 0, 0, 0, width, height)) pc98_host_exit(11);
    u32 logical = 0x090000;
    if (gfx2_palette(a, 16, 1, &logical)) pc98_host_exit(11);
    bb[0][17] = 0xc3;
    gfx_add_dirty_rect(128, 0, 32, 1);
    if (!dirty_queue.count) pc98_host_exit(11);
    u32 palette[16], restored_palette[16];
    if (gfx2_palette_get(a, 0, 16, palette)) pc98_host_exit(11);
    AppSlot *child = appslot_at(APP_ID_MIN);
    child->state = APP_STATE_RUNNING;
    child->cpl3 = child->gui = 1;
    child->parent = APP_ID_SHELL;
    child->hdr_flags = OS32X_FLAG_GFX;
    child->exec_gen = 5;
    if (appslot_gfx_arm(1)) pc98_host_exit(11);
    appslot_gfx_commit(APP_ID_MIN);
    appslot_switch_to(APP_ID_MIN);
    if (rows == 200)
        for (unsigned p = 0; p < 4; ++p)
            banks[0][p][bytes] = banks[1][p][bytes] = bb[p][bytes] = 0x63;
    unsigned start = output_count;
    GX *gx = NULL;
    if ((PARENT_CASE == 1 ? child_open(&gx, &a, &gen) :
         gfx_enter_for(APP_ID_MIN, PARENT_CASE == 8 || rows == 200 ? 2 : 1, &a, &gen)) ||
        output_count == start) pc98_host_exit(11);
    /* Record the first OUT now. Check the recovered image before reporting it. */
    int capture_io_ok = output_count >= start + 4 &&
        outputs[start].port == GDC_DISP_PAGE && outputs[start].value == GDC_PAGE_0 &&
        outputs[start+1].port == GDC_ACCESS_PAGE && outputs[start+1].value == GDC_PAGE_0 &&
        outputs[start+2].port == GDC_GFX_CMD && outputs[start+2].value == GDC_CMD_STOP &&
        outputs[start+3].port == MODE_FF2_PORT;
    if (PARENT_CASE != 8) {
        capture_io_ok = 1;
        if (rows == 200)
            for (unsigned p = 0; p < 4; ++p)
                if (banks[0][p][bytes] != 0x63 || banks[1][p][bytes] != 0x63 ||
                    bb[p][bytes] != 0x63) pc98_host_exit(15);
        for (unsigned i = start; i < output_count; ++i)
            if (outputs[i].port == GDC_DISP_PAGE || outputs[i].port == MODE_FF2_PORT ||
                (outputs[i].port == GDC_GFX_CMD && outputs[i].value == GDC_CMD_STOP))
                capture_io_ok = 0;
        for (unsigned plane = 0; plane < 4; ++plane)
            for (unsigned i = 0; i < bytes; ++i)
                if (bb[plane][i] || banks[0][plane][i] || banks[1][plane][i]) pc98_host_exit(15);
    }
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) ||
        gfx2_screen_surface(a, 0, GFX2_ROLE_DISPLAY, &display)) pc98_host_exit(11);
    if (PARENT_CASE == 11) {
        fill.dst = draw;
        fill.dx = 3;
        fill.fg.v = 1;
        if (gfx2_submit(a, &fill, 1, gen, &done, &fence) ||
            gfx2_present_draw(a, 0, 3, 0, 1, 1) || banks[dp][0][0] != 0x10 ||
            banks[dp][1][0] || banks[dp][2][0] || banks[dp][3][0]) pc98_host_exit(15);
    }
    value = 0x220000;
    if (gfx2_palette(a, 2, 1, &value) || (PARENT_CASE != 8 && gfx2_mode_set(a, 0, 1, 2, display)) ||
        dac[2][0] != 2) pc98_host_exit(11);
    if (PARENT_CASE == 2) {
        if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(11);
        fill.dst = draw;
        fill.dw = 640;
        fill.dh = 200;
        if (gfx2_submit(a, &fill, 1, gen, &done, &fence) ||
            gfx2_present_draw(a, 0, 0, 0, 640, 200) || dp != 1) pc98_host_exit(11);
    }
    if (gx ? gfx2_draw_close(gx) : gfx_leave_for(APP_ID_MIN, a)) pc98_host_exit(11);
    GFX2_HeadInfo stopped;
    if (pc98_planar_ctx() || appslot_gui_present_ok() ||
        gfx2_head_info(a, 0, &stopped) || stopped.mode_id) pc98_host_exit(14);
    if (PARENT_CASE == 3) {
        fail_page_alloc = page_allocs + 1;
        if (gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) != OS32_ERR_IO ||
            pc98_planar_ctx() || !display_failures || gfx2_active()->state != GFX2_AD_OK)
            pc98_host_exit(11);
        appslot_gfx_owner_exit(APP_ID_MIN);
        appslot_switch_to(APP_ID_SHELL);
        GFX2_HeadInfo head;
        unsigned allocs = page_allocs;
        if (appslot_gui_present_ok() || gfx2_head_info(a,0,&head) || head.mode_id ||
            gfx2_screen_surface(a,0,GFX2_ROLE_DRAW,&draw) != OS32_ERR_NOSYS ||
            page_allocs != allocs) pc98_host_exit(11);
        if (!capture_io_ok) pc98_host_exit(15);
        return;
    }
    if (gfx_resume_parent(APP_ID_SHELL, APP_ID_MIN, 5) != 1) pc98_host_exit(11);
    appslot_gfx_owner_exit(APP_ID_MIN);
    appslot_switch_to(APP_ID_SHELL);
    if (!appslot_gui_present_ok() || dirty_queue.count || !gfx2_active()->head[0].binding.alias ||
        dac[2][0] != 15 || palette_get_all()[2].r != 15 ||
        gfx2_palette_get(a, 2, 1, &value) || value != 0xff0000) pc98_host_exit(11);
    static u8 recovered[GFX_WIDTH * GFX_HEIGHT];
    if (gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw) || draw == parent_draw)
        pc98_host_exit(11);
    fill.dst = draw;
    fill.dx = 0;
    fill.dw = width;
    fill.dh = height;
    fill.fg.v = 5;
    if (gfx2_submit(a, &fill, 1, gen, &done, &fence) ||
        gfx2_present_draw(a, 0, 0, 0, 640, rows) || dp != gfx_display_page ||
        (dp && red_at_flip != 15)) pc98_host_exit(11);
    GFX2_Op get = {.op=GFX2_OP_READBACK, .src=draw, .sw=640, .sh=rows,
                   .pitch=640, .data=(u32)recovered};
    if (gfx2_submit(a, &get, 1, gen, &done, &fence) || done != 1 || fence) pc98_host_exit(11);
    if (width == 1 && (recovered[8] || banks[dp][1][1])) pc98_host_exit(16);
    for (unsigned i = 0; i < rows * GFX_WIDTH; ++i)
        if (recovered[i] != (width == 640 || !i ? 5 : 0)) pc98_host_exit(11);
    if (gfx2_palette_get(a,0,16,restored_palette) || memcmp(palette,restored_palette,sizeof(palette)) ||
        dirty_queue.count) pc98_host_exit(11);
    if (PARENT_CASE == 8) {
        check_color(a, gen, 2, 0xff0000);
        check_stretch(a, gen, 16, 0);
    }
    reacquire();
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    if (!ctx) pc98_host_exit(11);
    for (unsigned p = 0; p < 4; ++p)
        for (unsigned i = 0; i < bytes; ++i) {
            u8 expected = p & 1 ? 0 : (width == 640 ? 0xff : (i == 0 ? 0x80 : 0));
            if (ctx->draw[p][i] != expected || banks[dp][p][i] != expected ||
                gfx2_active()->head[0].binding.dirty[i]) pc98_host_exit(11);
        }
    if (!capture_io_ok) pc98_host_exit(15);
}
#endif

static struct {
    u8 banks[2][GVRAM_PLANES][GVRAM_PLANE_SIZE];
    u8 draw[GVRAM_PLANES][GFX_PLANE_SZ];
    u8 saved[GVRAM_PLANES][GFX_PLANE_SZ];
    u8 dirty[GFX_PLANE_SZ];
} bind_expected;

static int bind_matches(const struct pc98_planar_ctx *ctx)
{
    const struct gfx2_binding *binding = &gfx2_active()->head[0].binding;
    if (!ctx || binding->screen.ctx != ctx || ctx->height != GFX_HEIGHT ||
        memcmp(bind_expected.banks, banks, sizeof(banks)) ||
        memcmp(bind_expected.dirty, binding->dirty, sizeof(bind_expected.dirty))) return 0;
    for (unsigned p = 0; p < GVRAM_PLANES; ++p)
        if (memcmp(bind_expected.draw[p], ctx->draw[p], GFX_PLANE_SZ) ||
            memcmp(bind_expected.saved[p], ctx->saved[p], GFX_PLANE_SZ)) return 0;
    return 1;
}

static void native_draw_case(void)
{
    u32 a, gen, draw;
    if (gfx_enter_for(owner, 1, &a, &gen)) pc98_host_exit(1);
    unsigned writes = output_count, allocs = page_allocs, heaps = heap_allocs;
    kmemcpy(bind_expected.banks, banks, sizeof(banks));
    int rc = gfx2_screen_surface(a, 0, GFX2_ROLE_DRAW, &draw);
    if (!rc) return;
    if (rc == OS32_ERR_NOSYS && output_count == writes && page_allocs == allocs &&
        heap_allocs == heaps && !memcmp(bind_expected.banks, banks, sizeof(banks)))
        pc98_host_exit(17);
    pc98_host_exit(6);
}

void _start(void)
{
    static const u8 expected[16][3] = {
        {0,0,0}, {0,0,7}, {7,0,0}, {7,0,7}, {0,7,0}, {0,7,7}, {7,7,0}, {7,7,7},
        {0,0,0}, {0,0,15}, {15,0,0}, {15,0,15}, {0,15,0}, {0,15,15}, {15,15,0}, {15,15,15}
    };
    u32 adapter, gen;
    pc98_base_init();
    if (PARENT_CASE == 10) {
        native_draw_case();
        pc98_host_exit(0);
    }
#if (PARENT_CASE >= 1 && PARENT_CASE <= 3) || PARENT_CASE == 8 || PARENT_CASE == 11
    parent_case();
    pc98_host_exit(0);
#endif
    if (gfx2_adapter_register(display_provider_for(&gfx_backend_pc98), 0) ||
        gfx2_mode_count(0, 0, 0) != 2) pc98_host_exit(5);
    enum_case(0);
    /* An unwritten component, including black, must fail the comparison. */
    kmemset(dac, 0xff, sizeof(dac));
    if (gfx_enter_for(owner, 1, &adapter, &gen)) pc98_host_exit(1);
    for (unsigned i = 0; i < 16; ++i)
        for (unsigned c = 0; c < 3; ++c)
            if (dac[i][c] != expected[i][c]) pc98_host_exit(2);
    if (!scroll_retrace_seen) pc98_host_exit(4);
    route_cases();
    enum_case(adapter);
    u32 display, draw, result;
    GFX2_HeadInfo head;
    if (gfx2_screen_surface(adapter, 0, GFX2_ROLE_DISPLAY, &display) || !display ||
        gfx2_head_info(adapter, 0, &head) || !(head.fmt_scanout & 1) || head.scanout_sid != display) pc98_host_exit(5);
    shell_service_publish(1, 1);
    shell_service_wm_mark();
    ring3_wm_depth = 1;
    if (g_shell_service.gfx_table_get(1, sizeof(*wm), &wm)) pc98_host_exit(6);
    ring3_wm_depth = 0;
    if (pc98_planar_ctx() || page_allocs) pc98_host_exit(6);
    check_locks(display);
    unsigned raw_writes = output_count;
    if (gfx2_mode_set(adapter, 0, 1, 1, display) ||
        gfx2_mode_set(adapter, 0, 1, 2, display) != OS32_ERR_INVAL || output_count != raw_writes)
        pc98_host_exit(6);
    palette_case(adapter, gen);
    const u8 raw[] = {0x55, 0x33, 0xaa, 0xcc};
    for (unsigned p = 0; p < GVRAM_PLANES; ++p) bb[p][0] = raw[p];
    gfx_add_dirty_rect(0, 0, 32, 1);
    gfx_present_dirty();
    if (dp != 1) pc98_host_exit(6);
    for (unsigned p = 0; p < GVRAM_PLANES; ++p)
        if (banks[dp][p][0] != raw[p]) pc98_host_exit(6);
    if (PARENT_CASE == 5 || PARENT_CASE == 6) {
        if (PARENT_CASE == 5) gfx_scroll_init();
        else pc98_select_origin(1, gfx_current_height, gfx_display_page);
        unsigned start = output_count, allocs = page_allocs;
        if (PARENT_CASE == 5 && (vram_scroll_y || scroll_base() != 400*GFX_WPL)) pc98_host_exit(6);
        if (gfx2_screen_surface(adapter, 0, GFX2_ROLE_DRAW, &draw) != OS32_ERR_BUSY ||
            output_count != start || allocs != page_allocs || dp != 1 || wp != 0)
            pc98_host_exit(6);
        pc98_host_exit(0);
    }
    dac[2][0] = 15;
    kmemcpy(bind_expected.banks, banks, sizeof(banks));
    for (unsigned p = 0; p < GVRAM_PLANES; ++p)
        kmemcpy(bind_expected.saved[p], banks[dp][p], GFX_PLANE_SZ);
    unsigned before = output_count;
    unsigned dirty_allocs = heap_allocs, dirty_returns = heap_frees;
    fail_page_alloc = page_allocs + 2;
    if (gfx2_screen_surface(adapter, 0, GFX2_ROLE_DRAW, &draw) != OS32_ERR_NOSPC ||
        heap_allocs != dirty_allocs+2 || heap_frees != dirty_returns+2) pc98_host_exit(6);
    if (output_count != before || memcmp(bind_expected.banks, banks, sizeof(banks)))
        pc98_host_exit(20);
    if (gfx2_screen_surface(adapter, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(6);
    int same_mode_io =
        output_count == before + 2 && outputs[before].port == GDC_ACCESS_PAGE &&
        outputs[before].value == dp && outputs[before+1].port == GDC_ACCESS_PAGE &&
        outputs[before+1].value == (dp ^ 1);
    struct pc98_planar_ctx *ctx = pc98_planar_ctx();
    int same_mode_image = bind_matches(ctx);
    if (!same_mode_io) pc98_host_exit(18);
    u32 first_done, first_fence;
    u8 pixel = 1;
    GFX2_Op put = {.op=GFX2_OP_HOSTDATA,.dst=draw,.dw=1,.dh=1,.pitch=1,.data=(u32)&pixel};
    if (gfx2_submit(adapter, &put, 1, gen, &first_done, &first_fence) || first_done != 1 ||
        first_fence || gfx2_present_draw(adapter,0,0,0,1,1))
        pc98_host_exit(6);
    for (unsigned p = 0; p < GVRAM_PLANES; ++p) {
        u8 bit = (pixel >> p & 1) ? 0x80 : 0;
        bind_expected.draw[p][0] = bit;
        bind_expected.saved[p][0] = (raw[p] & 0x7f) | bit;
        bind_expected.banks[dp][p][0] = bind_expected.saved[p][0];
    }
    if (!bind_matches(ctx)) pc98_host_exit(19);
    if (!same_mode_image) pc98_host_exit(6);
    check_locks(display);
    if (dac[2][0] != 15 || gfx2_palette_get(adapter, 2, 1, &result) ||
        result != 0x770000) pc98_host_exit(7);
    palette_case(adapter, gen);
    u32 old[3] = {display, 0, draw};
    GFX2_SurfaceDesc desc;
    if (gfx2_screen_surface(adapter, 0, GFX2_ROLE_CLIENT, &old[1])) pc98_host_exit(6);
    if (gfx2_mode_set(adapter,0,1,1,draw) != OS32_ERR_INVAL) pc98_host_exit(6);
    if (PARENT_CASE == 7) {
        pixel = 15;
        put.dx = 8;
        if (gfx2_surface_desc(draw, &desc) ||
            gfx2_submit(adapter, &put, 1, gen, &first_done, &first_fence) ||
            first_done != 1 || first_fence) pc98_host_exit(6);
        for (unsigned p = 0; p < GVRAM_PLANES; ++p) bind_expected.draw[p][1] = 0x80;
        bind_expected.dirty[1] = 0x80;
        if (!bind_matches(ctx)) pc98_host_exit(6);
        u8 old_dac[sizeof(dac)];
        kmemcpy(old_dac, dac, sizeof(dac));
        GFX2_SurfaceDesc previous = desc;
        unsigned calls = page_allocs;
        before = output_count;
        fail_heap_alloc = heap_allocs + 2; /* layer head, row */
        if (gfx2_mode_set(adapter, 0, 1, 2, display) != OS32_ERR_NOSPC ||
            page_allocs != calls+1 || output_count != before || memcmp(old_dac, dac, sizeof(dac)) ||
            gfx2_surface_desc(draw, &desc) || memcmp(&previous, &desc, sizeof(desc)) ||
            !bind_matches(ctx)) pc98_host_exit(21);
        fail_page_alloc = page_allocs + 1;
        before = output_count;
        if (gfx2_mode_set(adapter, 0, 1, 2, display) != OS32_ERR_NOSPC ||
            output_count != before || memcmp(old_dac, dac, sizeof(dac)) ||
            gfx2_surface_desc(draw, &desc) || memcmp(&previous, &desc, sizeof(desc)) ||
            !bind_matches(ctx)) pc98_host_exit(6);
        pc98_host_exit(0);
    }
    for (unsigned p = 0; p < 4; ++p) kmemset(bb[p], 0xaa, GFX_PLANE_SZ);
    if (gfx2_mode_set(adapter, 0, 1, 2, display) || dac[1][0] != 1 ||
        palette_get_all()[1].r != 1 || gfx2_palette_get(adapter, 1, 1, &result) ||
        result != 0x110000) pc98_host_exit(8);
    if (gfx2_screen_surface(adapter, 0, GFX2_ROLE_DRAW, &draw)) pc98_host_exit(10);
    const unsigned roles[] = {GFX2_ROLE_DISPLAY, GFX2_ROLE_CLIENT, GFX2_ROLE_DRAW};
    for (unsigned i = 0; i < 3; ++i) {
        u32 sid;
        if (gfx2_surface_desc(old[i], &desc) != OS32_ERR_STALE ||
            gfx2_screen_surface(adapter, 0, roles[i], &sid) || gfx2_surface_desc(sid, &desc) ||
            desc.w != 640 || desc.h != 200 ||
            (i == 2 && desc.usage != (GFX2_USE_SCANOUT | GFX2_USE_V1))) pc98_host_exit(6);
        old[i] = sid;
    }
    if (dp || wp != 1 || gfx_display_page || scroll_base() || dirty_queue.count) pc98_host_exit(6);
    for (unsigned p = 0; p < 4; ++p)
        for (unsigned i = 0; i < GFX_PLANE_SZ; ++i)
            if (bb[p][i] != (i < 16000 ? 0 : 0xaa) ||
                (i < 16000 && (banks[0][p][i] || banks[1][p][i]))) pc98_host_exit(6);
    GFX2_Op full = {.op=GFX2_OP_FILL, .dst=draw, .dw=640, .dh=200,
                    .fg.v=1, .rop=GFX2_ROP_PATCOPY};
    u32 done, fence;
    if (gfx2_submit(adapter, &full, 1, gen, &done, &fence) ||
        gfx2_present_draw(adapter, 0, 0, 0, 640, 200) || dp != 1) pc98_host_exit(10);
    if (PARENT_CASE == 9) {
        if (gfx2_mode_set(adapter, 0, 1, 1, old[0]) || dp || wp != 1 || gfx_display_page || scroll_base())
            pc98_host_exit(6);
        for (unsigned i = 0; i < 3; ++i) {
            u32 sid;
            if (gfx2_surface_desc(old[i], &desc) != OS32_ERR_STALE ||
                gfx2_screen_surface(adapter, 0, roles[i], &sid) || gfx2_surface_desc(sid, &desc) ||
                desc.w != 640 || desc.h != 400) pc98_host_exit(6);
        }
        pc98_host_exit(0);
    }
    unsigned frees = page_frees, dirty_frees = heap_frees;
    unsigned start = output_count, flips = dp_writes, selects = wp_writes;
    if (PARENT_CASE == 4) gfx_shutdown();
    else if (gfx_leave_for(owner, adapter)) pc98_host_exit(10);
    if (dp || wp || gfx_display_page || dp_writes != flips+1 || wp_writes != selects+1 ||
        output_count != start+3 || outputs[start+2].port != GDC_GFX_CMD) pc98_host_exit(10);
    if (page_frees != frees+2 || heap_frees != dirty_frees+2 ||
        gfx2_head_info(adapter, 0, &head) || head.mode_id || head.connector_mask != 1)
        pc98_host_exit(10);
    pc98_host_exit(0);
}

/* These children never change gamma, power or the scanout surface. */
int gfx2_draw_gamma(GX *g, unsigned long head, const unsigned short *rgb) { __builtin_trap(); }
int gfx2_draw_dpms(GX *g, unsigned long head, unsigned long state) { __builtin_trap(); }
int gfx2_draw_flip(GX *g, GXSurface *next) { __builtin_trap(); }
