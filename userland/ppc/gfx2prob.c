/* Stage 5c A7/A8. Verify partial DRAW commits and mode changes on OF. */
#include "display_probe_stats.h"
#include <string.h>

enum {
    FB_WIDTH = 800,
    FB_HEIGHT = 600,
    SYNC_SHADOW = 1,
};

static int seconds;

static int report(KernelAPI *api, const char *text, int status)
{
    while (*text)
        api->shell_putchar(*text++, ATTR_WHITE);
    return status;
}

/* CLIENT carries the host rendezvous only. DRAW has separate storage. */
static int client(KernelAPI *api, OS32_LeaseView *view)
{
    OS32_SurfaceQueryResult q;
    return api->surface_query(OS32_SURFACE_CLIENT, &q) || q.count != 1 ||
           api->surface_lease(OS32_SURFACE_CLIENT, &q.desc[0].ref, OS32_SURFACE_RW, view);
}

static int drawing(KernelAPI *api, GX *g, u8 white)
{
    GXSurface *screen;
    OS32_LeaseView view;
#ifdef KDEBUG_MEASURE
    DisplayProbeStats stats;
#endif
    GXRect area = {700, 560, 24, 2}, fill = {705, 560, 14, 2};
    GXColor fg = {GX_COLOR_INDEX, white}, bg = {GX_COLOR_INDEX, white ^ 255};
    if (gfx2_draw_screen(g, &screen) || client(api, &view)) return 20;
    u8 *shadow = (u8 *)view.planes[0];
    if (gfx2_draw_fill(screen, area, bg) || gfx2_draw_present(g, NULL)) return 21;
    if (gfx2_draw_fill(screen, fill, fg) || gfx2_draw_flush(g)) return 22;
    if (checkpoint(api, seconds, shadow, 'b')) goto timeout;
#ifdef KDEBUG_MEASURE
    probe_stats_begin(api, &stats);
#endif
    if (gfx2_draw_present(g, &(GXRect){705, 560, 6, 2})) return 23;
#ifdef KDEBUG_MEASURE
    if (!probe_stats_match(api, &stats, 16, 1))
        return report(api, "GFX2 present counters failed\n", 24);
#endif
    if (checkpoint(api, seconds, shadow, 'p')) goto timeout;
    if (gfx2_draw_present(g, &fill)) return 25;
    u8 row[48];
    if (gfx2_draw_get(screen, area, row, 24)) return 26;
    for (int y = 0; y < 2; y++)
        for (int x = 700; x < 724; x++)
            if (row[y * 24 + x - 700] != (x >= 705 && x < 719 ? white : (white ^ 255)))
                return 26;
#ifdef KDEBUG_MEASURE
    probe_stats_begin(api, &stats);
#endif
    if (gfx2_draw_present(g, &fill)) return 27;
#ifdef KDEBUG_MEASURE
    if (!probe_stats_match(api, &stats, 0, 0)) return 27;
#endif
    if (checkpoint(api, seconds, shadow, 'e')) goto timeout;
    fill.y = 0;
    if (gfx2_draw_fill(screen, fill, fg)) return 35;
#ifdef KDEBUG_MEASURE
    probe_stats_begin(api, &stats);
#endif
    if (gfx2_draw_present(g, &fill)) return 35;
#ifdef KDEBUG_MEASURE
    if (!probe_stats_match(api, &stats, 0, 1)) return 35;
#endif
    if (api->surface_unlease(view.token)) return 28;
    u32 small;
    if (api->gfx2_surface_create(0, 8, 2, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                 GFX2_USE_SCANOUT, &small)) return 28;
    if (gfx2_draw_mode(g, 2) != OS32_ERR_INVAL ||
        api->gfx2_mode_set(0, 0, 1, 1, small) != OS32_ERR_INVAL ||
        api->gfx2_surface_free(small)) return 29;
    if (gfx2_draw_mode(g, 1) || gfx2_draw_screen(g, &screen) || client(api, &view) ||
        gfx2_draw_fill(screen, area, fg) || gfx2_draw_present(g, &area)) return 30;
    shadow = (u8 *)view.planes[0];
    if (checkpoint(api, seconds, shadow, 'm')) goto timeout;
    if (gfx2_draw_fill(screen, area, bg) || gfx2_draw_present(g, &area)) return 31;
    if (checkpoint(api, seconds, shadow, 'f')) goto timeout;
    return api->surface_unlease(view.token) ? 31 : 0;

timeout:
    api->surface_unlease(view.token);
    return 1;
}

int main(int argc, char **argv, KernelAPI *api)
{
    seconds = diag_option(api, &argc, argv, DIAG_PROBE_SECONDS, DIAG_MODES);
    if (seconds <= 0) return 1;
    GFX2_AdapterInfo adapter;
    GFX2_HeadInfo head;
    GFX2_ConnectorInfo connector;
    GFX2_ModeInfo mode;
    GFX2_Caps caps;
    u32 generation = 0;
    u8 edid[128];
    const u32 index8 = 1u << GFX2_FMT_INDEX8;
    /* The public query adds the SYSMEM formats 1..8 to the provider's surface masks. */
    const u32 sysmem = (2u << GFX2_FMT_L8) - (1u << GFX2_FMT_INDEX8);

    if (argc == 2 && !strcmp(argv[1], "lease")) {
        /* A9d: close revokes the CLIENT mapping. */
        OS32_LeaseView view;
        GX *g;
        if (gfx2_draw_enter(0, &g) || client(api, &view)) return 1;
        volatile u32 *plane = (volatile u32 *)view.planes[0];
        if (!plane || gfx2_draw_close(g)) return 1;
        report(api, "lease released\n", 0);
        *plane = 0;
        return 0;
    }
    if (argc == 3 && !strcmp(argv[1], "draw")) {
        GX *g;
        if (gfx2_draw_enter(0, &g)) return 20;
        int rc = drawing(api, g, !strcmp(argv[2], "255") ? 255 : 0);
        int closed = gfx2_draw_close(g);
        if (rc || closed) return rc ? rc : 31;
        return report(api, "GFX2 drawing OK\n", 0);
    }
    if (argc == 2 && (!strcmp(argv[1], "shutdown") || !strcmp(argv[1], "shutdown-off"))) {
        u32 scan;
        GX *g;
        if (gfx2_draw_enter(0, &g)) return 33;
        if (api->gfx2_surface_create(0, 800, 600, GFX2_FMT_INDEX8, GFX2_POOL_SYSMEM,
                                     GFX2_USE_SCANOUT, &scan)) return 33;
        if (gfx2_draw_close(g)) return 34;
        if (api->gfx2_mode_set(0, 0, 1, 1, scan) != OS32_ERR_BUSY ||
            api->gfx2_present_draw(0, 0, 704, 560, 8, 2) != OS32_ERR_BUSY) return 34;
        if (!strcmp(argv[1], "shutdown-off")) return 0;
        report(api, "GFX2 display restored\n", 0);
        if (diag_wait(api, seconds, api->kbd_trygetkey, 'r') < 0) return 1;
        return 0;
    }
    if (argc == 2 && !strcmp(argv[1], "owner"))
        return api->gfx2_present_draw(0, 0, 0, 0, 0, 0) == OS32_ERR_BUSY ? 0 : 32;
    if (argc == 2 && !strcmp(argv[1], "owned-child")) {
        int kind, code;
        GX *g;
        if (gfx2_draw_enter(0, &g)) return 33;
        api->exec_run("/bin/gfx2prob.bin owner");
        if (api->exec_last_result(&kind, &code) || kind != EXEC_KIND_EXITED || code) return 36;
        if (gfx2_draw_close(g)) return 34;
        return 0;
    }
    if (api->gfx2_adapter_count() != 1)
        return report(api, "GFX2 adapter count failed\n", 1);
    if (api->gfx2_adapter_info(0, &adapter) || strcmp(adapter.driver, "of_fb") ||
        adapter.heads != 1 || adapter.connectors != 1 || !(adapter.flags & GFX2_AF_ACTIVE) ||
        api->gfx2_adapter_gen(0, &generation) || !generation)
        return report(api, "GFX2 adapter info failed\n", 2);
    if (api->gfx2_head_info(0, 0, &head) || head.head != 0 || !head.attached ||
        head.connector_mask != 1 || head.w != FB_WIDTH || head.h != FB_HEIGHT ||
        head.fmt_scanout != index8)
        return report(api, "GFX2 head failed\n", 3);
    if (api->gfx2_connector_info(0, 0, &connector) || connector.id != 0 ||
        connector.type != GFX2_CONN_VGA || connector.status != GFX2_CONN_ON ||
        connector.possible_heads != 1 || connector.edid_blocks != 0)
        return report(api, "GFX2 connector failed\n", 4);
    if (api->gfx2_mode_count(0, 0, GFX2_FMT_INDEX8) != 1 ||
        api->gfx2_mode_count(0, 0, GFX2_FMT_RGB565) != 0 ||
        api->gfx2_mode_get(0, 0, GFX2_FMT_INDEX8, 0, &mode) ||
        mode.id != 1 || mode.fmt != GFX2_FMT_INDEX8 || head.mode_id != mode.id)
        return report(api, "GFX2 mode failed\n", 5);
    if (mode.w != FB_WIDTH || mode.h != FB_HEIGHT)
        return report(api, "GFX2 mode dimensions failed\n", 6);
    if (api->gfx2_caps(0, &caps, sizeof(caps)) || caps.size != sizeof(caps) ||
        caps.adapter != 0 || caps.backend_kind != adapter.backend_kind ||
        caps.heads != 1 || caps.connectors != 1 || caps.palette_entries != 0 ||
        caps.fmt_surface != (index8 | sysmem) || caps.fmt_render2d != (index8 | sysmem) ||
        caps.fmt_scanout != index8 || !caps.caps2d_sw || caps.caps2d_hw ||
        caps.max_w != FB_WIDTH || caps.max_h != FB_HEIGHT ||
        caps.cpu_direct != 1 || caps.sync_mode != SYNC_SHADOW || caps.sync_profile[0])
        return report(api, "GFX2 caps failed\n", 7);

    /* A fixed connector without EDID reports NOSYS for block zero. */
    memset(edid, 0xa5, sizeof(edid));
    if (api->gfx2_connector_edid(0, 0, 0, edid) != OS32_ERR_NOSYS)
        return report(api, "GFX2 EDID result failed\n", 8);
    for (unsigned i = 0; i < sizeof(edid); i++)
        if (edid[i] != 0xa5)
            return report(api, "GFX2 EDID buffer changed\n", 9);
    return report(api, "GFX2 OK\n", 0);
}
