/* ======================================================================== */
/*  APPSLOT.C — アプリ ID の表と状態遷移 (K5b-K)                             */
/*                                                                          */
/*  票 docs/archive/gui_v13/TASK_K5_multiapp.md の §設計 D0〜D4 をそのまま      */
/*  写したもの。K5a のホスト模型 (multiapp_model_host.c (旧版 193acea8d871)) の       */
/*  遷移表が仕様で、この .c がその実装。同じ検査を                            */
/*  multiapp_impl_host.c (旧版 a096aa946524) が **この .c を直接コンパイルして** 回す。*/
/*                                                                          */
/*  ここに置かないもの (置くと模型がホストで動かなくなる):                    */
/*    - CR3 / setjmp / pgalloc / ページテーブル → sys/kern/exec/exec.c                */
/*    - 「次に誰を起こすか」の規則 → gshell (D11-5: カーネルは順番を決めない) */
/*    - SHM スロットの割当 → gshell の alloc_slot (D6)                       */
/* ======================================================================== */

#include "appslot.h"
#include "io.h"
#include "exec_surface.h"
#include "gfx.h"
#include "gfx_osri_view.h"
#include "con_sink.h"
#include "pgalloc.h"       /* §6 ownership/mapping management target sizeof */
#include "os32_kapi_shared.h"   /* OS32_ERR_* / EXEC_ERR_* */
#include "fd_redirect.h"       /* T9 §12 T1: リダイレクト表を ID の文脈にする */

/* res_owner_set/get は sys/fs/fd_redirect.c。exec/ は -Ifs を持たないので
 * sys/kern/gui.c と同じ流儀で extern 宣言する。 */
extern void res_owner_set(int owner);
extern int  res_owner_get(void);

/* ID 1 = シェル帯は sys/kern/gui.h の GUI_SHELL_OWNER と同じ値でなければ
 * ならない (gui_register / sys_switch_shell の owner 判定がこれを見る)。
 * gui.h を include すると exec/ が -Ikernel に依存するので値で固定する。 */
STATIC_ASSERT(APP_ID_SHELL == 1, appslot_shell_id_is_gui_shell_owner);
STATIC_ASSERT(APP_ID_MAX < APP_SLOT_COUNT, appslot_table_holds_id_max);

/* TASK_T2_APPBAND §6: all six slots plus four KHEAP AS control blocks.
 * PFN metadata and actual PD/PT backing have separate physical budgets. */
STATIC_ASSERT(sizeof(struct addrspace) <= 1376, as_control_within_1376);
STATIC_ASSERT(sizeof(AppSlot) * APP_SLOT_COUNT +
              sizeof(struct addrspace) * (APP_ID_MAX - APP_ID_SHELL) +
              sizeof(struct ledger_owner) * LEDGER_MAX_OWNERS +
              sizeof(struct ledger_region) * LEDGER_MAX_REGIONS +
              sizeof(struct ledger_resource) * LEDGER_MAX_RESOURCES +
              sizeof(struct ledger_surface) * LEDGER_MAX_SURFACES <= 16UL * 1024,
              ownership_mapping_management_within_16k);

/* 標準 FD のリダイレクト表 (sys/fs/fd_redirect.c) の **ID ごとの枠** (票 T9 §12 T1)。
 * 表は FD 0/1/2 の 3 本しかなく全アプリ共有だったので、park してある sh の
 * `> /tmp/out` に別アプリの printf が入り、パイプ中なら sh の .bss (別 CR3 で
 * 解決される仮想番地) を別アプリが書いていた。park で走っていた ID の枠へ
 * 移し、resume で戻す。添字 = ID で、ID 1 (WM / 常駐シェル) の枠も同じ表に
 * 置く — 走っているのは常に 1 本なので、生きている表は「いまの表」1 つだけ。
 *
 * 境界: ID 1 が stdio を張ったまま exec_start することは無い (gshell は
 * stdio を張らず、常駐シェルは入れ子 exec_run で park しない)。もし張れば
 * その枠は子の枠へ移り、子の回収で閉じられる — 表が FD ごとに 1 本しかない
 * という元からの限界 (D3) と同じ性質の話。 */
static FdRedirectState g_redir[APP_SLOT_COUNT];

/* 走っている id が譲る: いまの表を id の枠へ移し、WM の枠を表へ戻す。 */
static void redir_switch_out(int id)
{
    fd_redirect_save(&g_redir[id]);
    fd_redirect_restore(&g_redir[APP_ID_SHELL]);
    fd_redirect_clear_state(&g_redir[APP_ID_SHELL]);   /* 所有は表へ移った */
}

/* id を起こす: いまの表 (WM のもの) を WM の枠へ移し、id の枠を表へ戻す。 */
static void redir_switch_in(int id)
{
    fd_redirect_save(&g_redir[APP_ID_SHELL]);
    fd_redirect_restore(&g_redir[id]);
    fd_redirect_clear_state(&g_redir[id]);             /* 所有は表へ移った */
}

volatile u32 ring3_switch_count = 0;
volatile u32 ring3_transition_count = 0;
volatile u32 ring3_park_reject_count = 0;
volatile u32 ring3_resume_bad_frame_count = 0;
volatile u32 ring3_kbd_park_count = 0;
volatile u32 ring3_poll_yield_count = 0;
volatile u32 ring3_yield_count = 0;
volatile u32 ring3_stop_park_count = 0;
volatile u32 appslot_reclaim_count = 0;
volatile int appslot_last_reclaim_id = 0;
volatile u32 gfx_init_reject_count = 0;
u32 appslot_trim_epoch;
volatile u32 appslot_trim_request_count, appslot_trim_mark_count;
volatile u32 appslot_trim_done_count, appslot_trim_done_reject_count;
volatile u32 appslot_trim_pages_total;

/* 画面の所有者 (票 T8 D1)。初期値は WM。CUI 中は誰も取らないのでここに
 * 留まる。static にしないのは kernel.map から emu_read_mem で読むため
 * (fault_kill_count と同じ流儀)。 */
volatile int g_gfx_owner = GFX_OWNER_WM;
static int gfx_access_closed;
/* Zero is idle, -1 awaits commit, a child ID awaits claim. */
static struct { int child; u32 parent_gen, child_gen; } handoff;
static u32 gfx_resource_owner, gfx_resource_gen, next_resource_gen;

/* A launch owns its ID before its context becomes visible to callers. */
static unsigned int launch_reservations;

static AppSlot g_slot[APP_SLOT_COUNT];
/* Survives slot_zero so stale input cannot match a later launch. */
static u32 exec_generations[APP_SLOT_COUNT];

static void issue_exec_generation(int id)
{
    /* Counters start at 0 and issue 1 first; 0 stays invalid until 2^32 launches of this slot. */
    g_slot[id].exec_gen = ++exec_generations[id];
}

void appslot_shell_reserve_generation(void)
{
    unsigned irq = irq_save();
    issue_exec_generation(APP_ID_SHELL);
    irq_restore(irq);
}

static int g_cur = APP_ID_SHELL;

/* gui_call がハンドラを呼ぶ間だけ立つ「いまの op は OP_WAIT か」(C4)。
 * park の可否と印の判定に使う。gui_call は入れ子にならない (契約 T1: WM から
 * アプリへのコールバック経路を作らない) ので 1 本で足りる。 */
static int g_cur_op_is_wait = 0;

/* A shell replacement or a new registration ends every previous grant. */
static u32 gui_generation;
static u32 registered_generation;
static u32 handler_generation[APP_SLOT_COUNT];

void appslot_gui_registration(int active)
{
    ++gui_generation; /* First issue is 1; 2^32 issues are outside the lifecycle. */
    registered_generation = active ? gui_generation : 0;
}

u32 appslot_gui_draw_enter(void)
{
    AppSlot *slot = appslot_get(g_cur);
    if (!slot) return 0;
    u32 previous = handler_generation[g_cur];
    handler_generation[g_cur] = registered_generation;
    return previous;
}

void appslot_gui_draw_leave(u32 previous)
{
    AppSlot *slot = appslot_get(g_cur);
    if (slot) handler_generation[g_cur] = previous;
}

int appslot_present_owner(void)
{
    AppSlot *slot = appslot_get(g_cur);
    if (slot && registered_generation &&
        handler_generation[g_cur] == registered_generation)
        return APP_ID_SHELL;
    return g_cur;
}

int appslot_gui_present_ok(void)
{
    if (gfx_access_closed) return 0;
    AppSlot *slot = appslot_get(g_cur);
    if (!registered_generation && (!slot || !slot->gui)) return 1;
    return appslot_present_owner() == g_gfx_owner;
}

void appslot_gfx_access(int enable)
{
    gfx_access_closed = !enable;
}

/* ポーリング型 yield (票 T8 §7 D8) の間引き: 最後に譲った PIT tick。
 * 「前回の譲りから tick が進んでいる」ときだけ譲る = 100Hz なので 10ms に
 * 1 回まで。表全体で 1 語 — 走っているアプリは常に 1 本なので、スロット
 * ごとに持つ意味がない。比較を `!=` にしてあるのは u32 の一周
 * (100Hz で 497 日) を跨いでも止まらないため (`>` だと一周の瞬間に
 * 譲りが永久に止まる)。 */
static u32 g_poll_last_tick = 0;

static void slot_zero(AppSlot *a)
{
    u8 *b = (u8 *)a;
    u32 i;
    for (i = 0; i < (u32)sizeof(AppSlot); i++) b[i] = 0;
}

/* Restore the resident placeholder used by the kernel's shell loop.
 * A failed initial launch has no running parent to switch back to. */
void appslot_shell_cancel_generation(void)
{
    unsigned irq = irq_save();
    AppSlot *slot = &g_slot[APP_ID_SHELL];
    slot_zero(slot);
    slot->state = APP_STATE_RUNNING;
    slot->depth = 1;
    irq_restore(irq);
}

void appslot_init(void)
{
    int i;

    /* GUI セッションを跨いで古い tick を引きずらない (票 T8 D8)。 */
    launch_reservations = 0;
    appslot_gui_registration(0);
    g_poll_last_tick = 0;
    for (i = 0; i < APP_SLOT_COUNT; i++) {
        slot_zero(&g_slot[i]);
    }
    /* シェル帯 (ID 1) は常に居る。depth は従来の exec_nest_level = 1。 */
    g_slot[APP_ID_SHELL].state = APP_STATE_RUNNING;
    g_slot[APP_ID_SHELL].depth = 1;
    g_cur = APP_ID_SHELL;
    g_cur_op_is_wait = 0;
    handoff.child = 0;
    gfx_access_closed = 0;
    gfx_resource_owner = gfx_resource_gen = next_resource_gen = 0;
    g_gfx_owner = GFX_OWNER_WM;   /* 画面は WM のもの (票 T8 D1) */
    /* リダイレクトの枠も空から (票 T9 §12 T1)。いまの表は fd_redirect_init
     * が別に空にする — ここで閉じると、まだ生きている FD を横から閉じる。 */
    for (i = 0; i < APP_SLOT_COUNT; i++) fd_redirect_clear_state(&g_redir[i]);
    res_owner_set(APP_ID_SHELL);
}

AppSlot *appslot_at(int id)
{
    if (id < 0 || id >= APP_SLOT_COUNT) return (AppSlot *)0;
    return &g_slot[id];
}

AppSlot *appslot_get(int id)
{
    AppSlot *a = appslot_at(id);
    if (!a || a->state == APP_STATE_FREE) return (AppSlot *)0;
    return a;
}

/* Cooperative switching: an already pending request keeps its epoch. */
void appslot_trim_request_as(struct addrspace *as)
{
    int requester = -1;
    if (appslot_trim_epoch != ~(u32)0) appslot_trim_epoch++;
    appslot_trim_request_count++;
    for (int id = APP_ID_SHELL; id <= APP_ID_MAX; id++)
        if (g_slot[id].as == as) requester = id;
    if (requester < 0) return;
    for (int id = APP_ID_MIN; id <= APP_ID_MAX; id++) {
        AppSlot *a = &g_slot[id];
        if (id == requester || !a->gui || !a->cpl3 || !a->as ||
            !a->as->pd_phys || a->as->appmem_poisoned || a->trim_pending)
            continue;
        if (a->state != APP_STATE_PARKED && a->state != APP_STATE_WAIT_KEY &&
            a->state != APP_STATE_WAIT_POLL) continue;
        a->trim_pending = 1;
        a->trim_epoch = appslot_trim_epoch;
        appslot_trim_mark_count++;
    }
}

int appslot_trim_done(int id, u32 epoch)
{
    AppSlot *a = appslot_get(id);
    if (a && a->trim_pending && a->trim_epoch == epoch) {
        a->trim_pending = 0;
        appslot_trim_done_count++;
        return 1;
    }
    appslot_trim_done_reject_count++;
    return 0;
}

int appslot_cur(void) { return g_cur; }

int appslot_live(void)
{
    int i, n = 0;
    for (i = APP_ID_MIN; i <= APP_ID_MAX; i++) {
        if (g_slot[i].state != APP_STATE_FREE) n++;
    }
    return n;
}

/* 空き ID は必ず**小さい方から**。これで CUI の入れ子 exec_run が
 * 2, 3, 4 と並び、「段 = ID」という従来の見え方がそのまま残る (D3)。 */
int appslot_alloc_id(void)
{
    int i;
    for (i = APP_ID_MIN; i <= APP_ID_MAX; i++) {
        if (g_slot[i].state == APP_STATE_FREE && !(launch_reservations & (1u << i))) return i;
    }
    return 0;
}

/* ======================================================================== */
/*  起動 (D4)                                                               */
/* ======================================================================== */

/* CUI 専用の宣言 (票 T8-2)。v86 は CPL=3 なので --cpl0 の網には掛からない —
 * 宣言ビットを見る枝をここに 1 本足して、GUI からの起動だけを断つ。 */
int appslot_cui_only_admit(int gui, u32 hdr_flags)
{
    if (!gui) return 0;                          /* CUI は従来どおり */
    if (hdr_flags & OS32X_FLAG_CUI_ONLY) return OS32_ERR_INVAL;
    return 0;
}

int appslot_start_admit(int gui, u32 pages, u32 free_pages)
{
    int id;

    /* GUI アプリ (塞がない起動) は WM の top-level からだけ — 契約 S2。
     * CUI の入れ子 exec_run は従来どおり走っているアプリからも通る (D9-8)。 */
    if (gui && g_cur != APP_ID_SHELL) return OS32_ERR_INVAL;

    id = appslot_alloc_id();
    if (id == 0) return OS32_ERR_FULL;          /* 5 本目 (受入 G3) */

    /* 入らなければ拒否する。切り詰めない・スワップしない (D5)。
     * free_pages == 0 は「ここでは勘定しない」の合図 (CPL=0 の子は
     * pgalloc_mark_used で従来どおり固定帯を押さえる)。 */
    if (free_pages != 0 && pages > free_pages) return EXEC_ERR_NOMEM;

    return id;
}

int appslot_start_reserve(int gui)
{
    unsigned int irq = irq_save();
    int id = appslot_start_admit(gui, 0, 0);
    if (id > 0) {
        issue_exec_generation(id);
        launch_reservations |= 1u << id;
    }
    irq_restore(irq);
    return id;
}

void appslot_start_release(int id)
{
    unsigned int irq = irq_save();
    if (id >= APP_ID_MIN && id <= APP_ID_MAX && (launch_reservations & (1u << id))) {
        slot_zero(&g_slot[id]);
        launch_reservations &= ~(1u << id);
    }
    irq_restore(irq);
}

void appslot_start_commit(int id, int gui, u32 pages)
{
    AppSlot *a = appslot_at(id);
    AppSlot *parent = appslot_at(g_cur);
    if (!a) return;
    unsigned irq = irq_save();
    a->parent = g_cur;
    a->depth = (parent ? parent->depth : 1) + 1;
    a->gui = gui;
    a->pages = pages;
    a->in_op_wait = 0;
    a->abort_req = 0;
    a->parked_from_wait = 0;
    a->parked_from_kbd = 0;
    a->parked_from_poll = 0;
    a->wait_restart = 0;
    a->parked_from_yield = 0;
    a->parked_from_stop = 0;
    a->stop_wm_req = 0;
    a->last_kernel_tick = 0;
    a->trim_pending = 0;
    a->trim_epoch = 0;
    a->state = APP_STATE_RUNNING;
    launch_reservations &= ~(1u << id);
    g_cur = id;
    res_owner_set(id);
    irq_restore(irq);
    /* 初回 entry は「生存アプリの集合が変わる瞬間」で、生存アプリ間の
     * 実行切替ではない (D0)。受入 G7 が数える switch とは別勘定にする。 */
    ring3_transition_count++;
}

void appslot_shell_commit(void)
{
    AppSlot *a = &g_slot[APP_ID_SHELL];
    a->state = APP_STATE_RUNNING;
    appslot_gui_registration(0);
    a->parent = 0;
    a->depth = 1;
    a->gui = 0;
    a->cpl3 = 0;
    a->in_op_wait = 0;
    a->abort_req = 0;
    a->parked_from_wait = 0;
    a->parked_from_kbd = 0;
    a->parked_from_poll = 0;
    a->wait_restart = 0;
    a->parked_from_yield = 0;
    a->parked_from_stop = 0;
    a->stop_wm_req = 0;
    a->last_kernel_tick = 0;
    g_cur = APP_ID_SHELL;
    g_cur_op_is_wait = 0;
    /* シェル帯を載せ替えた (shell.bin ⇄ gshell.bin)。前の住人の枠は
     * その ID 1 の退場で回収済みなので、枠だけ空に戻す (票 T9 §12 T1)。 */
    fd_redirect_clear_state(&g_redir[APP_ID_SHELL]);
    res_owner_set(APP_ID_SHELL);
}

/* ======================================================================== */
/*  gui_call の文脈 (C4)                                                    */
/* ======================================================================== */
void appslot_gui_op_enter(int is_wait)
{
    AppSlot *a = appslot_get(g_cur);
    g_cur_op_is_wait = is_wait ? 1 : 0;
    if (a) a->in_op_wait = g_cur_op_is_wait;
}

void appslot_gui_op_leave(void)
{
    AppSlot *a = appslot_get(g_cur);
    g_cur_op_is_wait = 0;
    if (a) a->in_op_wait = 0;
}

#include "appslot_transition.inc"

/* ======================================================================== */
/*  終了・kill (D4)                                                         */
/* ======================================================================== */
u32 appslot_reclaim(int id)
{
    AppSlot *a = appslot_get(id);
    u32 pages;
    if (!a || id == APP_ID_SHELL) return 0;
    if (handoff.child == id && handoff.child_gen == a->exec_gen) handoff.child = 0;
    pages = a->pages;
    g_slot[APP_ID_SHELL].stop_wm_req = 0;
    /* 票 T9 §12 T1: 枠は **閉じずに空にするだけ**。枠の中の file_fd は
     * fd_redirect_to_file の vfs_open がこの ID の owner タグを付けて取った
     * ものなので、park したまま畳まれても exec_reclaim_owned の
     * vfs_close_owned(id) が閉じる (往復 9 の non-blocker: ここで閉じると
     * その後 vfs_close_owned が同じ FD をもう一度閉じていた)。
     * バッファ型の枠に FD は無く、バッファ自体は pipe_free_owned が返す。 */
    fd_redirect_clear_state(&g_redir[id]);
    handler_generation[id] = 0;
    slot_zero(a);
    appslot_reclaim_count++;
    appslot_last_reclaim_id = id;
    return pages;
}

int appslot_return_target(int id)
{
    AppSlot *a = appslot_at(id);
    int parent = a ? a->parent : APP_ID_SHELL;
    if (parent >= APP_ID_MIN && parent <= APP_ID_MAX &&
        g_slot[parent].state != APP_STATE_FREE) return parent;
    return APP_ID_SHELL;
}

void appslot_switch_to(int id)
{
    AppSlot *a = appslot_at(id);
    if (!a) return;
    g_cur = id;
    g_cur_op_is_wait = 0;
    if (id != APP_ID_SHELL) a->state = APP_STATE_RUNNING;
    res_owner_set(id);
    ring3_transition_count++;
}

int appslot_kill_check(int id)
{
    AppSlot *a;
    if (g_cur != APP_ID_SHELL) return OS32_ERR_INVAL;
    if (res_owner_get() != APP_ID_SHELL) return OS32_ERR_INVAL;
    a = appslot_get(id);
    if (!a) return OS32_ERR_INVAL;
    /* 走っている本人は CTRL+STOP の経路で畳む (D4)。止めてある側は
     * OP_WAIT 由来 (PARKED) でも kbd 待ち (WAIT_KEY) でもポーリングの譲り
     * (WAIT_POLL) でも畳める — 止めてあるアプリを永久に畳めないと
     * CTRL+STOP の逃げ道が無くなる (票 K7 D5 / T8 D8)。 */
    if (a->state != APP_STATE_PARKED && a->state != APP_STATE_WAIT_KEY &&
        a->state != APP_STATE_WAIT_POLL) {
        return OS32_ERR_STALE;
    }
    return 0;
}

int appslot_abort_request(void)
{
    AppSlot *a = appslot_get(g_cur);
    /* IRQ1 が知っているのは「いま走っているアプリ」だけ。止めてあるアプリ
     * には届かない — そちらは exec_kill で畳む (D4)。 */
    if (!a || g_cur < APP_ID_MIN || a->state != APP_STATE_RUNNING) return 0;
    a->abort_req = 1;
    return 1;
}

/* ---- IRQ1 由来の CTRL+STOP を立ててよいか (票 T9 §12 S6) --------------- */
/* GUI 配下では宛先が「フォーカス窓の連鎖の末尾」(D8) に変わった。それを
 * 解決できるのは窓の所有者を知っている WM だけ。**ただし WM がそのアプリの
 * gui_call(OP_WAIT) の中で回っているとき (in_op_wait) は、要求を立てても
 * 必ず WM のハンドラが先に見る**ので従来どおり通す (K5c)。問題になるのは
 * 「CPL=3 のアプリのコードが実際に走っている最中」で、IRQ1 は「そのとき
 * 走っていた slot」しか知らない。T9 で sh が WAIT_POLL で毎 tick 回り、端末も
 * 100ms タイマで回るようになったので、IRQ1 が落ちた先はほぼ常に**宛先と
 * 無関係なアプリ**になる (受入 S6: 2 回目の CTRL+STOP で端末まで畳まれ、
 * ring3_abort_count が +1 した)。だから **GUI 中にアプリのコードを割り込んだ
 * ときだけ**カーネルは立てない — 要求は raw リング経由で WM に届き、WM が
 * exec_abort_clear → 末尾を exec_kill する (決裁 A1 / D8)。
 *
 * 残す例外は 1 つだけ: **暴走**。KAPI を呼ばない計算ループに入ったアプリは
 * WM へ戻らないので、WM は制御を取り戻せず CTRL+STOP も届かない。
 * 「最後に **カーネルへ入って** から APP_RUNAWAY_TICKS 以上」なら協調型が
 * 壊れているので、従来どおり IRQ1 が畳む。起点を start / resume ではなく
 * syscall 入口にするのが要点 (§12 S6b): GetMessage 型のアプリは WM の
 * op_wait の中で待つ間 resume を通らないので、resume 起点だと「2 秒待った
 * だけ」で暴走に見え、D8 の宛先より先に畳まれてしまう。
 *
 * gfx 拒否 (appslot_gfx_claim) と V86 の脱出は appslot_abort_request() を
 * 直に呼ぶ — あちらは「WM / カーネルが宛先を決めた」kill なので、この関門は
 * 通らない (GUI 中でも従来どおり効く)。 */
int appslot_abort_admit(int gui_mode, u32 now_tick)
{
    AppSlot *a;

    if (!gui_mode) return 1;              /* CUI は 1 バイトも変えない (K2) */

    a = appslot_get(g_cur);
    if (!a || g_cur < APP_ID_MIN) return 0;          /* WM / シェル帯 */
    if (a->state != APP_STATE_RUNNING) return 0;

    /* **K5c の経路はそのまま通す**: `in_op_wait` = WM がこのアプリの
     * gui_call(OP_WAIT) の**中**で回っている (sys/kern/gui.c の gui_call が
     * ハンドラを呼ぶ間だけ立つ)。このとき割り込まれた文脈は CPL=0 (WM の
     * コード) なので IRQ1 スタブの即 kill は起きず、要求は必ず WM の
     * ハンドラが見る — WM が宛先を解決し、本人なら break して syscall 出口の
     * ring3_abort_check が畳み、別なら exec_abort_clear で降ろして
     * exec_kill(宛先) する (決裁 A1 / D8)。つまり「カーネルが宛先を決めて
     * しまう」害は無く、素の GUI アプリ (gui_demo 等) をフォーカスして
     * CTRL+STOP で閉じる K5b/K5c の挙動もここで生きる。
     * ここを塞いだ版では、連鎖の末尾が端末自身のとき (3 回目の CTRL+STOP)
     * に誰も畳まなくなった (受入 S6 の再試験)。 */
    if (a->in_op_wait) return 1;

    /* ここから先は「CPL=3 のアプリのコードが実際に走っている最中」。
     * 立てると IRQ1 スタブが D8 の宛先より先に畳むので、暴走のときだけ。
     * u32 の引き算なので tick が一周しても正しい差が出る。 */
    if ((u32)(now_tick - a->last_kernel_tick) >= (u32)APP_RUNAWAY_TICKS) {
        return 1;
    }
    return 0;
}

void appslot_mark_scheduled(int id, u32 now_tick)
{
    AppSlot *a = appslot_get(id);
    if (!a) return;
    a->last_kernel_tick = now_tick;
}

/* ======================================================================== */
/*  appslot_abort_clear — CTRL+STOP の要求を降ろす (KAPI v45、決裁 A1)       */
/*                                                                          */
/*  IRQ1 は宛先を選べないので「いま走っているアプリ」に無条件で立てる        */
/*  (appslot_abort_request)。契約 T6 の宛先はフォーカス窓のアプリなので、    */
/*  別アプリが走っていたときは WM がこれで要求を降ろし、フォーカス窓の ID を */
/*  exec_kill で畳む。降ろさないと「意図しない 1 本が次の syscall で死ぬ」。 */
/*                                                                          */
/*  要求を負えるのは走っている 1 本だけなので対象は高々 1 本。ただし WM が   */
/*  top-level (owner 1) へ戻るのは park の後なので、そのときスロットの状態は */
/*  PARKED になっている — 状態では絞らず「要求を負っている ID」で探す。      */
/*  降ろすのは abort_req だけで、state / in_op_wait / parked_from_wait と    */
/*  他の ID のスロットには触らない。                                         */
/* ======================================================================== */
int appslot_abort_clear(void)
{
    int i;

    /* gui_register と同じ判定: シェル帯 (owner 1) からのみ。 */
    if (res_owner_get() != APP_ID_SHELL) return OS32_ERR_INVAL;

    g_slot[APP_ID_SHELL].stop_wm_req = 0;
    for (i = APP_ID_MIN; i <= APP_ID_MAX; i++) {
        if (g_slot[i].state != APP_STATE_FREE) {
            /* WM clears keyboard STOP requests, never a quarantine abort. */
            if (!g_slot[i].as || !g_slot[i].as->appmem_poisoned)
                g_slot[i].abort_req = 0;
            g_slot[i].stop_wm_req = 0;
        }
    }
    return 0;
}

int appslot_state(int id)
{
    AppSlot *a;
    if (id < APP_ID_MIN || id > APP_ID_MAX) return OS32_ERR_INVAL;
    a = &g_slot[id];
    if (a->state == APP_STATE_FREE) return 0;
    if (a->state == APP_STATE_RUNNING) return 1;
    /* 3 = kbd 待ち (票 K7 §5 指摘 C の値の追加)。2 の意味は動かさない。 */
    if (a->state == APP_STATE_WAIT_KEY) return APP_STATE_WAIT_KEY;
    /* 4 = ポーリングの譲り (票 T8 D8)。WM は「常に ready、優先度は最下位」
     * として扱う — 3 と違い、注入リングが空でも起こしてよい。 */
    if (a->state == APP_STATE_WAIT_POLL) return APP_STATE_WAIT_POLL;
    return APP_STATE_PARKED;
}

/* ======================================================================== */
/*  画面の所有者 (票 T8 D1 / D1a)                                            */
/*                                                                          */
/*  全画面 GFX は「1 枚の画面を丸ごと持っていく」操作なので、持ち主を        */
/*  カーネルが 1 つだけ覚える。取るのは gfx_init / gfx_init_200 の KAPI      */
/*  ラッパ (sys/hal/gfx/gfx_core.c) だけで、返すのは回収 (exec_reclaim_owned) だけ。 */
/*                                                                          */
/*  判定を純関数に切り出してあるのは、材料 (GUI 中か / 呼び手の ID / CPL /   */
/*  ヘッダの宣言ビット) が全部この表にあり、ホストでそのまま試験できるため   */
/*  (multiapp_impl_host.c (旧版 a096aa946524) ケース 20)。                           */
/* ======================================================================== */
int appslot_gfx_claim_check(int gui_mode, int caller, int cpl3, u32 hdr_flags)
{
    /* WM 自身 (シェル帯) と、表に無い ID は素通し。復帰の gfx_init は
     * ここを通る。 */
    if (caller < APP_ID_MIN || caller > APP_ID_MAX) return 0;
    /* CPL=0 の子 (--cpl0) は所有者を取らない。GUI からの起動は
     * 非シェルはローダが CPL=3 のみ許可する。 */
    if (!cpl3) return 0;
    /* GUI 中は宣言 (mkos32x --gfx) が無ければ画面を渡さない (D1a)。黙って
     * 画面を壊させるより、gfx_init を呼ばずに断る。 */
    /* CUI keeps accepting legacy apps without --gfx, but HAL v2 aliases
     * still require the caller to become the fullscreen owner. */
    if (gui_mode && (hdr_flags & OS32X_FLAG_GFX) == 0) return OS32_ERR_INVAL;
    return caller;
}

int appslot_gfx_arm(u32 enable)
{
    if (enable > 1) return OS32_ERR_INVAL;
    if (g_gfx_owner != GFX_OWNER_WM) return OS32_ERR_BUSY;
    if (!enable) {
        handoff.child = 0;
        return 0;
    }
    if (handoff.child) return OS32_ERR_BUSY;
    handoff.child = -1;
    handoff.parent_gen = g_slot[GFX_OWNER_WM].exec_gen;
    return 0;
}

void appslot_gfx_commit(int id)
{
    AppSlot *a = &g_slot[id];
    if (handoff.child != -1) return;
    if (a->parent != GFX_OWNER_WM || !a->gui || !a->cpl3 ||
        !(a->hdr_flags & OS32X_FLAG_GFX) ||
        handoff.parent_gen != g_slot[GFX_OWNER_WM].exec_gen) {
        handoff.child = 0;
        return;
    }
    handoff.child = id;
    handoff.child_gen = a->exec_gen;
}

static int handoff_consume(const AppSlot *child, int id)
{
    if (handoff.child != id ||
        handoff.child_gen != child->exec_gen ||
        handoff.parent_gen != g_slot[GFX_OWNER_WM].exec_gen ||
        g_gfx_owner != GFX_OWNER_WM) return 0;
    handoff.child = 0;
    return 1;
}

int appslot_gfx_claim(int gui_mode)
{
    int caller = res_owner_get();
    AppSlot *a = appslot_get(caller);
    int r = appslot_gfx_claim_check(gui_mode, caller,
                                    a ? a->cpl3 : 0,
                                    a ? a->hdr_flags : 0);
    if (r < 0) {
        gfx_init_reject_count++;
        /* 票 T8-2 (PM 実測 2026-09-12、受入 F6): 拒否して **続行させる**と、
         * プログラムは gfx_init が失敗したことを知らないまま描画 KAPI と
         * VRAM 直書きで描き続け、GUI を壊す (reject 2 回の後に FPS 計測の絵が
         * 上 200 ラインへ出た)。拒否 = そのアプリを畳む。
         * 走っている本人なので exec_kill は使えない — K5c の CTRL+STOP と
         * 同じく abort_req を立て、syscall 出口の ring3_abort_check() に
         * 畳ませる。数えるのは gfx_init_reject_count のまま (専用カウンタは
         * 増やさない)。 */
        appslot_abort_request();
        return r;
    }
    if (r > 0) {
        if (gui_mode && !handoff_consume(a, caller)) return OS32_ERR_BUSY;
        unsigned int irq = irq_save();
        g_gfx_owner = r;
        appslot_gfx_resource_acquire(r);
        irq_restore(irq);
    }
    return 0;
}

int appslot_gfx_owner(void) { return g_gfx_owner; }

/* Optional resident diagnostic display, absent from standalone appslot hosts. */
#include "gfx_lifecycle.h"
#pragma weak gfx_owner_exit
/* Resource generations identify ownership intervals, including failed init. */
void appslot_gfx_resource_acquire(int owner)
{
    unsigned int irq = irq_save();
    ++next_resource_gen; /* First issue is 1; 2^32 issues are outside the lifecycle. */
    gfx_resource_owner = (u32)owner;
    gfx_resource_gen = next_resource_gen;
    irq_restore(irq);
}

int appslot_gfx_resource_snapshot(int owner, u32 *resource_gen)
{
    unsigned int irq = irq_save();
    int matches = gfx_resource_owner == (u32)owner && gfx_resource_gen != 0;
    if (matches) *resource_gen = gfx_resource_gen;
    irq_restore(irq);
    return matches ? 0 : -1;
}

/* Called with IRQs disabled; reserve before any heavy cleanup. */
static void gfx_resource_reserve(int id)
{
    if (gfx_resource_owner == (u32)id) {
        gfx_resource_owner = 0;
        gfx_resource_gen = 0;
    }
}

/* FG1 only: no scheduler, WM pump or display acquisition in this path. */
static void gfx_owner_cleanup(int id)
{
    if (gfx_owner_exit) gfx_owner_exit(id);
    unsigned int irq = irq_save();
    int returned = g_gfx_owner == id;
    if (returned) g_gfx_owner = GFX_OWNER_WM;
    irq_restore(irq);
    if (returned) exec_surface_policy_reeval();
}

void appslot_gfx_owner_exit(int id)
{
    unsigned int irq = irq_save();
    gfx_resource_reserve(id);
    irq_restore(irq);
    gfx_owner_cleanup(id);
}

int appslot_gfx_owner_exit_if(int owner, u32 resource_gen)
{
    if (!_irq_enabled() || kctx_irq_depth || kctx_exc_depth) return -1;
    unsigned int irq = irq_save();
    if (!resource_gen || gfx_resource_owner != (u32)owner ||
        gfx_resource_gen != resource_gen) {
        irq_restore(irq);
        return 0;
    }
    gfx_resource_reserve(owner);
    irq_restore(irq);
    gfx_owner_cleanup(owner);
    if (owner == APP_ID_SHELL && !con_sink_is_enabled() && gfx_is_started())
        gfx_shutdown();
    return 1;
}

#include "appslot_selftest.inc"
