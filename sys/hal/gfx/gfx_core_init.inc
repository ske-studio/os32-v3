/* 400/200 行の初期化。packed 系はどちらの入口でも native 解像度を使う。 */
static void gfx_init_mode(u32 request)
{
    int legacy200 = request & 1;
    int pref = (request & GFX2_ENTER_BUILTIN) ? DISPLAY_BUILTIN_PREF : display_provider_preference();
    if (!con_sink_is_enabled() && res_owner_get() == APP_ID_SHELL) {
        unsigned int flags;
        if (input_display_restore_lock(&flags) < 0) return;
        appslot_gfx_resource_acquire(APP_ID_SHELL);
        irq_restore(flags);
    }
    palette_shadow_reset();
    gfx2_pal_reset16();
    display_provider_raster_reset();
    gfx_init_gen++;
    gfx_started = 0;
    /* GDC 初期化より前にバックエンドを決める。 */
    int initialized = gfx_select_and_init_backend(pref, legacy200);
    if (initialized < 0) return;
    if (gfx2_register_selected()) {
        display_provider_console_return();
        return;
    }
    if (initialized) {
        const GfxMode *mode = gfx_backend_mode(g_backend);
        if (gfx_reinit_surfaces(1)) return;
        gfx_started = bb[0] != 0;
        if (gfx_started && mode) gfx_current_height = mode->height;
        if (g_backend->enter) g_backend->enter();
        KDEBUG_ACCOUNT(gfx_diag_init());
        return;   /* packed の高さは共通側が選択モードから取得する */
    }

    int plane_sz = legacy200 ? GFX_PLANE_SZ_200 : GFX_PLANE_SZ;
    gfx_current_height = gfx_backend_mode(g_backend)->height;
    /* 400 行では bind 前、200 行ではページ設定後にリセットしていた順を保つ。 */
    if (!legacy200) gfx_reset_page_history();
    gfx_bind_client(); /* retain 400-line plane stride in both modes */
    const struct gfx_provider *provider = display_provider_for(g_backend);
    if (!bb[0] || !provider || !provider->start_selected_mode ||
        provider->start_selected_mode(legacy200, bb, plane_sz) < 0) {
        gfx_reinit_surfaces(1);
        KDEBUG_ACCOUNT(gfx_diag_init());
        return;
    }
    if (gfx_reinit_surfaces(1)) return;
    gfx_started = 1;

    /* 表示出力を有効化 (9801 の enter は空)。 */
    if (g_backend && g_backend->enter) g_backend->enter();
    KDEBUG_ACCOUNT(gfx_diag_init());
}
