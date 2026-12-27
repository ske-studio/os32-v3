static int gfx2_register_selected(void)
{
    return display_provider_register_selected(display_provider_for(g_backend));
}

int shutdown_display(bool started)
{
    if (pc98_display_stop) pc98_display_stop();
    struct gfx2_adapter *a0 = gfx2_active();
    bool bound = false, stopped = false;
    for (u32 h = 0; a0 && h < a0->heads; h++) {
        if (!a0->head[h].binding.alias) continue;
        bound = true;
        gfx2_binding_invalidate(&a0->head[h].binding);
    }
    display_provider_raster_reset();
    gfx_started = 0;
    gfx_policy_reeval();
    gfx_reinit_surfaces(0);
    /* Revoke v1 leases even when the console already owns the live scanout. */
    u32 key = display_provider_key(g_backend);
    if (!key || devres_current() != key) goto rebind;
    if (!started) {
        display_provider_cancel(g_backend);
        devres_release(key);
        goto rebind;
    }
    /* 表示出力を戻し (leave)、バックエンドのハードウェア終了処理へ。
     * 9801 では leave は空、shutdown がフリップ解除 + GDC 表示停止を行う
     * (旧 gfx_shutdown の本体は backend_pc98.c の pc98_shutdown に移設)。 */
    gfx2_prop_before_stop(a0);
    if (g_backend && g_backend->leave) g_backend->leave();
    if (g_backend && g_backend->shutdown) g_backend->shutdown();
    bool fallback = display_provider_restore_fallback(g_backend);
    if (a0) gfx2_detach_stopped_heads(a0);
    devres_release(key);
    if (fallback) {
        gfx_current_height = GFX_HEIGHT;
        gfx_flip_enabled = gfx_display_page = 0;
        /* The selected output is now 98 even while GeForce remains usable. */
        gfx_select_mode(display_provider_fallback(), 0);
        g_backend = display_provider_fallback();
        int rc = gfx2_register_selected();
        gfx_bind_client();
        if (rc) {
            /* Restore the console with graphics leases still unpublished. */
            display_provider_console_return();
            return bound ? OS32_ERR_IO : 0;
        }
    }
    stopped = a0 && a0->provider && a0->provider->stop_before_detach &&
              a0->state != GFX2_AD_LOST_HELD;
rebind:
    gfx2_planar_head_mode(a0, 0);
    if (bound)
        for (u32 h = 0; h < a0->heads; h++) gfx2_binding_release(a0, &a0->head[h].binding);
    /* Stop may have retired the last DRAW after HAL last sampled its fence. */
    if (stopped) gfx2_fence_drain_stopped(a0);
    /* Restore the idle adapter before CLIENT aliases are rebuilt.
     * Keep the console in text mode, without starting the saved backend. */
    int restore_rc = 0;
    if (cui_saved_backend) {
        g_backend = cui_saved_backend;
        cui_saved_backend = NULL;
        restore_rc = gfx2_register_selected();
    }
    gfx_reinit_surfaces(1);
    display_provider_console_return();
    if (restore_rc) return restore_rc;
    return bound && a0->state == GFX2_AD_LOST_HELD ? OS32_ERR_IO : 0;
}

void gfx_shutdown(void)
{
    if (display_busy(0)) return;
    /* Internal cleanup/WM remains trusted. In GUI, USER may stop only its own
     * fullscreen display, never acquire it merely by calling shutdown. */
    extern int ring3_call_from_user(void);
    if (ring3_call_from_user() && con_sink_is_enabled()) {
        struct caller_access caller;
        if (!caller_access_get_user(&caller) ||
            caller.app_id != appslot_gfx_owner()) return;
        if (caller.app_id >= APP_ID_MIN) {
            (void)gfx2_session_stop(caller.app_id, appslot_get(caller.app_id)->exec_gen);
            return;
        }
    }
    (void)shutdown_display(gfx_started);
}
