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
static int gfx_select_mode(GfxBackend *be, int legacy200)
{
    const GfxMode *mode = gfx_mode_pick(be, legacy200);
    gfx_mode_ready = 0;
    if (!mode) return 0;
    if (!gfx_mode_fits(be, mode)) return 0;
    gfx_mode_ready = 1;
    be->selected_mode = mode;
    return 1;
}

/* 候補・希望・probe・受け皿は platform の provider が持つ (第 5 段 B4)。
 * mode の確定 (gfx_select_mode) だけ共通側で、provider から呼び返される。 */
static void gfx_select_backend(int legacy200)
{
    g_backend = display_provider_select(display_provider_preference(), legacy200, gfx_select_mode);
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
static int gfx_select_and_init_backend(int legacy200)
{
    gfx_reinit_surfaces(0);
    gfx_select_backend(legacy200);
    gfx_reinit_surfaces(0);
    if (display_provider_client_before_init(g_backend)) gfx_bind_client();
    if (g_backend && g_backend->init) {
        g_backend->init();
        /* init が失敗して probe が取り下げられた場合は 9801 へ落とす
         * (バックバッファが取れない等)。 */
        if (g_backend->probe && !g_backend->probe()) {
            if (display_provider_init_failed(g_backend)) return -1;
            gfx_select_mode(DISPLAY_FALLBACK_BACKEND, legacy200);
            g_backend = DISPLAY_FALLBACK_BACKEND;
            gfx_reinit_surfaces(0);
            gfx_bind_client(); /* bind init failure fallback */
            return 0;
        }
        return 1;
    }
    return display_provider_idle_safe(display_provider_preference()) ? 0 : -1;
}

/* ======================================================================== */
/*  gfx_prepare_backend — 起動時の PEGC 準備と、初回 GUI 境界の準備          */
/*                                                                          */
/*  splash は PC98 を強制する。起動時は Cirrus 登録前にここを呼び、PEGC の   */
/*  BIOS ワークを master PD で probe する。窓・BB は起動時の ⑥ が確保済み。 */
/*  PEGC の prepare は表示のモードも同期も変えず、同期状態だけ記録する。     */
/*  Cirrus は起動時には温めず、最初の GUI 境界で probe / init → shutdown。  */
/*  CUI の描画アプリの gfx_init も graphics 境界で、直接 probe / init する。 */
/*  probe 済みなら GUI 境界からは再度呼ばず、描画側の gfx_init に任せる。    */
/*  予約と窓は shutdown をまたいで保持される (TASK_T1_LEDGER §3-8)。         */
/*  9801 (init == NULL) は何もしない。                                      */
/* ======================================================================== */
void gfx_prepare_backend(void)
{
    gfx_started = 0;
    gfx_reinit_surfaces(0);
    gfx_select_backend(0);
    gfx_reinit_surfaces(0);
    gfx_bind_client();
    if (!g_backend) goto done;
    /* 下ごしらえを別に持つバックエンド (PEGC) は表示に触らずに済ませる。
     * init → shutdown で済ませると CUI しか使わない起動でも同期を送り直す
     * (実機 Ra266 + 液晶の桁ズレの原因という仮説、TASK_FDC_REALHW §9-1)。 */
    if (g_backend->prepare) {
        g_backend->prepare();
        if (g_backend->probe && !g_backend->probe()) {
            display_provider_prepare_failed(g_backend);
            gfx_select_mode(DISPLAY_FALLBACK_BACKEND, 0);
            g_backend = DISPLAY_FALLBACK_BACKEND;
            gfx_reinit_surfaces(0);
            gfx_bind_client();
        }
        goto done;
    }
    if (!g_backend->init) goto done;
    g_backend->init();
    /* init が失敗して probe が取り下げられたら 9801 へ落とす (gfx_init と同じ)。 */
    if (g_backend->probe && !g_backend->probe()) {
        gfx_select_mode(DISPLAY_FALLBACK_BACKEND, 0);
        g_backend = DISPLAY_FALLBACK_BACKEND;
        gfx_reinit_surfaces(0);
        gfx_bind_client();
        goto done;
    }
    if (g_backend->shutdown) g_backend->shutdown();
done:
    gfx_reinit_surfaces(1);
}

#include "gfx_core_init.inc"

static __attribute__((noinline)) int start_display(u32 legacy200)
{
    struct gfx2_adapter *a = gfx2_active();
    for (u32 h = 0; a && h < a->heads; h++) {
        if (!a->head[h].binding.alias) continue;
        gfx2_binding_invalidate(&a->head[h].binding);
        gfx2_binding_release(a, &a->head[h].binding);
    }
    (void)v1_bridge_begin(GFX2_ROLE_DISPLAY, GFX2_CPU_W);
    (void)v1_bridge_begin(GFX2_ROLE_CLIENT, GFX2_CPU_W);
    gfx_init_mode(legacy200);
    v1_bridge_end(GFX2_ROLE_CLIENT, GFX2_CPU_W, 0);
    v1_bridge_end(GFX2_ROLE_DISPLAY, GFX2_CPU_W, 0);
    if (gfx_started) gfx2_planar_head_mode(gfx2_active(), 1);
    return gfx_started ? 0 : OS32_ERR_IO;
}

void gfx_init(void)
{
    if (!start_display(0)) appslot_gfx_access(1);
}

void gfx_init_200(void)
{
    if (!start_display(1)) appslot_gfx_access(1);
}

/* ======================================================================== */
/*  KAPI の門 — 画面の所有者 (票 T8 D1 / D1a)                                */
/*                                                                          */
/*  sdk/kapi.json のスロット gfx_init / gfx_init_200 はここを指す。外部       */
/*  プログラムが画面を丸ごと取る唯一の入口なので、所有権の移動もここ 1 か所。 */
/*  カーネル内部 (ブート、WM の復帰) は gfx_init() を直接呼ぶので門を通らない。*/
/*                                                                          */
/*  GUI 中 (con_sink 有効) に宣言 (mkos32x --gfx = OS32X_FLAG_GFX) の無い     */
/*  CPL=3 が呼んだら **本体を呼ばず、そのアプリを畳む** (票 T8-2)。gfx_init は */
/*  void なので戻り値では知らせられず、断っただけでは受入 F6 の実測どおり     */
/*  描画 KAPI と VRAM 直書きで描き続けて GUI を壊す。数は                     */
/*  gfx_init_reject_count (カーネルシンボル) で見る。CUI 中は従来どおり素通し。*/
/* ======================================================================== */
static int gfx_kapi_claim(void)
{
    if (!display_provider_font_ready()) {
        shell_print("Error: KCG unavailable -> CUI\n", ATTR_RED);
        kapi_sys_exit(1);
        return -1;
    }
    unsigned int flags;
    if (input_display_restore_lock(&flags) < 0) return -1;
    int rc = appslot_gfx_claim(con_sink_is_enabled());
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
    u32 bytes, pages, legacy200;
    int origin, display_page, scroll_page;
    bool has_scan, has_draw, packed, raw_palette;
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

static int capture_parent(void **out)
{
    if (!gfx_started || !bb[0]) return OS32_ERR_IO;
    const struct gfx_provider *provider = display_provider_for(g_backend);
    struct gfx2_adapter *a = gfx2_active();
    struct gfx2_binding *draw = a && a->head[0].binding.alias ? &a->head[0].binding : NULL;
    bool has_scan = !draw && provider->session_read_scan != NULL;
    u32 bytes = g_backend->bb_size;
    u32 extra = draw ? (u32)draw->alias->w * draw->alias->h : has_scan ? bytes : 0;
    bool packed = false;
    struct parent_head heads[2] = {0};
    for (u32 h = 0; a && h < a->heads; h++)
        if (a->head[h].binding.alias && a->head[h].binding.screen.display_fmt) packed = true;
    if (packed) {
        extra = has_scan ? bytes : 0;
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
    }
    u32 header = sizeof(struct parent_display) + (packed ? sizeof(struct packed_parent) : 0);
    GFX2_SessionInfo info;
    bool raw_palette = !packed && !draw && a && provider->apply_palette &&
                       !gfx2_session_info(a->index, &info) && info.colors != 16;
    if (raw_palette) header += sizeof(gfx2_pal);
    if (extra > U32_MAX - header || bytes > U32_MAX - header - extra)
        return OS32_ERR_NOSPC;
    u32 pages = 1 + (header + bytes + extra - 1) / PAGE_SIZE;
    u32 pfn;
    if (!pgalloc_alloc_n_owner(LEDGER_OWNER_KERNEL, pages, MEM_PHYS_EXEC_FLOOR / PAGE_SIZE,
                               pgalloc_arena_end(), 0, &pfn)) return OS32_ERR_NOSPC;
    struct parent_display *image = P2V(pfn * PAGE_SIZE);
    image->packed = packed;
    image->raw_palette = raw_palette;
    if (raw_palette) kmemcpy(image->pixels + bytes + extra, gfx2_pal, sizeof(gfx2_pal));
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
    image->has_scan = has_scan;
    image->has_draw = draw != NULL;
    image->backend = g_backend;
    image->legacy200 = gfx_current_height == 200;
    image->origin = vram_scroll_y;
    image->display_page = gfx_display_page;
    image->scroll_page = gfx_scroll_page;
    kmemcpy(image->palette, palette_get_all(), sizeof(image->palette));
    image->dirty = dirty_queue;
    kmemcpy(pixels, bb[0], bytes);
    int rc = 0;
    if (packed) {
        if (has_scan) rc = provider->session_read_scan(pixels + bytes, bytes);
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
    } else if (draw) {
        struct gfx2_rect all = {0, 0, draw->alias->w, draw->alias->h};
        rc = gfx2_draw_wait(draw);
        if (rc) { drop_parent(image); return rc; }
        rc = draw->ops->rows(draw->screen.ctx, 0, &all, pixels + bytes, all.w);
    } else if (has_scan) {
        rc = provider->session_read_scan(pixels + bytes, bytes);
    }
    if (rc || (a && gfx2_layer_park(a))) {
        drop_parent(image);
        return OS32_ERR_IO;
    }
    *out = image;
    return 0;
}

static int stop_display(void)
{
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
    return rc;
}

int gfx_exit_stop(int id, u32 gen)
{
    if (id != appslot_gfx_owner()) return 0;
    if (con_sink_is_enabled() && id != APP_ID_SHELL)
        return gfx2_session_stop(id, gen);
    if (!gfx_started || display_provider_console_owns_scanout()) return 0;
    int rc = stop_display();
    if (rc) gfx_display_failed();
    else gfx_shutdown();
    return rc;
}

static int publish_display(int owner)
{
    struct gfx2_adapter *a = gfx2_active();
    if (a && a->state != GFX2_AD_OK) return OS32_ERR_IO;
    int rc = DISPLAY_V1_PUBLIC_INIT_OK(owner);
    if (!rc) appslot_gfx_access(1);
    return rc;
}

static int start_child(u32 mode)
{
    int rc = start_display(mode);
    return rc ? rc : publish_display(appslot_gfx_owner());
}

static int restore_raw_parent(struct parent_display *image, int count, const u8 *rgb)
{
    if (image->raw_palette) {
        u32 colors[256];
        u32 offset = image->bytes * (image->has_scan ? 2 : 1);
        kmemcpy(colors, image->pixels + offset, sizeof(colors));
        if (gfx2_palette_update(gfx2_active(), 0, 256, colors)) return OS32_ERR_IO;
    } else {
        if (display_provider_restore_palette(g_backend, 0, count, rgb)) return OS32_ERR_IO;
        gfx2_pal_set_v1(0, count, rgb);
    }
    kmemcpy(bb[0], image->pixels + (image->has_scan ? image->bytes : 0), image->bytes);
    if (g_backend->bb_format == GFX_BB_PLANAR4) {
        vram_scroll_y = image->origin;
        gfx_scroll_page = image->scroll_page;
        display_scroll(vram_scroll_y, gfx_current_height, gfx_flip_enabled, gfx_scroll_page);
    }
    if (gfx_present_restore()) return OS32_ERR_IO;
    if (g_backend->bb_format == GFX_BB_PLANAR4) {
        gfx_display_page = image->display_page;
        display_flip_pages(gfx_display_page, gfx_display_page ^ 1);
    }
    return 0;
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
        if (!saved->scan && !saved->scan_alias) continue;
        struct gfx2_surf *scan = saved->scan;
        if (!scan) scan = gfx2_find_alias(a->index, h, GFX2_ROLE_DISPLAY);
        if (!scan) return OS32_ERR_IO;
        if (a->head[h].scan_sid == scan->sid && a->head[h].mode_id == saved->mode_id &&
            a->head[h].conn_mask == saved->conn_mask) continue;
        GFX2_ModeInfo mode;
        if (gfx2_mode_find(a, h, saved->mode_id, &mode) ||
            gfx2_mode_apply(a, h, saved->conn_mask, &mode, scan)) return OS32_ERR_IO;
    }
    if (g_backend->bb_size != image->bytes) return OS32_ERR_IO;
    if (image->has_scan) {
        kmemcpy(bb[0], snapshot->pixels + image->bytes, image->bytes);
        if (gfx_present_restore()) return OS32_ERR_IO;
    }
    kmemcpy(bb[0], snapshot->pixels, image->bytes);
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
    dirty_queue = image->dirty;
    return publish_parent(a);
failed:
    for (u32 h = 0; h < a->heads; h++) {
        gfx2_binding_invalidate(&a->head[h].binding);
        gfx2_binding_release(a, &a->head[h].binding);
    }
    return wait_rc ? wait_rc : OS32_ERR_IO;
}

static int restore_parent(void *saved)
{
    int wait_rc = 0;
    struct parent_display *image = saved;
    if (start_display(image->legacy200) || g_backend != image->backend ||
        (!image->packed && g_backend->bb_size != image->bytes)) return OS32_ERR_IO;
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->state != GFX2_AD_OK) return OS32_ERR_IO;
    if (image->packed) return restore_packed_parent(image, a);
    const u8 *rgb = (const u8 *)image->palette;
    int count = sizeof(image->palette) / sizeof(image->palette[0]);
    if (image->has_draw) {
        GFX2_ModeInfo mode;
        if (gfx2_restore_palette16(a, rgb) ||
            gfx2_mode_find(a, 0, a->head[0].mode_id, &mode) ||
            gfx2_bind_draw(a, 0, &mode)) return OS32_ERR_IO;
        struct gfx2_binding *b = &a->head[0].binding;
        struct gfx2_rect all = {0, 0, mode.w, mode.h};
        wait_rc = gfx2_draw_wait(b);
        if (wait_rc) goto failed_binding;
        if (b->ops->rows(b->screen.ctx, 1, &all, image->pixels + image->bytes, all.w))
            goto failed_binding;
        gfx2_dirty_mark(b, &all);
        if (gfx2_commit_bound(b, (GXRect){0, 0, all.w, all.h})) goto failed_binding;
    } else if (restore_raw_parent(image, count, rgb)) {
        return OS32_ERR_IO;
    }
    kmemcpy(bb[0], image->pixels, image->bytes);
    dirty_queue = image->dirty;
    return publish_parent(a);
failed_binding:
    gfx2_binding_invalidate(&a->head[0].binding);
    gfx2_binding_release(a, &a->head[0].binding);
    return wait_rc ? wait_rc : OS32_ERR_IO;
}

static const struct gfx2_session_ops session_ops = {
    capture_parent, stop_display, start_child, restore_parent, drop_parent, gfx_display_failed
};

static int enter_display(u32 legacy200)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    int id = res_owner_get();
    int rc = gfx_kapi_claim();
    if (rc) return rc;
    if (id >= APP_ID_MIN && con_sink_is_enabled()) {
        rc = gfx2_session_start(&session_ops, APP_ID_SHELL, id,
                                appslot_get(id)->exec_gen, legacy200);
        if (rc) appslot_gfx_owner_exit(id);
    } else {
        rc = start_display(legacy200);
        if (!rc) rc = publish_display(appslot_cur());
    }
    return rc;
}

void gfx_kapi_init(void)
{
    (void)enter_display(0);
}

void gfx_kapi_init_200(void)
{
    (void)enter_display(1);
}

int gfx_enter_for(int id, u32 mode, u32 *adapter, u32 *gen)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    if (!adapter || !gen || mode > 2 ||
        (uptr)adapter - (uptr)gen < sizeof(*gen) ||
        (uptr)gen - (uptr)adapter < sizeof(*adapter)) return OS32_ERR_INVAL;
    if (id == APP_ID_SHELL && appslot_gfx_owner() != id) return OS32_ERR_BUSY;
    int rc = id == APP_ID_SHELL ? start_display(mode == 2) : enter_display(mode == 2);
    if (!rc && id == APP_ID_SHELL) rc = publish_display(id);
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

static int shutdown_display(void);

int gfx_leave_for(int id, u32 adapter)
{
    struct gfx2_adapter *a = gfx2_active();
    if (!a || a->index != adapter || id != appslot_gfx_owner())
        return OS32_ERR_INVAL;
    if (id >= APP_ID_MIN && con_sink_is_enabled())
        return gfx2_session_stop(id, appslot_get(id)->exec_gen);
    return shutdown_display();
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

void gfx_display_failed(void)
{
    appslot_gfx_access(0);
    display_provider_raster_reset();
    struct gfx2_adapter *a = gfx2_active();
    if (a) (void)v1_bridge_retire(a);
    gfx2_planar_head_mode(a, 0);
    gfx_display_stopped();
    /* Queue the WM's existing SessionAction; CPL0 never consumes abort_req. */
    if (con_sink_is_enabled()) gui_display_failed();
}

#include "gfx_core_bridge.inc"
