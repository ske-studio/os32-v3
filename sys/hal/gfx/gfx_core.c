#include "kdebug_measure.h"
#include "gfx_lifecycle.h"
#include "v2/session.h"
#include "v2/layer_private.h"
#include "gfx_present_contract.h"
#include "sys/input/input_context.h"
#include "serial_diag.h"
#include "memmap.h"
#include "gfx_internal.h"
#include "gfx_policy.h"
#include "gfx_hal.h"
#include "v2/gfx2_int.h"
#include "pc98_display.h"
#pragma weak pc98_display_stop
#include "gfx_emergency.h"
#include "display_restore.h"
#include "display_provider.h"
#include "os32_kapi_shared.h"
#include "kstring.h"
#include "console_dual.h"
#include "con_sink.h"     /* con_sink_is_enabled — GUI 中かどうか (票 T8) */
#include "console.h"      /* shell_print — 拒否を端末へ (票 T8-2) */
#include "pgalloc.h"      /* 台帳: 予約・BB・SURFACE (TASK_T1_LEDGER §3-8) */
#include "paging.h"       /* paging_map_phys: ⑥ の窓の写像 */
#include "kprintf.h"
#ifdef GFX_MEASURE_DIAG
#include "kdebug_resident_contract.h"
#include "kselftest.h"
#endif
#include "gui.h"
#include "../../kern/exec/surface_query.h"
#include "../../kern/exec/appslot.h"
#include "../../kern/exec/exec.h"

/* 画面の所有者の表は sys/kern/exec/appslot.c にある (判定材料が AppSlot にあり、
 * ホストで試験できるため)。gfx/ は -Iexec を持たないので、sys/kern/console/con_sink.c
 * が res_owner_get を引くのと同じ流儀で extern 宣言する。 */
extern int ring3_call_from_user(void);
extern int res_owner_get(void);
extern int appslot_gfx_claim(int gui_mode);
extern int appslot_gfx_owner(void);

/* ======================================================================== */
/*  バックバッファ (boot 時の連続 pool, 128KB)                          */
/* ======================================================================== */
u8 *bb_b, *bb_r, *bb_g, *bb_i;

int gfx_current_height = GFX_HEIGHT;  /* current display: planar 200/400, packed = selected mode height */

u8 *bb[SURFACE_QUERY_MAX];

DirtyRectQueue dirty_queue = {0};
DirtyRectQueue prev_dirty = {0};   /* 前フレームdirty (ステイルページ対策) */

int gfx_flip_enabled = 0;
int gfx_display_page = 0;
int gfx_scroll_page;   /* Page used when SAD was last programmed. */

/* ======================================================================== */
/*  HAL バックエンド選択とカウンタ (GUI v1.1, レーン H1)                     */
/*  g_backend は probe 順で選ばれる。静的初期化子で受け皿を指すので、        */
/*  gfx_init 前でも NULL にならない (boot_splash 等が present を呼べる)。     */
/* ======================================================================== */
GfxCounters gfx_counters = { 0, 0, 0, 0 };

GfxBackend *g_backend = DISPLAY_FALLBACK_BACKEND;

static int gfx2_register_selected(void);

static GfxBackend *cui_saved_backend;
static int gfx_started;
int gfx_is_started(void) { return gfx_started; }
/* Boot binds PC98 before DISPLAY registration; selection validates thereafter. */
static int gfx_mode_ready = 1;
u32 gfx_init_gen;
#ifdef KDEBUG_MEASURE
static u32 present_logged_gen;

static void __attribute__((cold)) gfx_diag_init(void)
{
    if (serial_gate_active()) return;
    serial_puts_polled("[gfx] init gen="); serial_diag_u32(gfx_init_gen);
    serial_puts_polled(" be="); serial_puts_polled(g_backend ? g_backend->name : "none");
    serial_puts_polled(" started="); serial_diag_u32(gfx_started);
    serial_puts_polled(" bb="); serial_diag_hex(bb[0] ? V2P(bb[0]) : 0, 8);
    serial_puts_polled(" h="); serial_diag_u32(gfx_current_height);
    serial_puts_polled("\r\n");
}

void __attribute__((cold)) gfx_diag_first_present(u32 before)
{
    if (!gfx_init_gen || present_logged_gen == gfx_init_gen) return;
    if (serial_gate_active()) return;
    present_logged_gen = gfx_init_gen;
    serial_puts_polled("[gfx] first present gen="); serial_diag_u32(gfx_init_gen);
    serial_puts_polled(" bytes="); serial_diag_u32(gfx_counters.present_bytes - before);
    serial_puts_polled("\r\n");
}
#endif

STATIC_ASSERT(LEDGER_MAX_SURFACES <= 32, gfx_surface_bitmap_width);
/* The not-ready bitmap lives with the ledger (pgalloc.c); ledger_surface_create clears it on slot reuse (e8a). */
static u32 gfx_reinit_pending;
#ifdef KDEBUG_MEASURE
volatile u32 gfx_reinit_fail_count;
#endif
static int gfx_reinit_surfaces(int finish);
static void gfx_bind_client(void);

/* Compare display usage with existing reservation capacity, never resize it.
 * PC98 CLIENT planes retain their 400-line offsets even in 200-line mode. */
static int gfx_mode_fits(const GfxBackend *be, const GfxMode *mode)
{
    u32 plane, total, displays = 0;
    const struct gfx_provider *provider = display_provider_for(be);
    if (!provider) return 0;
    u32 backend = display_provider_ledger(be);
    const struct ledger_surface *client = ledger_surface_find(backend, LEDGER_ROLE_CLIENT);
    GfxFormatDesc format;
    if (!gfx_mode_layout(mode, &plane, &total) ||
        !gfx_format_desc(mode->format, &format) || !client || client->closing ||
        client->format != mode->format || client->planes != format.planes ||
        client->npages > U32_MAX / PAGE_SIZE || total > client->npages * PAGE_SIZE)
        return 0;
    for (u32 i = 0; i < client->planes; i++) {
        u32 end = i + 1 < client->planes ? client->plane_offset[i + 1] :
                                         client->npages * PAGE_SIZE;
        if (client->plane_offset[i] > end || plane > end - client->plane_offset[i])
            return 0;
    }
    for (u32 i = 0; i < LEDGER_MAX_SURFACES; i++) {
        const struct ledger_surface *sf = &ledger_surfaces[i];
        if (!sf->npages || sf->backend != backend || sf->role != LEDGER_ROLE_DISPLAY)
            continue;
        if (sf->closing || sf->npages > U32_MAX / PAGE_SIZE ||
            (provider->display_per_plane ? plane : total) > sf->npages * PAGE_SIZE)
            return 0;
        displays++;
    }
    /* Per-plane providers can draw from CLIENT alone after a reservation failure. */
    return provider->display_per_plane || displays == 1;
}

/* Select only registered data after probe, before any hardware setup. */
static const GfxMode *reuse_mode(GfxBackend *be, int legacy200)
{
    const GfxMode *current = gfx_backend_mode(be);
    if (current && current->format != GFX_FMT_PLANAR4) return current;
    return gfx_mode_pick(be, legacy200);
}

static int select_checked(GfxBackend *be, const GfxMode *mode)
{
    gfx_mode_ready = 0;
    if (!mode) return 0;
    if (!gfx_mode_fits(be, mode)) return 0;
    gfx_mode_ready = 1;
    be->selected_mode = mode;
    return 1;
}

static int gfx_select_mode(GfxBackend *be, int legacy200)
{
    return select_checked(be, gfx_mode_pick(be, legacy200));
}

static u32 display_key;

int devres_acquire(u32 key)
{
    if (display_key && display_key != key) return OS32_ERR_BUSY;
    display_key = key;
    return 0;
}

void devres_release(u32 key)
{
    if (key == display_key) display_key = 0;
}

u32 devres_current(void) { return display_key; }

/* Only set during synchronous INDEX8 parent selection. */
static const u32 *restore_hw;

static int select_probed(GfxBackend *be, int legacy200)
{
    if (!restore_hw) return gfx_select_mode(be, legacy200);
    for (u32 i = 0; i < be->mode_count; i++)
        if (be->modes[i].hw_mode == *restore_hw)
            return select_checked(be, &be->modes[i]);
    return 0;
}

static int try_backend(GfxBackend *be, int legacy200)
{
    u32 key = display_provider_key(be);
    if (!key) return OS32_ERR_IO;
    int rc = devres_acquire(key);
    if (rc) return rc;
    if (key == LEDGER_MAX_OWNERS) {
        gfx_select_mode(be, legacy200);
    } else if (!display_provider_probe(be) || !select_probed(be, legacy200)) {
        display_provider_cancel(be);
        devres_release(key);
        return OS32_ERR_IO;
    }
    appslot_gfx_access(0);
    g_backend = be;
    return 0;
}

#include "gfx_core_framebuffer.inc"

#include "gfx_core_surface.inc"

#include "gfx_core_api.inc"

/* ======================================================================== */
/*  初期化・終了                                                            */
/* ======================================================================== */
void gfx_reset_dirty(void)
{
    dirty_queue.count = 0;
}

void gfx_reset_page_history(void)
{
    gfx_display_page = 0;
    prev_dirty.count = 0;
}

void gfx_set_flip_enabled(int enabled)
{
    gfx_flip_enabled = enabled;
}

/* ======================================================================== */
/*  バックエンド選択 → 選ばれたバックエンドの hw-init (H1 レビュー ⑤)       */
/*                                                                          */
/*  かつては gfx_init の **末尾** で probe していたため、9801 の GDC/プレーン */
/*  初期化を丸ごと済ませてから機種を判定していた。PEGC (H2) はモード F/F2 と  */
/*  MMIO で表示のしくみ自体を差し替えるので、その順序では 9801 用の設定を     */
/*  上書きするだけの無駄が出るうえ、E0000h の意味が途中で変わる (プレーン 3   */
/*  → 制御レジスタ) 危険な窓ができる。probe を先に回し、選ばれた 1 枚に       */
/*  初期化させる。                                                          */
/*                                                                          */
/*  戻り値: 1 = バックエンドが自前で init() を持っていた (9821 等)。         */
/*          0 = init が NULL = 9801。呼び出し側が従来の GDC 初期化を行う。   */
/*  9801 では従来とまったく同じ経路を通る (回帰ゼロ)。                       */
/* ======================================================================== */
static int gfx_select_and_init_backend(int pref, int legacy200, GfxBackend *only, int *selected, bool internal)
{
    int rc = 0;
    if (internal || (!gfx_started && (!only || only == g_backend) && devres_current() &&
                     devres_current() == display_provider_key(g_backend))) {
        if (internal) {
            g_backend = only;
            if (!display_provider_probe(only)) rc = OS32_ERR_IO;
        }
        if (!rc && !(internal ? gfx_select_mode(g_backend, legacy200) :
                     select_checked(g_backend, reuse_mode(g_backend, legacy200))) &&
            display_provider_key(g_backend) != LEDGER_MAX_OWNERS) rc = OS32_ERR_IO;
    } else {
        rc = display_provider_select(pref, legacy200, only, try_backend);
    }
    *selected = !rc;
    if (rc) return rc;
    gfx_reinit_surfaces(0);
    if (display_provider_client_before_init(g_backend)) gfx_bind_client();
    if (!g_backend->init)
        return display_provider_idle_safe(display_provider_preference()) ? 0 : -1;
    g_backend->init();
    if (display_provider_initialized(g_backend)) return 1;
    display_provider_init_failed(g_backend);
    return -1;
}

/* GUI の準備は候補を取得して CLIENT を結ぶまで。表示開始は移譲後。 */
void gfx_prepare_backend(void)
{
    if (display_provider_select(display_provider_preference(), 0, NULL, try_backend)) return;
    gfx_started = 0;
    gfx_reinit_surfaces(0);
    gfx_bind_client();
    gfx_reinit_surfaces(1);
}

#include "gfx_core_init.inc"

static void finish_switch(struct gfx2_adapter *a, u32 key);
static int stop_display(void);

static __attribute__((noinline)) int begin_display(u32 request, GfxBackend *only, bool internal)
{
    static int active_pref;
    int pref = request & GFX2_ENTER_BUILTIN ? DISPLAY_BUILTIN_PREF : display_provider_preference();
    u32 key = display_provider_key(g_backend);
    if (!internal && key && devres_current() == key) {
        GfxBackend *want = only ? only :
            ((request & GFX2_ENTER_BUILTIN) ? DISPLAY_FALLBACK_BACKEND : g_backend);
        bool change = want != g_backend;
        if (!only && gfx_started && appslot_cur() == appslot_gfx_owner() && appslot_gui_present_ok()) {
            const GfxMode *mode = change ? gfx_mode_pick(want, request & 1) : reuse_mode(want, request & 1);
            if (!mode || !gfx_mode_fits(want, mode)) return OS32_ERR_INVAL;
            if (!change && pref == active_pref && mode == gfx_backend_mode(want)) return 1;
            change = true;
        }
        if (change && gfx_started) {
            int rc = stop_display();
            if (rc) return rc;
        }
        if (want != g_backend) finish_switch(gfx2_active(), key);
    }
    struct gfx2_adapter *a = gfx2_active();
    for (u32 h = 0; a && h < a->heads; h++) {
        if (!a->head[h].binding.alias) continue;
        gfx2_binding_invalidate(&a->head[h].binding);
        gfx2_binding_release(a, &a->head[h].binding);
    }
    (void)v1_bridge_begin(GFX2_ROLE_DISPLAY, GFX2_CPU_W);
    (void)v1_bridge_begin(GFX2_ROLE_CLIENT, GFX2_CPU_W);
    int rc = gfx_init_mode(request, only, internal);
    v1_bridge_end(GFX2_ROLE_CLIENT, GFX2_CPU_W, 0);
    v1_bridge_end(GFX2_ROLE_DISPLAY, GFX2_CPU_W, 0);
    if (rc) return rc;
    if (gfx_started && display_provider_post_init) display_provider_post_init();
    active_pref = pref;
    if (gfx_started) gfx2_planar_head_mode(gfx2_active(), 1);
    return gfx_started ? 0 : OS32_ERR_IO;
}

static int start_display(u32 request, GfxBackend *only)
{
    return begin_display(request, only, false);
}

int gfx_console_init(void)
{
    return begin_display(0, DISPLAY_FALLBACK_BACKEND, true);
}

void gfx_init(void)
{
    if (!start_display(0, NULL)) appslot_gfx_access(1);
}

/* ======================================================================== */
/*  KAPI の門 — 画面の所有者 (票 T8 D1 / D1a)                                */
/*                                                                          */
/*  カーネル内部 (ブート、WM の復帰) は gfx_init() を直接呼ぶので門を通らない。*/
/*                                                                          */
/*  GUI 中 (con_sink 有効) に宣言 (mkos32x --gfx = OS32X_FLAG_GFX) の無い     */
/*  CPL=3 が呼んだら **本体を呼ばず、そのアプリを畳む** (票 T8-2)。gfx_init は */
/*  void なので戻り値では知らせられず、断っただけでは受入 F6 の実測どおり     */
/*  描画 KAPI と VRAM 直書きで描き続けて GUI を壊す。数は                     */
/*  gfx_init_reject_count (カーネルシンボル) で見る。CUI 中は従来どおり素通し。*/
/* ======================================================================== */
static int gfx_kapi_claim(int reuse)
{
    if (!display_provider_font_ready()) {
        shell_print("Error: KCG unavailable -> CUI\n", ATTR_RED);
        kapi_sys_exit(1);
        return -1;
    }
    unsigned int flags;
    if (input_display_restore_lock(&flags) < 0) return -1;
    int rc = reuse ? 0 : appslot_gfx_claim(con_sink_is_enabled());
    irq_restore(flags);
    if (rc >= 0) {
        gfx_policy_reeval();
        return 0;
    }
    if (rc == OS32_ERR_BUSY) {
        shell_print("Error: gfx_init without GFX reservation\n", ATTR_RED);
        return rc;
    }
    /* 票 T8-2 (受入 F6 の実測): 断って **続行させる**と、プログラムは失敗を
     * 知らないまま描画 KAPI と VRAM 直書きで描き続け GUI を壊す。断ったら
     * そのアプリを畳む — appslot_gfx_claim が abort_req を立てているので、
     * この syscall の出口 (ring3_abort_check) で畳まれる。ここでは con_sink
     * 経由で端末に理由を出すだけ。 */
    shell_print("Error: gfx_init without GFX declaration -> kill app\n",
                ATTR_RED);
    return rc;
}

struct parent_head {
    u32 mode_id, conn_mask, draw_offset, draw_pitch;
    struct gfx2_surf *scan;
    bool scan_alias;
};

struct packed_parent {
    struct parent_head head[2];
    u32 colors[256];
    u8 pixels[];
};

struct parent_display {
    GfxBackend *backend;
    u32 bytes, pages, legacy200, mode_hw;
    bool packed, indexed;
    DirtyRectQueue dirty;
    PaletteEntry palette[16];
    u8 pixels[];
};

static void drop_parent(void *saved)
{
    struct parent_display *image = saved;
    gfx2_layer_park_drop();
    if (image->packed) {
        struct packed_parent *packed = (struct packed_parent *)image->pixels;
        for (u32 h = 0; h < 2; h++)
            if (packed->head[h].scan) gfx2_scan_ref_put(packed->head[h].scan);
    }
    (void)pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, V2P(image) / PAGE_SIZE, image->pages);
}

/* bb_size can include reserved storage beyond the current CLIENT rows. */
static u32 packed_client_bytes(const struct gfx2_adapter *a)
{
    const struct ledger_surface *client = ledger_surface_find(a->kind, LEDGER_ROLE_CLIENT);
    return client ? (u32)client->pitch * client->height : 0;
}

static int capture_parent(void **out)
{
    if (!gfx_started || !bb[0]) return OS32_ERR_IO;
    struct gfx2_adapter *a = gfx2_active();
    struct gfx2_binding *draw = a && a->head[0].binding.alias ? &a->head[0].binding : NULL;
    u32 bytes = g_backend->bb_size;
    u32 extra = 0;
    bool packed = false;
    struct parent_head heads[2] = {0};
    for (u32 h = 0; a && h < a->heads; h++)
        if (a->head[h].binding.alias && a->head[h].binding.screen.display_fmt) packed = true;
    if (packed && !(bytes = packed_client_bytes(a))) return OS32_ERR_IO;
    if (!packed && !draw) return OS32_ERR_IO;
    if (packed) {
        for (u32 h = 0; h < a->heads; h++) {
            GFX2_HeadInfo info;
            if (a->be->enum_head(a->ctx, h, &info)) return OS32_ERR_IO;
            if (!info.attached) continue;
            struct gfx2_head *head = &a->head[h];
            heads[h].mode_id = head->mode_id;
            heads[h].conn_mask = head->conn_mask;
            if (head->scan_sid) {
                struct gfx2_surf *scan = &gfx2_surfs[head->scan_sid & (GFX2_MAX_SURFACES - 1)];
                if (scan->flags & GFX2_SF_ALIAS) heads[h].scan_alias = true;
                else heads[h].scan = scan;
            }
            if (head->binding.alias) {
                const struct gfx2_alias_desc *d = &head->binding.screen.draw;
                if (d->pitch > (U32_MAX - extra) / d->h) return OS32_ERR_NOSPC;
                heads[h].draw_pitch = d->pitch;
                heads[h].draw_offset = extra;
                extra += d->pitch * d->h;
            }
        }
    } else {
        extra = (u32)draw->alias->w * draw->alias->h;
    }
    u32 header = sizeof(struct parent_display) + (packed ? sizeof(struct packed_parent) : 0);
    if (extra > U32_MAX - header || bytes > U32_MAX - header - extra)
        return OS32_ERR_NOSPC;
    u32 pages = 1 + (header + bytes + extra - 1) / PAGE_SIZE;
    u32 pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, pages, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_arena_end(), 0, &pfn)) return OS32_ERR_NOSPC;
    struct parent_display *image = P2V(pfn * PAGE_SIZE);
    image->packed = packed;
    image->indexed = gfx_backend_mode(g_backend)->format == GFX_FMT_PACKED8;
    struct packed_parent *snapshot = (struct packed_parent *)image->pixels;
    u8 *pixels = image->pixels;
    if (packed) {
        pixels = snapshot->pixels;
        kmemcpy(snapshot->head, heads, sizeof(heads));
        kmemcpy(snapshot->colors, gfx2_pal, sizeof(snapshot->colors));
        for (u32 h = 0; h < a->heads; h++)
            if (heads[h].scan) gfx2_scan_ref_get(heads[h].scan);
    }
    image->bytes = bytes;
    image->pages = pages;
    image->backend = g_backend;
    image->mode_hw = gfx_backend_mode(g_backend)->hw_mode;
    image->legacy200 = gfx_current_height == 200;
    kmemcpy(image->palette, palette_get_all(), sizeof(image->palette));
    image->dirty = dirty_queue;
    kmemcpy(pixels, bb[0], bytes);
    int rc = 0;
    if (packed) {
        for (u32 h = 0; !rc && h < a->heads; h++) {
            struct gfx2_binding *b = &a->head[h].binding;
            if (!heads[h].draw_pitch) continue;
            struct gfx2_rect all = {0, 0, b->alias->w, b->alias->h};
            rc = gfx2_draw_wait(b);
            if (rc) { drop_parent(image); return rc; }
            rc = b->ops->rows(b->screen.ctx, 0, &all,
                              pixels + bytes + heads[h].draw_offset, b->alias->pitch);
            snapshot->head[h].draw_offset += bytes;
        }
    } else {
        struct gfx2_rect all = {0, 0, draw->alias->w, draw->alias->h};
        rc = gfx2_draw_wait(draw);
        if (rc) { drop_parent(image); return rc; }
        rc = draw->ops->rows(draw->screen.ctx, 0, &all, pixels + bytes, all.w);
    }
    if (rc || (a && gfx2_layer_park(a))) {
        drop_parent(image);
        return OS32_ERR_IO;
    }
    *out = image;
    return 0;
}

/* Logical stop clears the head slots, but scanout continues until modeset. */
static struct gfx2_surf *child_scans[4];
static u32 child_scan_count;

static void release_child_scans(struct gfx2_adapter *a)
{
    if (!child_scan_count || a->state == GFX2_AD_LOST_HELD) return;
    while (child_scan_count) gfx2_scan_ref_put(child_scans[--child_scan_count]);
    gfx2_quarantine_drain(a);
}

static void finish_switch(struct gfx2_adapter *a, u32 key)
{
    GfxBackend *be = g_backend;
    if (a->provider && a->provider->leave_on_switch) {
        if (be->leave) be->leave();
    } else if (be->shutdown) be->shutdown();
    release_child_scans(a);
    devres_release(key);
}

static int stop_display(void)
{
    u32 key = display_provider_key(g_backend);
    if (pc98_display_stop) pc98_display_stop();
    struct gfx2_adapter *a = gfx2_active();
    if (!a) return OS32_ERR_IO;
    appslot_gfx_access(0);
    display_provider_raster_reset();
    int rc = v1_bridge_retire(a);
    bool bound = false;
    for (u32 h = 0; h < a->heads; h++) {
        if (!a->head[h].binding.alias) continue;
        bound = true;
        gfx2_binding_invalidate(&a->head[h].binding);
    }
    gfx_display_stopped();
    if (a->state == GFX2_AD_LOST_HELD || a->be->stop(a->ctx)) {
        gfx2_adapter_lost(a, 1);
        return OS32_ERR_IO;
    }
    if (bound)
        for (u32 h = 0; h < a->heads; h++) gfx2_binding_release(a, &a->head[h].binding);
    for (u32 head = 0; head < a->heads; head++) gfx2_head_detach(a, head);
    gfx2_planar_head_mode(a, 0);
    if (rc) finish_switch(a, key);
    return rc;
}

static int stop_for_switch(void)
{
    u32 key = display_provider_key(g_backend);
    if (!key || devres_current() != key) return 0;
    int rc = stop_display();
    if (!rc) finish_switch(gfx2_active(), key);
    return rc;
}

int gfx_exit_stop(int id, u32 gen)
{
    if (id != appslot_gfx_owner()) return 0;
    if (con_sink_is_enabled() && id != APP_ID_SHELL)
        return gfx2_session_stop(id, gen);
    u32 key = display_provider_key(g_backend);
    if (!key || devres_current() != key) return 0;
    if (!gfx_started) return shutdown_display(false);
    int rc = stop_display();
    if (rc) gfx_display_failed();
    else if (!display_busy(0)) (void)shutdown_display(true);
    return rc;
}

static int publish_display(int owner)
{
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->state != GFX2_AD_OK) return OS32_ERR_IO;
    int rc = DISPLAY_V1_PUBLIC_INIT_OK(owner);
    if (!rc) appslot_gfx_access(1);
    return rc;
}

static int start_child(u32 mode)
{
    int rc = start_display(mode, NULL);
    if (rc) return rc == 1 ? 0 : rc;
    rc = publish_display(appslot_gfx_owner());
    if (rc) stop_for_switch();
    return rc;
}

static int publish_parent(struct gfx2_adapter *a)
{
    if (gfx2_layer_unpark(a)) return OS32_ERR_IO;
    if (!publish_display(APP_ID_SHELL)) return 0;
    gfx2_adapter_lost(a, 0);
    return OS32_ERR_IO;
}

static int restore_packed_parent(struct parent_display *image, struct gfx2_adapter *a)
{
    int wait_rc = 0;
    struct packed_parent *snapshot = (struct packed_parent *)image->pixels;
    for (u32 h = 0; h < a->heads; h++) {
        struct parent_head *saved = &snapshot->head[h];
        if (!saved->scan && (!saved->mode_id ||
            (a->head[h].mode_id == saved->mode_id && !child_scan_count))) continue;
        struct gfx2_surf *scan = saved->scan;
        if (!scan) scan = gfx2_find_alias(a->index, h, GFX2_ROLE_DISPLAY);
        if (!scan) return OS32_ERR_IO;
        if (a->head[h].scan_sid == scan->sid && a->head[h].mode_id == saved->mode_id &&
            a->head[h].conn_mask == saved->conn_mask) continue;
        GFX2_ModeInfo mode;
        if (gfx2_mode_find(a, h, saved->mode_id, &mode) ||
            gfx2_mode_apply(a, h, saved->conn_mask, &mode, scan)) return OS32_ERR_IO;
    }
    if (packed_client_bytes(a) != image->bytes) return OS32_ERR_IO;
    release_child_scans(a);
    const struct ledger_surface *client = ledger_surface_find(a->kind, LEDGER_ROLE_CLIENT);
    const struct ledger_surface *front = ledger_surface_find(a->kind, LEDGER_ROLE_DISPLAY);
    bool shared = client && front && client->first == front->first;
    if (!shared) kmemcpy(bb[0], snapshot->pixels, image->bytes);
    GFX2_SessionInfo info;
    if (gfx2_session_info(a->index, &info)) return OS32_ERR_IO;
    if (info.colors && gfx2_palette_update(a, 0, info.colors, snapshot->colors)) return OS32_ERR_IO;
    if (!info.colors && a->provider && a->provider->apply_palette) {
        if (gfx2_palette_update(a, 0, 256, snapshot->colors)) return OS32_ERR_IO;
    } else {
        gfx2_pal_set(info.colors, 256 - info.colors, snapshot->colors + info.colors);
    }
    for (u32 h = 0; h < a->heads; h++) {
        struct parent_head *saved = &snapshot->head[h];
        if (!saved->draw_pitch) continue;
        GFX2_ModeInfo mode;
        if (gfx2_mode_find(a, h, a->head[h].mode_id, &mode) ||
            gfx2_bind_draw(a, h, &mode)) goto failed;
        struct gfx2_binding *b = &a->head[h].binding;
        struct gfx2_rect all = {0, 0, mode.w, mode.h};
        wait_rc = gfx2_draw_wait(b);
        if (wait_rc) goto failed;
        if (b->ops->rows(b->screen.ctx, 1, &all, snapshot->pixels + saved->draw_offset,
                         saved->draw_pitch)) goto failed;
        gfx2_dirty_mark(b, &all);
        if (gfx2_commit_bound(b, (GXRect){0, 0, all.w, all.h})) goto failed;
    }
    if (shared) kmemcpy(bb[0], snapshot->pixels, image->bytes);
    dirty_queue = image->dirty;
    return publish_parent(a);
failed:
    return wait_rc ? wait_rc : OS32_ERR_IO;
}

static int restore_parent(void *saved)
{
    int wait_rc = 0;
    struct parent_display *image = saved;
    GfxBackend *be = image->backend;
    if (be == g_backend) {
        for (u32 i = 0; i < be->mode_count; i++) {
            if (be->modes[i].hw_mode != image->mode_hw) continue;
            if (gfx_mode_fits(be, &be->modes[i])) be->selected_mode = &be->modes[i];
            break;
        }
        if (image->packed) {
            struct packed_parent *snapshot = (struct packed_parent *)image->pixels;
            be->restore_single = !snapshot->head[1].scan && !snapshot->head[1].scan_alias;
        }
    }
    struct gfx2_adapter *child = gfx2_active();
    if (image->indexed) restore_hw = &image->mode_hw;
    int rc = start_display(image->legacy200, image->backend);
    restore_hw = NULL;
    if (rc && child_scan_count) {
        if (devres_current()) finish_switch(child, devres_current());
        else release_child_scans(child); /* init failure already shut down */
    }
    be->restore_single = false;
    if (rc) return rc;
    struct gfx2_adapter *a = gfx2_active();
    if (g_backend != image->backend || (!image->packed && g_backend->bb_size != image->bytes) ||
        !a || a->state != GFX2_AD_OK) goto failed;
    if (image->packed) {
        if (restore_packed_parent(image, a)) goto failed;
        return 0;
    }
    const u8 *rgb = (const u8 *)image->palette;
    GFX2_ModeInfo mode;
    if (gfx2_restore_palette16(a, rgb) ||
        gfx2_mode_find(a, 0, a->head[0].mode_id, &mode) ||
        gfx2_bind_draw(a, 0, &mode)) goto failed;
    struct gfx2_binding *b = &a->head[0].binding;
    struct gfx2_rect all = {0, 0, mode.w, mode.h};
    wait_rc = gfx2_draw_wait(b);
    if (wait_rc) goto failed_binding;
    if (b->ops->rows(b->screen.ctx, 1, &all, image->pixels + image->bytes, all.w))
        goto failed_binding;
    gfx2_dirty_mark(b, &all);
    if (gfx2_commit_bound(b, (GXRect){0, 0, all.w, all.h})) goto failed_binding;
    kmemcpy(bb[0], image->pixels, image->bytes);
    dirty_queue = image->dirty;
    if (!publish_parent(a)) return 0;
    goto failed;
failed_binding:
    gfx2_binding_invalidate(&a->head[0].binding);
    gfx2_binding_release(a, &a->head[0].binding);
failed:
    stop_for_switch();
    return OS32_ERR_IO;
}

static int stop_session_display(void)
{
    if (g_backend == DISPLAY_FALLBACK_BACKEND)
        return stop_for_switch();
    struct gfx2_adapter *a = gfx2_active();
    int id = appslot_gfx_owner();
    if (a && a->state != GFX2_AD_LOST_HELD && a->provider && a->provider->stop_before_detach &&
        id >= APP_ID_MIN && id <= APP_ID_MAX && gfx2_session_child(id, appslot_get(id)->exec_gen)) {
        for (u32 h = 0; h < a->heads; h++) {
            u32 ids[] = {a->head[h].scan_sid, a->head[h].pend_sid};
            for (u32 i = 0; i < 2; i++) {
                struct gfx2_surf *s = &gfx2_surfs[ids[i] % GFX2_MAX_SURFACES];
                if (!ids[i] || (s->flags & GFX2_SF_ALIAS)) continue;
                gfx2_scan_ref_get(s);
                child_scans[child_scan_count++] = s;
            }
        }
    }
    int rc = stop_display();
    /* Failed logical stop leaves the original head references intact. */
    if (rc) while (child_scan_count) gfx2_scan_ref_put(child_scans[--child_scan_count]);
    return rc;
}

static bool inherit_draw(struct gfx2_adapter *a, u32 request)
{
    GfxBackend *want = (request & GFX2_ENTER_BUILTIN) ? DISPLAY_FALLBACK_BACKEND : g_backend;
    if (want != g_backend ||
        reuse_mode(want, request & 1) != gfx_backend_mode(want)) return false;
    for (u32 h = 0; h < a->heads; h++) {
        struct gfx2_head *head = &a->head[h];
        if (!head->mode_id) continue;
        if (!head->binding.alias || head->pend_sid) return false;
        if (gfx_backend_mode(want)->format == GFX_FMT_PACKED8) {
            GFX2_ModeInfo mode;
            if (gfx2_mode_find(a, h, head->mode_id, &mode) ||
                mode.fmt != GFX2_FMT_INDEX8) return false;
        }
    }
    return true;
}

static int rebind_child(u32 request)
{
    struct gfx2_adapter *a = gfx2_active();
    if (!inherit_draw(a, request)) return 1;
    appslot_gfx_access(0);
    display_provider_raster_reset();
    gfx_reset_dirty();
    if (gfx_reinit_surface_roles(0, 0) || v1_bridge_retire(a)) return OS32_ERR_IO;
    palette_shadow_reset();
    gfx2_pal_reset16();
    if (g_backend->child_defaults()) return OS32_ERR_IO;
    for (u32 h = 0; h < a->heads; h++) {
        struct gfx2_binding *b = &a->head[h].binding;
        if (!b->alias) continue;
        GFX2_ModeInfo mode;
        if (gfx2_mode_find(a, h, a->head[h].mode_id, &mode)) return OS32_ERR_IO;
        /* Return the fixed slot or VRAM backing before acquiring its replacement. */
        gfx2_binding_invalidate(b);
        gfx2_binding_release(a, b);
        int rc = gfx2_bind_draw(a, h, &mode);
        if (rc) return rc;
    }
    if (gfx_reinit_surface_roles(1, 0)) return OS32_ERR_IO;
    return publish_display(appslot_gfx_owner());
}

static const struct gfx2_session_ops session_ops = {
    capture_parent, stop_session_display, start_child, restore_parent, drop_parent, gfx_display_failed,
    rebind_child
};

static int start_cui(u32 request, int owner)
{
    GfxBackend *saved = g_backend;
    int rc = start_display(request, NULL);
    if (rc == 1) return 0;
    if (rc == OS32_ERR_INVAL) return rc;
    if ((request & GFX2_ENTER_BUILTIN) && !cui_saved_backend)
        cui_saved_backend = saved;
    if (!rc) {
        rc = publish_display(owner);
        if (rc) stop_for_switch();
    }
    if (rc && cui_saved_backend) shutdown_display(false);
    return rc;
}

static int enter_display(u32 request)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    int id = res_owner_get();
    int child = con_sink_is_enabled() && id >= APP_ID_MIN && id <= APP_ID_MAX;
    u32 gen = child ? appslot_get(id)->exec_gen : 0;
    int before = appslot_gfx_owner();
    int reuse = child && before == id && gfx2_session_child(id, gen);
    int rc = gfx_kapi_claim(reuse);
    if (rc) return rc;
    int fresh = before != id && appslot_gfx_owner() == id;
    if (reuse) rc = start_child(request);
    else if (child)
        rc = gfx2_session_start(&session_ops, APP_ID_SHELL, id, gen, request);
    else rc = start_cui(request, appslot_cur());
    if (rc && fresh) appslot_gfx_owner_exit(id);
    return rc;
}

void gfx_kapi_init(void)
{
    (void)enter_display(0);
}

int gfx_enter_for(int id, u32 mode, u32 *adapter, u32 *gen)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    if (!adapter || !gen || (mode & ~GFX2_ENTER_BUILTIN) > 2 ||
        (uptr)adapter - (uptr)gen < sizeof(*gen) ||
        (uptr)gen - (uptr)adapter < sizeof(*adapter)) return OS32_ERR_INVAL;
    if (id == APP_ID_SHELL && appslot_gfx_owner() != id) return OS32_ERR_BUSY;
    u32 builtin = mode & GFX2_ENTER_BUILTIN;
    if (builtin && DISPLAY_BUILTIN_PREF < 0) return OS32_ERR_NOSYS;
    u32 request = builtin | ((mode & ~GFX2_ENTER_BUILTIN) == 2);
    int rc = id == APP_ID_SHELL ? start_cui(request, id) : enter_display(request);
    if (rc) return rc;
    struct gfx2_adapter *active = gfx2_active();
    if (!active) return OS32_ERR_IO;
    *adapter = active->index;
    *gen = active->gen;
    return 0;
}

int gfx2_display_enter(u32 mode, u32 *adapter, u32 *gen)
{
    struct caller_access caller;
    if (!caller_access_get_user(&caller)) return OS32_ERR_INVAL;
    return gfx_enter_for(caller.app_id, mode, adapter, gen);
}

int gfx_leave_for(int id, u32 adapter)
{
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->index != adapter || id != appslot_gfx_owner())
        return OS32_ERR_INVAL;
    if (id >= APP_ID_MIN && con_sink_is_enabled())
        return gfx2_session_stop(id, appslot_get(id)->exec_gen);
    return shutdown_display(gfx_started);
}

int gfx2_display_leave(u32 adapter)
{
    struct caller_access caller;
    if (!caller_access_get_user(&caller)) return OS32_ERR_INVAL;
    return gfx_leave_for(caller.app_id, adapter);
}

i32 gfx_screen_owner(void)
{
    return (i32)appslot_gfx_owner();
}

#include "gfx_core_shutdown.inc"

void gfx_display_stopped(void)
{
    gfx_started = 0;
    gfx_reinit_surfaces(0);
}

static void notify_display_failure(void)
{
    /* Queue the WM's existing SessionAction; CPL0 never consumes abort_req. */
    if (con_sink_is_enabled()) gui_display_failed();
}

void gfx_display_heat_stopped(bool was_active)
{
    if (was_active) {
        gfx_display_stopped();
        AppSlot *app = appslot_get(appslot_cur());
        if (app && app->state != APP_STATE_FREE) app->abort_req = 1;
    }
    notify_display_failure();
}

void gfx_display_failed(void)
{
    appslot_gfx_access(0);
    display_provider_raster_reset();
    struct gfx2_adapter *a = gfx2_active();
    if (a) (void)v1_bridge_retire(a);
    gfx2_planar_head_mode(a, 0);
    gfx_display_stopped();
    notify_display_failure();
}

#include "gfx_core_bridge.inc"
