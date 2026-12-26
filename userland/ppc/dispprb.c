/* Stage 5c A5/A6: OF INDEX8, CLIENT and DRAW transfer accounting. */
#include "display_probe_stats.h"
#include "../../sys/include/app_ids.h"
#include <stdio.h>
#include <string.h>

static int seconds;

static int report(KernelAPI *api, const char *text, int status)
{
    while (*text)
        api->shell_putchar(*text++, ATTR_WHITE);
    return status;
}

static int report_head(KernelAPI *api, const GFX2_HeadInfo *head)
{
    char line[160];

    snprintf(line, sizeof(line),
             "DISPLAY HEAD %lu %lu %lu %lu %d %d %u %u %lu %lu %lu %u %u\n",
             head->mode_id, head->head, head->attached, head->connector_mask,
             head->x, head->y, (unsigned)head->w, (unsigned)head->h,
             head->rotation, head->scanout_sid, head->fmt_scanout,
             (unsigned)head->max_w, (unsigned)head->max_h);
    return report(api, line, 0);
}

static int create_tile(KernelAPI *api, u32 *sid)
{
    return api->gfx2_surface_create(0, 8, 2, GFX2_FMT_INDEX8,
                                    GFX2_POOL_SYSMEM, GFX2_USE_RENDER2D, sid);
}

static int lifecycle(KernelAPI *api, const char *mode)
{
    const u32 mark = 0xa5a5a5a5;
    u32 sid = mark, gen = mark, pitch = mark, done = mark, fence = mark;
    u32 completed = mark, failed = mark, after = mark;
    void *va = (void *)mark;
    if (!strcmp(mode, "capacity")) {
        unsigned count = 0;
        int rc;
        while (!(rc = create_tile(api, &sid))) count++;
        if (!count || rc != OS32_ERR_NOSPC) return 20;
        char line[48];
        snprintf(line, sizeof(line), "free tiles %u\n", count);
        return report(api, line, 0);
    }
    if (!strcmp(mode, "child-exit")) {
        /* Observe owner teardown before the resident shell can restore the screen. */
        if (api->gfx2_adapter_gen(0, &gen)) return 29;
        api->exec_run("/bin/dispprb.bin leave");
        int kind, code;
        if (api->exec_last_result(&kind, &code) || kind != EXEC_KIND_EXITED || code) return 28;
        if (api->gfx2_adapter_gen(0, &after)) return 29;
        if (gen == after) return report(api, "child left display active\n", 31);
        return report(api, "child display restored\n", 0);
    }
    if (!strcmp(mode, "shutdown")) {
        if (api->gfx2_display_leave(0) != OS32_ERR_INVAL) return 21;
        return report(api, "shutdown only\n", 0);
    }
    GX *g;
    if (gfx2_draw_enter(0, &g)) return 21;
    if (api->gfx2_adapter_gen(0, &gen) || gen == mark) return 21;
    int rc = create_tile(api, &sid);
    if (rc == OS32_ERR_NOSYS) return report(api, "tile provider absent\n", 22);
    if (rc || sid == mark) return 23;
    if (!strcmp(mode, "fault")) {
        report(api, "tile allocated\n", 0);
        __asm__ volatile("trap" : : : "memory");
        return 24;
    }
    if (!strcmp(mode, "leave")) return report(api, "tile left\n", 0);
    GFX2_Op fill = {.op = GFX2_OP_FILL, .dst = sid, .dw = 8, .dh = 2,
                    .rop = GFX2_ROP_PATCOPY, .fg = {.v = 7}};
    if (api->gfx2_submit(0, &fill, 1, gen, &done, &fence) || done != 1 ||
        fence == mark || api->gfx2_fence_wait(0, fence, 1000) ||
        api->gfx2_fence_query(0, &completed, &failed) ||
        completed == mark || failed == mark || (i32)(completed - fence) < 0 ||
        (failed && (i32)(failed - fence) >= 0)) return 25;
    if (api->gfx2_lock(sid, GFX2_LOCK_READONLY, &va, &pitch) ||
        !va || va == (void *)mark || pitch == mark || pitch < 8) return 26;
    int drawn = ((u8 *)va)[pitch + 7] == 7;
    if (api->gfx2_unlock(sid) || !drawn || api->gfx2_surface_free(sid)) return 27;
    api->exec_run("/bin/hello.bin ok");
    int kind = -1, code = -1;
    if (api->exec_last_result(&kind, &code) || kind != EXEC_KIND_EXITED || code != 7) return 28;
    if (api->gfx2_adapter_gen(0, &after)) return 29;
    if (after != gen) return report(api, "child changed generation\n", 30);
    if (gfx2_draw_close(g)) return 31;
    return report(api, "tile drawn\n", 0);
}

static int screen_owner(KernelAPI *api)
{
    GFX2_SessionInfo info;
    return api->gfx2_session_info(0, &info) ? -1 : (int)info.owner_app;
}

/* Rotate DRAW one row, saving the exposed row before the overlapping copy. */
static int scroll(GX *g, GXSurface *screen, int up)
{
    u8 row[800];
    GXRect first = {0, up ? 0 : 599, 800, 1};
    GXRect last = {0, up ? 599 : 0, 800, 1};
    GXRect src = {0, up ? 1 : 0, 800, 599};
    GXRect dst = {0, up ? 0 : 1, 800, 599};
    return gfx2_draw_get(screen, first, row, sizeof(row)) ||
           gfx2_draw_copy(screen, dst, screen, src, NULL) ||
           gfx2_draw_put(screen, last, row, sizeof(row)) ||
           gfx2_draw_present(g, NULL);
}

static int paint(GX *g, GXSurface *screen, GXRect r, u8 color)
{
    return gfx2_draw_fill(screen, r, (GXColor){GX_COLOR_INDEX, color}) ||
           gfx2_draw_present(g, &r);
}

static int present_probe(KernelAPI *api, const char *mode, u8 white)
{
    OS32_SurfaceQueryResult q;
    OS32_LeaseView view;
    GFX2_SurfaceDesc desc;
    u32 sid = 0xa5a5a5a5, app, owner, generation;
    if (api->caller_identity(&app, &owner, &generation)) return 40;
    if (!strcmp(mode, "v1-child") || !strcmp(mode, "v1-scroll-child")) {
        int current = screen_owner(api);
        if (current < 0 || current == (int)app || current == APP_ID_SHELL) return 41;
        return api->gfx2_present_draw(0, 0, 704, 560, 8, 16) == OS32_ERR_BUSY ? 0 : 41;
    }
    GX *g;
    GXSurface *screen, *canvas;
    int shutdown = !strcmp(mode, "v1-shutdown");
    int rc = !strcmp(mode, "v1-init") ? gfx2_draw_enter_200(&g, &canvas)
                                      : gfx2_draw_enter(0, &g);
    if (rc || screen_owner(api) != (int)app || gfx2_draw_screen(g, &screen))
        return report(api, "DISPLAY init absent\n", 42);
    if (api->gfx2_screen_surface(0, 0, GFX2_ROLE_CLIENT, &sid) ||
        api->gfx2_surface_desc(sid, &desc) || desc.w != 800 || desc.h != 600)
        return 43;
    if (api->surface_query(OS32_SURFACE_CLIENT, &q) || q.count != 1 ||
        q.desc[0].pitch < 800 || q.desc[0].height != 600 ||
        api->surface_lease(OS32_SURFACE_CLIENT, &q.desc[0].ref, OS32_SURFACE_RW, &view))
        return 44;
    u32 pitch = q.desc[0].pitch;
    u8 *shadow = (u8 *)view.planes[0];
    if (!strcmp(mode, "v1-scroll") || !strcmp(mode, "v1-scroll-restore")) {
        for (int y = 0; y < 600; y++)
            memset(shadow + y * pitch + 704, y % 7 == 1 || y % 7 == 4 ? white : white ^ 255, 4);
        if (gfx2_draw_put(screen, (GXRect){704, 0, 4, 600}, shadow + 704, pitch) ||
            gfx2_draw_present(g, NULL)) return 54;
        if (checkpoint(api, seconds, shadow, 'b')) goto timeout;
        if (scroll(g, screen, 1)) return 54;
        if (checkpoint(api, seconds, shadow, 'u')) goto timeout;
        if (paint(g, screen, (GXRect){705, 299, 1, 1}, white)) return 54;
        if (checkpoint(api, seconds, shadow, 'p')) goto timeout;
        if (scroll(g, screen, 0)) return 54;
        if (checkpoint(api, seconds, shadow, 'd')) goto timeout;
        api->exec_run("/bin/dispprb.bin v1-scroll-child");
        int kind, code;
        if (api->exec_last_result(&kind, &code) || kind != EXEC_KIND_EXITED || code) return 54;
        if (checkpoint(api, seconds, shadow, 'c')) goto timeout;
        if (!strcmp(mode, "v1-scroll")) return api->surface_unlease(view.token) || gfx2_draw_close(g) ? 48 : 0;
#ifdef KDEBUG_MEASURE
        DisplayProbeStats stats;
        GFX_Stats delta;
        probe_stats_begin(api, &stats);
        u32 start = stats.status ? 0 : api->get_tick();
#endif
        for (int i = 0; i < 4; i++) if (scroll(g, screen, 1)) return 54;
#ifdef KDEBUG_MEASURE
        u32 elapsed = stats.status ? 0 : api->get_tick() - start;
        int stats_rc = probe_stats_end(api, &stats, &delta);
        if (stats_rc && stats_rc != OS32_ERR_NOSYS) return 55;
        /* The OF probe mode reserves the top 64 rows and copies each visible
         * row on every scroll. Each rotation now commits DRAW once. */
        if (!stats_rc && (delta.present_bytes != 4u * desc.w * (desc.h - 64u) ||
                          delta.commits != 4)) return 55;
#endif
        if (api->surface_unlease(view.token)) return 48;
        if (gfx2_draw_close(g) ||
            api->gfx2_present_draw(0, 0, 0, 0, 800, 600) != OS32_ERR_BUSY) return 48;
        if (api->surface_query(OS32_SURFACE_CLIENT, &q) || q.count != 1 ||
            api->surface_lease(OS32_SURFACE_CLIENT, &q.desc[0].ref, OS32_SURFACE_RW, &view))
            return 46;
        if (checkpoint(api, seconds, (u8 *)view.planes[0], 't')) {
            api->surface_unlease(view.token);
            return 1;
        }
        if (api->surface_unlease(view.token)) return 48;
        if (gfx2_draw_enter(0, &g) || gfx2_draw_screen(g, &screen)) return 46;
        if (api->surface_query(OS32_SURFACE_CLIENT, &q) || q.count != 1 ||
            api->surface_lease(OS32_SURFACE_CLIENT, &q.desc[0].ref, OS32_SURFACE_RW, &view))
            return 46;
        shadow = (u8 *)view.planes[0];
        memset(shadow + 65 * q.desc[0].pitch + 704, white, 4);
        memset(shadow + 66 * q.desc[0].pitch + 704, white ^ 255, 4);
        if (gfx2_draw_put(screen, (GXRect){704, 65, 4, 2},
                          shadow + 65 * q.desc[0].pitch + 704, q.desc[0].pitch) ||
            gfx2_draw_present(g, NULL)) return 46;
        if (checkpoint(api, seconds, shadow, 'r')) goto timeout;
#ifdef KDEBUG_MEASURE
        if (!stats_rc) {
            char timing[96];
            snprintf(timing, sizeof(timing), "DISPLAY scroll 4 calls ticks=%lu bytes=%lu\n",
                     (unsigned long)elapsed, (unsigned long)delta.present_bytes);
            report(api, timing, 0);
        }
#endif
        return api->surface_unlease(view.token) || gfx2_draw_close(g) ? 48 : 0;
    }
    if (!strcmp(mode, "v1-framebuffer")) {
        GFX2_SessionInfo info;
        GFX2_HeadInfo head;
#ifdef KDEBUG_MEASURE
        DisplayProbeStats stats;
#endif
        if (api->gfx2_head_info(0, 0, &head) || head.w != 800 || head.h != 600 ||
            api->gfx2_session_info(0, &info) || info.display_fmt != GFX2_FMT_INDEX8 ||
            info.colors != 256 || info.lease_mask ||
            info.lease_first != 16 || info.lease_count != 240) return 49;
        if (!shadow || q.desc[0].planes != 1 || q.desc[0].width != desc.w ||
            q.desc[0].height != desc.h || desc.pitch != pitch)
            return report(api, "DISPLAY framebuffer failed\n", 50);
        if (gfx2_draw_present(g, NULL)) return 50;
#ifdef KDEBUG_MEASURE
        probe_stats_begin(api, &stats);
#endif
        if (paint(g, screen, (GXRect){705, 560, 6, 2}, white)) return 52;
#ifdef KDEBUG_MEASURE
        if (!probe_stats_match(api, &stats, 16, 1))
            return report(api, "DISPLAY counters failed\n", 52);
        probe_stats_begin(api, &stats);
#endif
        if (paint(g, screen, (GXRect){705, 0, 6, 1}, white)) return 53;
#ifdef KDEBUG_MEASURE
        if (!probe_stats_match(api, &stats, 0, 1)) return 53;
#endif
        /* At the existing screen checkpoint, the rightmost pixel in row
         * 579 is white. Its neighbour and the next row remain inverted. */
        u8 edge[64];
        GXRect band = {768, 579, 32, 2};
        if (paint(g, screen, band, white ^ 255) ||
            gfx2_draw_get(screen, band, edge, 32)) return 53;
        edge[31] = white;
        if (gfx2_draw_put(screen, (GXRect){768, 579, 32, 1}, edge, 32)) return 53;
#ifdef KDEBUG_MEASURE
        probe_stats_begin(api, &stats);
#endif
        if (gfx2_draw_present(g, NULL)) return 53;
#ifdef KDEBUG_MEASURE
        if (!probe_stats_match(api, &stats, 32, 1)) return 53;
        probe_stats_begin(api, &stats);
#endif
        if (gfx2_draw_present(g, NULL)) return 53;
#ifdef KDEBUG_MEASURE
        if (!probe_stats_match(api, &stats, 0, 0)) return 53;
#endif
        if (gfx2_draw_get(screen, band, edge, 32) || edge[30] != (white ^ 255) ||
            edge[31] != white || edge[63] != (white ^ 255)) return 53;
    }
    GXRect block = {704, 560, 96, 16};
    if (paint(g, screen, block, white ^ 255)) return 45;
    if (shutdown) {
        if (api->surface_unlease(view.token)) return 45;
        if (gfx2_draw_close(g)) return 45;
        if (api->surface_query(OS32_SURFACE_CLIENT, &q) || q.count != 1 ||
            api->surface_lease(OS32_SURFACE_CLIENT, &q.desc[0].ref, OS32_SURFACE_RW, &view))
            return 46;
        shadow = (u8 *)view.planes[0];
    }
    if (checkpoint(api, seconds, shadow, 'b')) goto timeout;
    if (shutdown) {
        if (api->gfx2_present_draw(0, 0, 704, 560, 8, 16) != OS32_ERR_BUSY) return 47;
    } else if (gfx2_draw_fill(screen, block, (GXColor){GX_COLOR_INDEX, white}) ||
               gfx2_draw_flush(g)) return 47;
    else if (!strcmp(mode, "v1-owner")) {
        int kind, code;
        api->exec_run("/bin/dispprb.bin v1-child");
        if (api->exec_last_result(&kind, &code) || kind != EXEC_KIND_EXITED || code)
            return 47;
    } else {
        int edge = !strcmp(mode, "v1-edge");
        int small = !strcmp(mode, "v1-init") || !strcmp(mode, "v1-framebuffer");
        GXRect r = {edge ? 799 : 704, 560, edge ? 1 : small ? 8 : 64, 16};
        if (gfx2_draw_present(g, !strcmp(mode, "v1-full") ? NULL : &r)) return 47;
    }
    if (checkpoint(api, seconds, shadow, 'e')) goto timeout;
    if (api->surface_unlease(view.token)) return 48;
    return shutdown ? 0 : gfx2_draw_close(g);

timeout:
    api->surface_unlease(view.token);
    if (!shutdown) gfx2_draw_close(g);
    return 1;
}

int main(int argc, char **argv, KernelAPI *api)
{
    seconds = diag_option(api, &argc, argv, DIAG_PROBE_SECONDS, DIAG_MODES);
    if (seconds <= 0) return 1;
    const u32 marker = 0xa5a5a5a5u;
    u32 seen = marker;
    const u32 rgb = 0x00ffffff;
    static const u16 gamma[768] = {0};
    GFX2_HeadInfo before, after;

    if (argc == 2 && !strcmp(argv[1], "osri-fault")) {
        api->osri_show((const char *)1, 1);
        return report(api, "OSRI fault returned\n", 55);
    }
    /* The shell appends the newline when an external command exits successfully. */
    if (argc == 2 && !strcmp(argv[1], "osri-fixed")) {
        GX *g;
        if (gfx2_draw_enter(0, &g)) return 54;
        int rc = api->osri_show("/bin/fixed.osr", 1);
        if (gfx2_draw_close(g)) return 54;
        return rc == GFX_OSRI_SHOW_CANCELLED ? report(api, "OSRI ESC", 0)
                                            : report(api, "OSRI fixed failed\n", 54);
    }
    if (argc == 2 && !strcmp(argv[1], "osri")) {
        const char *path = "/bin/rows.osr";
        u32 adapter, gen;
        if (api->gfx2_display_enter(GFX2_ENTER_BUILTIN, &adapter, &gen))
            return report(api, "OSRI enter failed\n", 53);
        int rc = api->osri_show(path, 2000);
        int ok = rc == GFX_OSRI_SHOW_DONE &&
            api->osri_show("", 1) == OS32_ERR_INVAL &&
            api->osri_show(path, 0) == OS32_ERR_INVAL &&
            api->osri_show(path, GFX_OSRI_SHOW_MAX_MS + 1) == OS32_ERR_INVAL;
        (void)api->gfx2_display_leave(adapter);
        if (rc == OS32_ERR_NOSYS) return report(api, "OSRI NOSYS", 0);
        if (!ok) return report(api, "OSRI failed\n", 53);
        if (diag_wait(api, seconds, api->kbd_trygetkey, 'r') < 0) return 1;
        return report(api, "OSRI DONE", 0);
    }
    if ((argc == 2 || argc == 3) && !strncmp(argv[1], "v1-", 3))
        return present_probe(api, argv[1], argc == 3 && !strcmp(argv[2], "255") ? 255 : 0);
    if (argc == 2 && strcmp(argv[1], "head")) return lifecycle(api, argv[1]);
    if (screen_owner(api) != APP_ID_SHELL)
        return report(api, "DISPLAY owner failed\n", 1);
    if (api->gfx2_head_info(0, 0, &before) || !before.attached)
        return report(api, "DISPLAY OF head missing\n", 2);
    if (argc == 2 && !strcmp(argv[1], "head"))
        return report_head(api, &before);
    if (api->gfx2_vblank_wait(0, 1, 0, 1, &seen) != OS32_ERR_INVAL ||
        seen != marker)
        return report(api, "DISPLAY vblank validation failed\n", 3);
    if (api->gfx2_vblank_wait(0, 0, 0, 1, &seen) != OS32_ERR_NOSYS ||
        seen != marker)
        return report(api, "DISPLAY vblank support failed\n", 4);

    /* RSH runs this application as a child of the CUI display owner. */
    if (api->gfx2_palette(0, 0, 1, &rgb) != OS32_ERR_BUSY ||
        api->gfx2_gamma(0, 0, gamma) != OS32_ERR_BUSY ||
        api->gfx2_cursor_move(0, 0, 5, 5) != OS32_ERR_BUSY ||
        api->gfx2_cursor_show(0, 0, 1) != OS32_ERR_BUSY ||
        api->gfx2_dpms(0, 0, GFX2_DPMS_OFF) != OS32_ERR_BUSY)
        return report(api, "DISPLAY ownership checks failed\n", 5);
    if (api->gfx2_head_info(0, 0, &after) ||
        before.mode_id != after.mode_id || before.connector_mask != after.connector_mask ||
        before.w != after.w || before.h != after.h || before.attached != after.attached ||
        screen_owner(api) != APP_ID_SHELL)
        return report(api, "DISPLAY state changed\n", 6);
    report_head(api, &before);
    return report(api, "DISPLAY OK\n", 0);
}
