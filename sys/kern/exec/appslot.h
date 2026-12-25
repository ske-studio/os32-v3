/* ======================================================================== */
/*  APPSLOT.H — アプリ ID の表と状態遷移 (K5b-K、票 TASK_K5_multiapp.md D0〜D4)*/
/*                                                                          */
/*  「同時に生きているアプリは 4 本まで、走るのは常に 1 本」を成り立たせる    */
/*  背骨。exec_ctx_stack の「ネスト段のスタック」を **ID で引く表** に置き    */
/*  換えたもの (I14) で、次の 3 つを 1 か所に集めてある:                     */
/*                                                                          */
/*    1. ID の池 (1 = シェル帯 / 2〜5 = アプリ)。空きは必ず小さい方から      */
/*       配るので、CUI の入れ子 exec_run では従来どおり **段 = ID** になる。 */
/*    2. 状態遷移 (FREE / RUNNING / PARKED) と、その遷移が許される文脈。      */
/*       park は `gui_call(OP_WAIT)` の中からだけ、resume は「OP_WAIT で     */
/*       park された印のあるフレーム」に対してだけ (D0 の C5/C6)。           */
/*    3. 受入 G7 のカウンタ (C1〜C3/C6)。KAPI にはしない — kernel.map の      */
/*       番地を emu_read_mem で読む (fault_kill_count と同じ形)。            */
/*                                                                          */
/*  ここにはハードウェア (CR3 / setjmp / pgalloc / ページテーブル) を         */
/*  1 つも置かない。実体は sys/kern/exec/exec.c が持ち、この表は「誰が居て、どの状態で、*/
/*  次に何をしてよいか」だけを決める。だからホストでそのまま試験できる       */
/*  (multiapp_impl_host.c (旧版 a096aa946524) が K5a の模型と同じ 84 検査を回す)。   */
/* ======================================================================== */

#ifndef __APPSLOT_H
#define __APPSLOT_H

#include "types.h"
#include "paging.h"        /* struct addrspace (値で持つ。関数は呼ばない) */
#include "exec_arch.h"
#include "ksetjmp.h"       /* k_jmpbuf */
#include "../../fs/vfs_stdin.h"

/* ---- ID の池 (D3) ---------------------------------------------------- */
#include "app_ids.h"      /* APP_ID_SHELL・APP_MAX_APPS・APP_ID_MIN/MAX・APP_SLOT_COUNT */

/* ---- 状態 ------------------------------------------------------------ */
#define APP_STATE_FREE     0
#define APP_STATE_RUNNING  1
#define APP_STATE_PARKED   2
/* GUI 中の kbd 待ち = **第 2 の park 点** (票 K7 §1 D1)。PARKED と同じく
 * 「フレームを保存して WM へ戻した」状態だが、起こす条件が違う:
 * PARKED は WM が渡す wait_ret で起き、WAIT_KEY は**注入リングの 1 バイト**で
 * 起きる (単独 kbd は EAX へ、未完了 stdin は syscall 再実行)。値の追加なので
 * exec_app_state の既存の 0/1/2 は 1 つも動かない (§5 の指摘 C)。 */
#define APP_STATE_WAIT_KEY 3
/* GUI 中の**ポーリング型**の協調 yield = **第 3 の park 点** (票 T8 §7 D8)。
 * kbd_trygetchar / kbd_trygetkey は「無ければ -1」で戻る約束なので、
 * WAIT_KEY のように「キーが来るまで起こさない」わけにいかない —
 * 譲るのは **1 周だけ**で、WM は次の周に必ず起こし、そのとき注入リングが
 * 空なら EAX に -1 (キーなし) を書く。だから WAIT_POLL は WM から見て
 * **常に ready** (ただし優先度は最下位)。
 * 値の追加なので exec_app_state の既存の 0/1/2/3 は 1 つも動かない。 */
#define APP_STATE_WAIT_POLL 4
/* R1: フレームを捨てた後、通常文脈の回収を待つ内部状態。 */
#define APP_STATE_ABORT_PENDING 5
#define APP_STATE_FAULT_PENDING 6
#define APP_STATE_WAIT_HELD 7 /* exec_app_state result only */

/* 暴走 (KAPI を呼ばない計算ループ) の逃げ道 (票 T9 §12 S6)。GUI 中の IRQ1 は
 * 「走っている ID が最後に **カーネルへ入って** からこの tick 数以上経った」
 * ときだけ CTRL+STOP を立てる。PIT は 100Hz なので 200 = 2 秒。
 * 生きているアプリは描画も入力もキーも KAPI 経由なので、2 秒 1 度も
 * カーネルへ入らない = KAPI を呼ばない計算ループに入った、と読める。
 * **待っているアプリは対象外** — op_wait / kbd 待ちは KAPI の中に居る
 * (その syscall の入口で控えが更新されている)。 */
#define APP_RUNAWAY_TICKS  200

typedef struct {
    int  state;               /* APP_STATE_* */
    int  parent;              /* 起動した側の ID (GUI アプリは常に 1) */
    int  depth;               /* 従来の exec ネスト段 (シェル = 1) */
    int  gui;                 /* 塞がない起動 (exec_start) で立った */
    int  cpl3;                /* CPL=3 で走っている (AS を持つ) */
    int  in_op_wait;          /* いま gui_call(OP_WAIT) の中に居る (C4) */
    int  abort_req;           /* CTRL+STOP 要求 (この ID 宛) */
    int  parked_from_wait;    /* park したフレームの「OP_WAIT 由来」の印 (C5) */
    int  parked_from_kbd;     /* park したフレームの「kbd 待ち由来」の印 (K7 D1) */
    int  parked_from_poll;    /* park したフレームの「ポーリング由来」の印 (T8 D8) */
    /* 明示的な譲り sys_yield 由来の印 (票 T9 D5)。状態は WAIT_POLL のままで、
     * 違うのは resume のときに **注入リングを読まない** こと — 読むと、sh が
     * 譲っている間に届いた「子宛の 1 バイト」を吸って捨ててしまう
     * (票 §6 blocker 1)。欄の追加なので exec_app_state の 0〜4 は動かない。 */
    int  parked_from_yield;
    /* この ID が最後に **カーネルへ入った** PIT tick (票 T9 §12 S6)。
     * 更新する 3 点: 起動 (start) / resume / **int 0x80 の入口**
     * (ring3_syscall_dispatch。代入 1 つだけの hot path)。
     *
     * かつては start / resume だけだったが、GetMessage 型の GUI アプリ
     * (端末) は WM が op_wait の中で回っている間 resume を通らないので、
     * **2 秒イベントを待っただけで「暴走」に見えた** (§12 S6b)。KAPI を
     * 呼んでいる限り最近カーネルへ入っているので、これを起点にすると
     * 「KAPI を呼ばない計算ループ」だけが APP_RUNAWAY_TICKS に掛かる。
     *
     * GUI 中の CTRL+STOP の宛先は WM が決める (D8) ので、カーネルが IRQ1 で
     * 畳むのはその暴走 1 例外だけ。 */
    u32  last_kernel_tick;

    k_jmpbuf jmpbuf;   /* この ID の呼び出し元へ帰る点 */
    struct arch_user_context frame;    /* park した CPL=3 フレーム (D2 の (b)) */

    /* 旧 ExecContext の中身 (レイアウトは 1 バイトも動かさない — I12/I13) */
    u32  guard_a;             /* 初期 sbrk ガード (= page_up(img_end) + PAGE_SIZE) */
    u32  guard_b;             /* スタックガード */
    u32  sbrk_heap_limit;
    u32  exec_heap_base;
    u32  exec_heap_size;
    u32  exec_gen;
    u32  exec_heap_used;
    u32  load_addr;
    u32  stack_top;
    u32  stack_base, stack_size;

    /* CPL=3 アプリ固有 (I10: 切替のたびに差し替える「現在のアプリ」の値)。
     * band_top は**私有領域の上端** (= ユーザスタックの上端。exec.c の
     * ring3_band_set が帯の上端と sys_usable_mem_end() の低い方にする) で、
     * PDE の所有範囲は band_pdes (= as.app_pde_count) が別に持つ。 */
    u32  band_top;
    u32  band_pdes;
    struct addrspace *as;
    u32  pages;               /* この ID が握っている物理ページ数 (D5) */

    /* 起動した OS32X ヘッダの flags (票 T8 D1a)。exec_launch が写す。
     * 見るのは OS32X_FLAG_GFX (全画面 GFX を使う宣言) だけで、
     * 非シェルの CPL=0 起動はローダが拒否する。構造体の末尾に足すので、
     * 旧 ExecContext 由来の欄の並びは 1 バイトも動かない (I12/I13)。 */
    u32  hdr_flags;
    volatile int stop_wm_req;  /* IRQ: return to WM at completed syscall */
    int  parked_from_stop;     /* preserve every completed register on resume */
    int disk_write_authorized; /* loader-owned; never inherited by children */
    int trim_pending;         /* T2g: one pending request per slot */
    u32 trim_epoch;
    VfsStdinRead stdin_read;  /* sys_read progress across KBD park */
    struct arch_fp_context fp_state;
    struct arch_entry_context entry; /* owned initial entry and saved caller SP */
    int wait_restart;          /* Yield park must retry the timed syscall. */
    u32 wait_begin;
} AppSlot;

extern u32 appslot_trim_epoch;
extern volatile u32 appslot_trim_request_count, appslot_trim_mark_count;
extern volatile u32 appslot_trim_done_count, appslot_trim_done_reject_count;
extern volatile u32 appslot_trim_pages_total;
void appslot_trim_request_as(struct addrspace *as);
int appslot_trim_done(int id, u32 epoch);

/* ---- 受入 G7 のカウンタ (D8 の C1/C2/C3/C6) --------------------------- */
/* KAPI にしない。fault_kill_count / ring3_abort_count と同じくカーネル
 * シンボルとして公開し、PM の V4 検証が emu_read_mem で読む。 */
extern volatile u32 ring3_switch_count;            /* C1 resume 成功回数 */
extern volatile u32 ring3_transition_count;        /* C2 start/終了の CR3 遷移 */
extern volatile u32 ring3_park_reject_count;       /* C3 OP_WAIT 外の park */
extern volatile u32 ring3_resume_bad_frame_count;  /* C6 印無しフレームの resume */
/* GUI 中の kbd 待ちで park した回数 (票 K7 の受入 I1: 止まらずに譲れたか)。 */
extern volatile u32 ring3_kbd_park_count;
/* GUI 中のポーリング型 yield で 1 周だけ譲った回数 (票 T8 §7 D8 の受入 F8:
 * 「FPS 段の秒数 × 100 以下」で増えるか = tick の間引きが効いているか)。 */
extern volatile u32 ring3_poll_yield_count;
/* GUI 中に sys_yield で明示的に譲った回数 (票 T9 D5 の観測点)。tick の
 * 間引きが無い park 点なので、ポーリングの譲りとは別に数える。 */
extern volatile u32 ring3_yield_count;
extern volatile u32 ring3_stop_park_count;
/* 回収の回数と直前の対象 (試験と診断用。G2/G5 の「1 本分だけ」を数える) */
extern volatile u32 appslot_reclaim_count;
extern volatile int appslot_last_reclaim_id;
/* GUI 中に「宣言 (OS32X_FLAG_GFX) の無い CPL=3 が gfx_init を呼んだ」ので
 * 断った回数 (票 T8 D1a の受入 F6)。KAPI にはしない — kernel.map の番地を
 * emu_read_mem で読む。 */
extern volatile u32 gfx_init_reject_count;

/* ---- 表の操作 -------------------------------------------------------- */

/* 表を空にし、シェル帯 (ID 1) を走っている状態にする。exec_init から 1 回。 */
void appslot_init(void);

/* 生きているスロット (FREE なら 0)。id が範囲外でも 0。 */
AppSlot *appslot_get(int id);
/* FREE も含めて添字で引く (起動途中の書き込み用)。範囲外なら 0。 */
AppSlot *appslot_at(int id);

/* いま走っている ID (1 = シェル帯 / WM top-level)。 */
int appslot_cur(void);
/* 生きている非シェル ID の本数。 */
int appslot_live(void);
/* 空き ID を小さい方から 1 つ (無ければ 0)。まだ確保はしない。 */
int appslot_alloc_id(void);

/* ---- 起動 (D4) -------------------------------------------------------- */
/* CUI 専用の宣言 (OS32X_FLAG_CUI_ONLY、mkos32x --cui-only / app.conf 4 列目
 * `cui`) を持つプログラムを起動してよいか。**純関数 — 状態は 1 つも変えない**。
 *
 * 票 T8-2 (受入 F5 の不合格を受けて、2026-09-12)。T8 D1 の砦は
 * 旧 CPL=0 判定だけだったが、`userland/cmds/pc98/v86.bin` の flags は 0x0 —
 * v86 は **CPL=3 のプログラム**で、V86 へは KAPI (v86_selftest / v86_disktest /
 * v86_boot / v86_boot2) を通してカーネル側から入る。FORCE_CPL0 では捕まらない
 * ので、宣言ビットを 1 つ増やして GUI からの起動そのものを断つ。
 *
 *   gui       : exec_launch の gui_arg (1 = exec_start / 0 = CUI の exec_run)
 *   hdr_flags : OS32X ヘッダの flags
 * 戻り値: 0 = 起動してよい / OS32_ERR_INVAL = GUI からは不可。
 * シェル (ネスト段 0) は宣言を持たないので is_shell は要らない。CUI 中は
 * 宣言があっても素通し (「CUI に降りてから実行する」が決裁の趣旨)。 */
int appslot_cui_only_admit(int gui, u32 hdr_flags);

/* 起動してよいかを判定する。**状態は 1 つも変えない**。
 *   gui=1 (exec_start): WM の top-level からだけ (契約 S2)
 *   gui=0 (exec_run):   走っているアプリからも通る (決裁 D9-8)
 * 戻り値: >0 = 使ってよい ID / OS32_ERR_INVAL (S2 違反) /
 *         OS32_ERR_FULL (池が尽きた) / EXEC_ERR_NOMEM (物理が足りない)。
 * pages は要求する物理ページ数、free_pages は今の空き (呼び出し側が pgalloc
 * に聞いて渡す)。free_pages == 0 は「勘定しない」の合図 (CPL=0 の子)。 */
void appslot_shell_reserve_generation(void);
void appslot_shell_cancel_generation(void);
int appslot_start_reserve(int gui);
void appslot_start_release(int id);
int appslot_start_admit(int gui, u32 pages, u32 free_pages);

/* admit した ID を実際に走らせる (初回 entry の直前)。ring3_transition_count++。 */
void appslot_start_commit(int id, int gui, u32 pages);

/* シェル帯 (ID 1) を走らせる。親は無く、段は必ず 1 (K4 のシェル起動ループが
 * shell.bin / gshell.bin を載せ替えるたびに呼ばれる)。 */
void appslot_shell_commit(void);

/* ---- gui_call の文脈 (C4) --------------------------------------------- */
/* Only the display actor follows the registered WM during its callback.
 * The slot, resource owner and window owner continue to identify the child. */
void appslot_gui_registration(int active);
u32 appslot_gui_draw_enter(void);
void appslot_gui_draw_leave(u32 previous);
int appslot_present_owner(void);
int appslot_gui_present_ok(void);

/* gui_call がハンドラを呼ぶ間だけ現在の op を控える。is_wait=1 で OP_WAIT。 */
void appslot_gui_op_enter(int is_wait);
void appslot_gui_op_leave(void);

/* ---- park / resume (D0 / D2) ----------------------------------------- */
/* park してよいか。ダメなら ring3_park_reject_count++ して負を返す。
 * 条件: 走っているのがアプリ (2〜5) で、いま gui_call(OP_WAIT) の中。 */
int appslot_park_check(void);
/* park を成立させる (フレームは呼び出し側が slot->frame へ写してから呼ぶ)。
 * 印 parked_from_wait を立て、PARKED にして cur をシェル帯へ戻す。 */
void appslot_park_commit(void);

/* GUI 中の kbd 待ち (第 2 の park 点、票 K7 D1) で park してよいか。
 * park_check との違いは「OP_WAIT の中」を要求しないことだけ — 呼び出しの
 * 文脈が gui_call ではなく kbd_getchar / kbd_getkey の syscall だから。
 * 走っているのが塞がない起動 (gui=1) のアプリであることは同じく要る
 * (CUI の入れ子 exec_run の子を park すると WM へ戻れない、D4 と同じ理由)。
 * ダメなら ring3_park_reject_count++ して負を返す。
 *
 * kbd_gui_mode / CPL=3 フレームの有無は **ドライバとカーネル側の条件** (R1)
 * なので、ここでは見ない (sys/kern/exec/exec.c と sys/platform/pc98/input/kbd.c が見る)。 */
int appslot_park_kbd_check(void);
/* kbd 待ちの park を成立させる。印 parked_from_kbd を立て、WAIT_KEY にして
 * cur をシェル帯へ戻す。ring3_kbd_park_count++。 */
void appslot_park_kbd_commit(void);

/* ---- 第 3 の park 点: ポーリング型の協調 yield (票 T8 §7 D8) ----------- */
/* GUI 中に注入リングが空のまま kbd_trygetchar / kbd_trygetkey が回っている
 * とき、**1 周だけ** WM へ譲ってよいか。park_kbd_check との違いは 1 つ —
 * **PIT tick の間引き** (10ms に 1 回まで) を持つこと。busy-wait のループから
 * 呼ばれるので、間引きが無いと譲りだけで CPU を食い潰す。
 *
 *   now_tick : 呼び手 (sys/platform/pc98/input/kbd.c) が渡す PIT の tick (100Hz)。
 *              **引数で受ける**のは (a) この表がハードウェアを知らない規約と
 *              (b) ホスト試験 (multiapp_impl_host.c (旧版 a096aa946524) ケース 22) で
 *              tick を差し替えられるようにするため。
 *
 * 戻り値: 0 = 譲ってよい / OS32_ERR_AGAIN = 前回の試みから tick が進んで
 *         いない (**弾き数に載せない** — 正常な間引きであって違反ではない) /
 *         OS32_ERR_INVAL = 表の側で不可 (ring3_park_reject_count++)。
 * 順番は「間引き → 表」で、控えは **間引きの側が進める** (弾かれた試みも
 * 数える)。逆にすると CUI の入れ子の子が回すたびに
 * ring3_park_reject_count が跳ね上がる (ポーリングは秒間数万回来る)。
 * **この関数は控えを進めるので純関数ではない** (park_check / park_kbd_check が
 * 弾き数を進めるのと同じ扱い)。
 *
 * kbd_gui_mode / CPL=3 フレームの有無は R1 と同じく呼び手側 (sys/platform/pc98/input/kbd.c と
 * sys/kern/exec/exec.c) が見る。 */
int appslot_park_poll_check(u32 now_tick);
/* ポーリング型の park を成立させる。印 parked_from_poll を立て、WAIT_POLL に
 * して cur をシェル帯へ戻す。ring3_poll_yield_count++ (控えは check が進めた
 * ままにする)。 */
void appslot_park_poll_commit(void);
/* 間引きの控えを 0 に戻す (GUI セッションの切替 = appslot_init /
 * kbd_set_gui_mode から)。 */
void appslot_poll_yield_reset(void);

/* ---- 第 4 の park 点: 明示的な譲り sys_yield (票 T9 D5) --------------- */
/* park_poll_check との違いは 2 つ: **PIT tick の間引きを掛けない** (明示的な
 * 譲りは呼び手の意思で、描画ループの busy-wait とは違う) ことと、印が
 * parked_from_yield になること。状態は WAIT_POLL のまま (WM から見れば
 * 「常に ready、優先度は最下位」で、起こし方の規則を増やさない)。
 * ダメなら ring3_park_reject_count++ して負を返す (呼び手は hlt 1 回へ)。 */
int appslot_park_yield_check(void);
void appslot_park_yield_commit(void);

/* resume のとき EAX に何を入れるか。印から導くので、対応表は 1 か所
 * (exec_resume が switch するだけ)。id が起こせない状態なら負。 */
void appslot_stop_request(void);
int appslot_stop_pending(void);
void appslot_park_stop_commit(void);

#define APP_RESUME_SRC_KEEP   4   /* completed syscall: preserve EAX */
#define APP_RESUME_SRC_WAIT   0   /* WM が渡す wait_ret */
#define APP_RESUME_SRC_KBD    1   /* 注入リングの 1 バイト。空なら起こさない */
#define APP_RESUME_SRC_POLL   2   /* 注入リングの 1 バイト。空なら -1 で起こす */
#define APP_RESUME_SRC_YIELD  3   /* 注入リングを**読まず** 0 (票 T9 D5) */
int appslot_resume_source(int id);

/* resume してよいか。WM top-level からだけ、印のあるフレームだけ。
 * PARKED は parked_from_wait、WAIT_KEY は parked_from_kbd、WAIT_POLL は
 * parked_from_poll **または** parked_from_yield (票 T9 D5) を要求する。印が無ければ ring3_resume_bad_frame_count++
 * して OS32_ERR_STALE (拒否は 3 つの park 点すべてに効く)。 */
int appslot_resume_check(int id);
/* resume を成立させる (CR3 を載せる直前)。印 (3 つとも) を消し
 * ring3_switch_count++。 */
void appslot_resume_commit(int id);

/* ---- 終了・kill (D4) -------------------------------------------------- */
/* この ID のスロットを空にする。戻り値は握っていた物理ページ数。
 * 資源 (FD / pipe / shm / db / GUI 窓) の回収は呼び出し側が ID で行う。 */
u32 appslot_reclaim(int id);
/* 畳んだ後に戻る先の ID (親が生きていれば親、居なければシェル帯)。 */
int appslot_return_target(int id);
/* cur を id へ移す (回収の後に親へ戻すとき)。ring3_transition_count++。 */
void appslot_switch_to(int id);

/* kill してよいか (top-level から、止めてあるアプリだけ)。 */
int appslot_kill_check(int id);

/* CTRL+STOP: 走っているアプリにだけ要求を立てる (D4)。1=立った。 */
int appslot_abort_request(void);

/* IRQ1 由来の CTRL+STOP を「いま走っているアプリ」に立ててよいか (**純関数**
 * — 状態を 1 つも変えない)。票 T9 §12 S6。
 *   gui_mode : con_sink_is_enabled() (1 = GUI 中 / 0 = CUI 中)
 *   now_tick : tick_count
 * CUI 中は常に 1 (K2 の逃げ道はそのまま)。GUI 中は 3 つに分かれる:
 *
 *   - top-level (シェル帯が走っている) → **0**。W の abort_at_top_level が
 *     raw リングから拾い、D8 の宛先を解決して exec_kill する。
 *   - アプリが gui_call(OP_WAIT) の中 (`in_op_wait`) → **1** (K5c)。割り込ま
 *     れた文脈は CPL=0 (WM のコード) なのでスタブの即 kill は起きず、要求は
 *     必ず WM のハンドラが先に見る — 本人宛なら break して syscall 出口で
 *     畳み、別宛なら exec_abort_clear で降ろして exec_kill(宛先)。ここを
 *     塞ぐと、連鎖の末尾が自分自身のとき誰も畳まなくなる (受入 S6 の 3 回目)。
 *   - アプリのコードが CPL=3 で実際に走っている最中 → **0**、ただし暴走
 *     (最後に**カーネルへ入ってから** APP_RUNAWAY_TICKS 以上) なら 1。
 *     立てると IRQ1 スタブの即 kill が D8 の宛先より先に畳んでしまうため。 */
int appslot_abort_admit(int gui_mode, u32 now_tick);

/* この ID がカーネルへ入った時刻を控える (暴走判定の起点)。exec.c が
 * appslot_start_commit / appslot_resume_commit の直後に tick_count を渡す。
 * int 0x80 の入口は hot path なので、そちらは exec.c が
 * g_cur_app->last_kernel_tick へ直に代入する (関数呼び出しを増やさない)。
 * tick は引数で受ける — この表はハードウェアを読まない (park_poll_check と
 * 同じ流儀)。 */
void appslot_mark_scheduled(int id, u32 now_tick);

/* CTRL+STOP の要求を降ろす (KAPI v45 exec_abort_clear の実体、決裁 A1)。
 * 呼べるのは owner 1 (シェル帯 = WM) だけ — それ以外は OS32_ERR_INVAL。
 * IRQ1 は「いま走っているアプリ」に無条件で立てるが、契約 T6 の宛先は
 * **フォーカス窓のアプリ**。別アプリが走っていたら WM がここで降ろし、
 * フォーカス窓の ID を exec_kill で畳む。対象は要求を負っている高々 1 本
 * (立てられるのは走っている 1 本だけなので) で、他の ID の状態は動かさない。
 * 戻り値: 0 = 降ろした / 要求が無かった、OS32_ERR_INVAL = owner 1 でない。 */
int appslot_abort_clear(void);

/* KAPI exec_stop_culprit の実体 (v80)。parked_from_stop で WAIT_POLL に
 * 居る ID、無ければ 0、owner 1 以外は OS32_ERR_INVAL。 */
int appslot_stop_culprit(void);

/* KAPI exec_app_state の実体:
 *   0=空き / 1=走っている / 2=park 中 (OP_WAIT) / 3=kbd 待ち /
 *   4=ポーリング譲り中 / 負=不正。
 * 3 は K7 の、4 は T8 D8 の追加。既存の 0〜3 の意味は 1 つも動かない。 */
int appslot_state(int id);

/* ---- 画面の所有者 (票 T8 D1 / D1a) ------------------------------------ */
/* 全画面 GFX を握っている ID。1 = シェル帯 (WM) / 2〜5 = アプリ。
 * gfx_init / gfx_init_200 の KAPI ラッパ (sys/hal/gfx/gfx_core.c) が取り、
 * その ID の回収 (exec_reclaim_owned) で 1 に戻る。CUI 中 (con_sink 無効)
 * は誰も取らないので常に 1。GFX 側に置かないのは、判定材料 (走っている ID /
 * CPL / ヘッダ flags) が全部この表にあり、ホストで試験できるため。 */
#define GFX_OWNER_WM     APP_ID_SHELL

/* gfx_init / gfx_init_200 が呼ばれたときの判定 (**純関数** — 状態を 1 つも
 * 変えない)。ホスト試験はここを直接叩く。
 *   gui_mode  : con_sink_is_enabled() (1 = GUI 中 / 0 = CUI 中)
 *   caller    : res_owner_get() — 呼び手の ID
 *   cpl3      : 呼び手が CPL=3 で走っているか
 *   hdr_flags : 呼び手の OS32X ヘッダ flags
 * 戻り値: >0 = その ID を所有者にして gfx_init を通す
 *          0 = 所有者は触らずに通す (WM 自身 / CPL=0 の子)
 *         OS32_ERR_INVAL = GUI 中に宣言が無いので拒否 (D1a。gfx_init を呼ばない) */
int appslot_gfx_claim_check(int gui_mode, int caller, int cpl3, u32 hdr_flags);

/* 上を「いま走っている ID」に対して適用し、結果を反映する。
 * 通れば 0 (所有者を取った場合も 0)、拒否なら OS32_ERR_INVAL を返して
 * gfx_init_reject_count++ する。gui_mode は呼び出し側が con_sink に聞く
 * (exec/ は -Iinclude を持つが、判定材料をこの表に閉じるため引数で受ける)。
 *
 * 票 T8-2: 拒否は **そのアプリを畳む** — appslot_abort_request() で abort_req
 * を立て、syscall 出口の ring3_abort_check() に畳ませる。拒否して続行させると
 * 描画 KAPI と VRAM 直書きで GUI を壊すことが実測で分かったため (受入 F6)。 */
int appslot_gfx_arm(u32 enable);
void appslot_gfx_commit(int id);
int appslot_gfx_claim(int gui_mode);

/* 画面の所有者 (KAPI v48 gfx_screen_owner の実体)。誰でも呼べる。 */
int appslot_gfx_owner(void);
void appslot_gfx_access(int enable);

/* 回収 (exec_reclaim_owned から)。所有者がこの ID なら WM へ戻す。 */
void appslot_gfx_owner_exit(int id);
void appslot_gfx_resource_acquire(int owner);
int appslot_gfx_resource_snapshot(int owner, u32 *resource_gen);
int appslot_gfx_owner_exit_if(int owner, u32 resource_gen);

/* 退役した私有 import の互換口。状態を変更せず 0 を返す。 */
u32 appslot_resume_mark_selftest(void);

/* 「画面の所有者は gfx_init で移り、回収で WM へ戻る」(票 T8 D1) と
 * 「GUI 中の宣言なしは拒否」(D1a) をブート時に踏む。借りたスロット・
 * 所有者・カウンタは必ず元へ戻す。ビット 0..n が落ちた項目 (0 = 全通過)。 */
u32 appslot_gfx_owner_selftest(void);

/* 「GUI 中の CTRL+STOP はカーネルが宛先を決めない、ただし暴走は畳む」
 * (票 T9 §12 S6) をブート時に踏む。借りたスロット・cur・owner は必ず元へ
 * 戻す。ビット 0..n が落ちた項目 (0 = 全通過)。 */
u32 appslot_abort_admit_selftest(void);

#endif /* __APPSLOT_H */
