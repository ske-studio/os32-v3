#include "sys/hal/input/input_work.h"
#include "v86_call.h"
#include "kernel_tick.h"
#ifdef TICK_PROBE
#include "tick_probe.h"
#endif
/* ======================================================================== */
/*  V86.C — 仮想8086モード ランタイム (Phase 1 最小実装)                    */
/*                                                                          */
/*  この段階の目的は「V86 に入って、戻って、カーネルが生きている」ことを    */
/*  確認できる最小の骨格を作ること。命令エミュレーションと I/O 仮想化は     */
/*  Phase 2 で載せる。                                                      */
/* ======================================================================== */

#include "v86.h"
#include "../../../arch/x86/kernel/tss.h"
#include "../../../kern/mm/paging.h"
#include "v86_mem.h"
#include "exec.h"       /* exec_ledger_owner: 直接低位 (V86_LOW) の台帳の owner */
#include "v86_io.h"
#include "legacy_guest.h"
#include "v86_mouse.h"
#include "../input/mouse.h"
#include "v86_pic.h"
#include "v86_bios.h"
#include "../../../kern/module/module.h"
#include "platform_device.h"
#include "platform_irq.h"
#include "../../../arch/x86/kernel/idt.h"
#include "kprintf.h"
#include "io.h"
#include "../../../kern/console/display_restore.h"

/* setjmp/longjmp (sys/arch/x86/kernel/setjmp.asm) — セッションからの脱出に使う */
#include "ksetjmp.h"

/* 票 T8-2: GUI 中は V86 に入らない (下の v86_gui_refuse を参照)。 */
#include "con_sink.h"
#include "console.h"
#include "os32_kapi_shared.h"

/* exec/ は -Iexec を持たない翻訳単位が多いので、sys/hal/gfx/gfx_core.c と同じ流儀で
 * extern 宣言する (走っているアプリに CTRL+STOP と同じ畳み要求を立てる)。 */
extern int appslot_abort_request(void);

/* GUI 中に v86_* KAPI を断った回数 (PM が emu_read_mem で読む)。 */
volatile u32 v86_gui_reject_count = 0;

/* ======================================================================== */
/*  v86_gui_refuse — GUI 中の V86 入場を断り、呼び手を畳む (票 T8-2)         */
/*                                                                          */
/*  ユーザー決裁 2026-09-12「v86 / VDM は GUI から起動禁止 (CUI 専用)」の     */
/*  最後の砦。表の砦は宣言ビット OS32X_FLAG_CUI_ONLY (app.conf の `cui`) を   */
/*  見る exec_start 側だが、古い v86.bin が NHD に残っていると素通りする。    */
/*                                                                          */
/*  V86 は低位メモリを張り替え BIOS とテキスト VRAM を丸ごと使うので、断って  */
/*  戻り値 -1 を渡すだけでは足りない (受入 F6 と同じ理屈で、断られたことを    */
/*  知らないプログラムがそのまま画面を触りうる)。gfx_init の門と揃えて、      */
/*  abort_req を立て syscall 出口の ring3_abort_check() に畳ませる。          */
/*  CUI 中 (con_sink 無効) は 0 を返して従来どおり通す。                     */
/* ======================================================================== */
int v86_gui_refuse(void)
{
    if (!con_sink_is_enabled()) return !v86_call_admit();
    v86_gui_reject_count++;
    shell_print("Error: v86 is cui only - run this from CUI mode\n", ATTR_RED);
    appslot_abort_request();
    return 1;
}

#define v86_jmpbuf v86_session.jmpbuf
#define v86_active v86_session.active
static volatile enum v86_exit_reason v86_exit_reason = V86_EXIT_NONE;
static volatile int v86_exit_request = 0;
static volatile u32 v86_gp_since_tick = 0;   /* タイマ tick ごとに 0 に戻る #GP 数 */

/* 直近の #GP の観測値。
 *
 * static にすると kernel.map に出ずホストから読めない。セッションが
 * 終わるまで診断値が見えないと、走り続けているゲストの様子が分からず
 * 手が止まる。実際それで詰まったのでグローバルにしてある。 */
u32 v86_gp_cs = 0;
u32 v86_gp_ip = 0;
u32 v86_gp_fl = 0;
u32 v86_gp_n  = 0;

#define V86_FAULT_OP_BYTES       4
#define V86_FAULT_STACK_WORDS    4
#define V86_FETCH_BYTES          16
#define V86_PREFIX_MAX           14

/* #GP 以外の例外が V86 中に起きたときの観測値。
 * v86_fault_handler() が埋める。 */
u32 v86_flt_vec = 0;            /* 例外ベクタ */
u32 v86_flt_cs  = 0;
u32 v86_flt_ip  = 0;
u32 v86_flt_fl  = 0;
u32 v86_flt_op  = 0;            /* CS:IP の先頭 4 バイト */
u32 v86_flt_n   = 0;            /* 発生回数 */
u32 v86_flt_ss  = 0;            /* ゲストの SS:SP。飛び先を追うのに要る */
u32 v86_flt_sp  = 0;
u32 v86_flt_stk[V86_FAULT_STACK_WORDS]; /* SS:SP から 4 ワード (戻り先の手がかり) */

enum v86_exit_reason v86_get_exit_reason(void) { return v86_exit_reason; }
u32 v86_last_gp_cs(void) { return v86_gp_cs; }
u32 v86_last_gp_ip(void) { return v86_gp_ip; }
u32 v86_last_gp_eflags(void) { return v86_gp_fl; }
u32 v86_gp_count(void)   { return v86_gp_n; }

/* ゲストの seg:off を物理アドレスに直す。
 * V86 のリニアアドレスは (seg << 4) + off で、低位 1MB は
 * アイデンティティマッピングなので物理アドレスと一致する。 */
static u8 *v86_ptr(u32 seg, u32 off)
{
    return (u8 *)(((seg & U16_MAX) << X86_REAL_SEG_SHIFT) + (off & U16_MAX));
}

/* ======================================================================== */
/*  #GP 一次ハンドラ                                                        */
/*                                                                          */
/*  戻り値 0 で V86 に復帰、非 0 でセッション終了。                         */
/*                                                                          */
/*  IOPL=3 なので CLI / STI / PUSHF / POPF / IRET はここに来ない。           */
/*  来るのは I/O 許可ビットマップで塞いだポートへの IN/OUT、INT n、          */
/*  そして本当に未対応の命令。                                              */
/*                                                                          */
/*  INT n が来る理由: V86 の INT n は IOPL に関係なくプロテクトモードの      */
/*  IDT を引く仕様で、OS32 のゲートは DPL=0 / ゲストは CPL=3 なので          */
/*  「softint && gate.DPL < CPL」で #GP になる。おかげでトランポリンを       */
/*  仕込まなくても BIOS コールを横取りできる。DPL3 の 80h は v86_int80 へ。 */
/* ======================================================================== */
/* ゲストの IP を n バイト進める。V86 の IP は 16bit なのでラップさせる。 */
static void v86_advance_ip(u32 *frame, u32 n)
{
    frame[V86F_EIP] = (frame[V86F_EIP] + n) & U16_MAX;
}

/* AL / AX への書き戻し (PUSHAD 配列の EAX を直接触る) */
static void v86_set_al(u32 *frame, u32 v)
{
    frame[V86F_EAX] = V86_REG_SET_AL(frame[V86F_EAX], v);
}

static void v86_set_ax(u32 *frame, u32 v)
{
    frame[V86F_EAX] = V86_REG_SET_AX(frame[V86F_EAX], v);
}

/* ======================================================================== */
/*  v86_fault_handler — #GP 以外の例外を V86 中に食らったとき                */
/*                                                                          */
/*  #GP だけ V86 分岐を持たせていた頃は、ゲストが不正命令を実行すると        */
/*  OS32 の汎用例外ハンドラが「カーネルが EIP=0x120 で落ちた」と表示して     */
/*  シェルへ戻していた。**V86 のフォルトがカーネルのバグに化けて見える**の   */
/*  が最悪で、EFLAGS の VM ビットに気づくまで原因が分からない。              */
/*                                                                          */
/*  ここに落ちたらセッションは畳むしかないが、少なくとも                    */
/*  「どのベクタが、ゲストのどの命令で起きたか」は残す。                    */
/* ======================================================================== */
void v86_fault_handler(u32 *frame, u32 vector)
{
    u32 cs = frame[V86F_CS];
    u32 ip = frame[V86F_EIP];
    u32 pc_lin = ((cs & U16_MAX) << X86_REAL_SEG_SHIFT) + (ip & U16_MAX);

    v86_flt_n++;
    v86_flt_vec = vector;
    v86_flt_cs  = cs;
    v86_flt_ip  = ip;
    v86_flt_fl  = frame[V86F_EFLAGS];

    /* 診断値の読み出しでも範囲外は読まない (0x10FFEF はカーネル内)。 */
    if (v86_guest_read_ok(pc_lin, V86_FAULT_OP_BYTES)) {
        const u8 *pc = v86_ptr(cs, ip);
        v86_flt_op  = (u32)pc[0] | ((u32)pc[1] << 8) |
                      ((u32)pc[2] << 16) | ((u32)pc[3] << 24);
    } else {
        v86_flt_op  = U32_MAX;
    }

    /* ゲストのスタック先頭も残す。
     * 「そこへ何処から飛んできたのか」は CS:IP だけでは分からず、
     * 直前の CALL/INT の戻り先がスタックに残っていることが多い。 */
    v86_flt_ss = frame[V86F_SS];
    v86_flt_sp = frame[V86F_ESP];
    {
        u32 sp_lin = ((v86_flt_ss & U16_MAX) << X86_REAL_SEG_SHIFT) + (v86_flt_sp & U16_MAX);
        int i;
        if (v86_guest_read_ok(sp_lin, V86_FAULT_STACK_WORDS * sizeof(u16))) {
            const u16 *sp = (const u16 *)v86_ptr(v86_flt_ss, v86_flt_sp);
            for (i = 0; i < V86_FAULT_STACK_WORDS; i++) {
                v86_flt_stk[i] = sp[i];
            }
        } else {
            for (i = 0; i < V86_FAULT_STACK_WORDS; i++) {
                v86_flt_stk[i] = U32_MAX;
            }
        }
    }

    v86_exit_reason = V86_EXIT_FAULT;
}

static struct v86_context *slice_context;
static volatile int slice_due;
static void save_slice(const u32 *frame, unsigned ip)
{
#ifdef TICK_PROBE
    tick_probe_soft_begin(TP_SOFT_LEAVE);
#endif
    *slice_context = (struct v86_context){
        .eip = frame[ip],
        .cs = frame[ip + V86I_CS - V86I_EIP],
        .eflags = frame[ip + V86I_EFLAGS - V86I_EIP],
        .esp = frame[ip + V86I_ESP - V86I_EIP],
        .ss = frame[ip + V86I_SS - V86I_EIP],
        .es = frame[ip + V86I_ES - V86I_EIP],
        .ds = frame[ip + V86I_DS - V86I_EIP],
        .fs = frame[ip + V86I_FS - V86I_EIP],
        .gs = frame[ip + V86I_GS - V86I_EIP],
        .edi = frame[V86F_EDI],
        .esi = frame[V86F_ESI],
        .ebp = frame[V86F_EBP],
        .ebx = frame[V86F_EBX],
        .edx = frame[V86F_EDX],
        .ecx = frame[V86F_ECX],
        .eax = frame[V86F_EAX],
    };
    v86_exit_reason = V86_EXIT_SLICE;
}

static int v86_deliver_pending(u32 *frame, int ip, int cs, int flags, int sp, int ss);
#include "v86_sound.h"
#include "v86_gp_emulate.inc"

static int v86_gp_dispatch(u32 *frame)
{
    u32 cs  = frame[V86F_CS];
    u32 ip  = frame[V86F_EIP];
    u8 *pc  = v86_ptr(cs, ip);
    u32 len = 0;
    int opsize16 = 1;       /* V86 の既定は 16bit オペランド */

    v86_gp_n++;
    v86_gp_since_tick++;
    v86_gp_cs = cs;
    v86_gp_ip = ip;
    v86_gp_fl = frame[V86F_EFLAGS];

    /* CS:IP がゲストにマップされた 1MB の外を指しているなら命令は読めない
     * (0x10FFEF まで届き得て、それはカーネル内)。デコードせず畳む。
     * ROM (0xC0000-) のコードも実行される (IPL 実測) ので RAM に限らない。 */
    if (!v86_guest_read_ok(((cs & U16_MAX) << X86_REAL_SEG_SHIFT) + (ip & U16_MAX), V86_FETCH_BYTES)) {
        v86_exit_reason = V86_EXIT_FAULT;
        return 1;
    }

    /* ゲストの割り込み状態に依存しない歯止め。
     * CLI したまま #GP を出し続けるゲストはここで止める。
     *
     * カウンタはタイマ IRQ が来るたびに 0 に戻る (v86_tick_and_check_timeout)。
     * ゲストが正常に走っている限り実タイマは 100Hz で入るので、
     * 何時間遊んでもここには到達しない。ゲストが CLI したまま
     * 暴走すると実 IF が落ちてタイマが止まり、そこで初めて溜まり始める。
     *
     * 累計で数えていた頃は、遊べるようになった途端に
     * **正常なプレイが 35 秒で打ち切られた** (キーボードのステータス
     * ポーリングだけで 1,300 回/秒 の #GP が出る)。 */
    if (v86_gp_since_tick > V86_GP_LIMIT) {
        v86_exit_reason = V86_EXIT_GP_LIMIT;
        return 1;
    }


    /* プレフィックスを読み飛ばす。
     * 0x66 だけはオペランドサイズを変えるので覚えておく。
     * x86 の命令長上限は 15 バイトなので、それを超えて続くプレフィックス列は
     * デコードを打ち切る (範囲チェック済みの 16 バイトからもはみ出さない)。 */
    for (;;) {
        u8 b;
        if (len >= V86_PREFIX_MAX) {
            v86_exit_reason = V86_EXIT_UNKNOWN_OP;
            return 1;
        }
        b = pc[len];
        if (b == 0x66) { opsize16 = 0; len++; continue; }
        if (b == 0x67 || b == 0xF3 || b == 0xF2 || b == 0xF0 ||
            b == 0x2E || b == 0x36 || b == 0x3E || b == 0x26 ||
            b == 0x64 || b == 0x65 || b == 0x9B) {
            len++;
            continue;
        }
        break;
    }

    /* `v86 -g` の採取中だけ: 記録を嘘にする命令 (INS/OUTS、66h 付きの
     * IN/OUT EAX) は扱わずに打ち切る。採取中でなければ常に 0
     * (票 TASK_PEGC480_REALHW §3 段 1、sys/platform/pc98/kdebug/v86_gcap.c)。 */
    if (kdebug.ops.gcap_insn_abort && kdebug.ops.gcap_insn_abort(opsize16, pc[len])) {
        v86_exit_reason = V86_EXIT_UNKNOWN_OP;
        return 1;
    }

    if (v86_gp_emulate(frame, pc, len, opsize16)) return 1;
    /* At IOPL3 STI executes on the CPU. A successfully emulated trapped
     * instruction has completed, including one immediately after STI. */
    return v86_deliver_pending(frame, V86F_EIP, V86F_CS, V86F_EFLAGS,
                               V86F_ESP, V86F_SS);
}

int v86_gp_handler(u32 *frame)
{
#ifdef TICK_PROBE
    tick_probe_if_begin(EFLAGS_IF);
#endif
    int rc = v86_gp_dispatch(frame);
    if (!rc && slice_context && slice_due) {
        save_slice(frame, V86F_EIP);
        rc = 1;
    }
#ifdef TICK_PROBE
    if (!rc) tick_probe_if_end(EFLAGS_IF);
#endif
    return rc;
}

/* ======================================================================== */
/*  割り込み反射                                                            */
/*                                                                          */
/*  V86 実行中に実ハードウェアの IRQ が入ると、CPU は IDT 経由で Ring0 の    */
/*  IRQ スタブに来る。OS32 自身の処理を済ませたあと、ゲストにも同じ割り込みを */
/*  見せたい場合はここでリアルモードのソフトウェア割り込みを合成する。      */
/*                                                                          */
/*  やることは実機の INT n と同じ:                                          */
/*    ゲストスタックに FLAGS, CS, IP を積む → IVT[vector] から CS:IP を     */
/*    ロード → IF と TF を落とす                                            */
/*                                                                          */
/*  Phase 0 の実測で、Ys が差し替えている割り込みは IRQ12 (INT 14h) ただ 1 本 */
/*  で、FM の演奏はそれだけに依存していることが分かっている。前回の実装は    */
/*  IRQ0/1/2 しか注入しておらず、ゲストが使う唯一の IRQ を落としていた       */
/*  (docs/archive/v21/v86v2/03_ys_profile.md §4)。                                */
/* ======================================================================== */

static volatile u32 v86_irq_n = 0;


/* セッションのタイムアウト。タイマ反射のたびに数え、上限を超えたら
 * セッションを畳む。
 *
 * 注意: IOPL=3 ではゲストの CLI が実 IF を落とすため、ゲストが CLI した
 * まま暴走するとタイマ割り込み自体が来なくなり、この計測も止まる。
 * その場合の脱出手段は別途必要 (docs/archive/v21/v86v2/04_implementation_status.md §7)。 */
static volatile u32 v86_tick_limit = 0;

u32 v86_irq_reflect_count(void) { return v86_irq_n; }
int v86_is_active(void)         { return v86_active; }

/* 割り込み合成の本体。#GP フレームと IRQ フレームでインデックスが
 * 1 ワードずれるだけで、やることは同じ (実機の INT n と等価)。
 *
 * 戻り値 1 = 注入成功 / 0 = ゲストスタックが不正で注入できず。
 * SS:SP はゲストが自由に書ける値で、(SS<<4)+SP は最大 0x10FFEF まで
 * 届く — それはカーネルの中。検証せずに 6 バイト書くとゲストが任意の
 * カーネル領域を破壊できるので、必ず範囲を確認する。 */
static int v86_do_int(u32 *frame, u32 vector,
                      int i_eip, int i_cs, int i_eflags, int i_esp, int i_ss,
                      int keep_if)
{
    u32 sp;
    u32 sp_lin;
    u16 *gstack;
    const u16 *ivt;

    /* ゲストスタックに 3 ワード積む。SP は 16bit なのでラップさせる。 */
    sp = (frame[i_esp] - V86_IRET_BYTES) & U16_MAX;
    sp_lin = ((frame[i_ss] & U16_MAX) << X86_REAL_SEG_SHIFT) + sp;
    if (!v86_guest_range_ok(sp_lin, V86_IRET_BYTES)) {
        return 0;
    }
    ivt = (const u16 *)(vector * V86_IVT_ENTRY_BYTES);
    u16 offset = ivt[0], segment = ivt[1];
    if (!v86_guest_read_ok(((u32)segment << X86_REAL_SEG_SHIFT) + offset, 1))
        return 0;
    gstack = (u16 *)v86_ptr(frame[i_ss], sp);
    gstack[0] = (u16)frame[i_eip];
    gstack[1] = (u16)frame[i_cs];
    gstack[V86_IRET_FLAGS_WORD] = (u16)frame[i_eflags];
    frame[i_esp] = sp;
    frame[i_eip] = offset;
    frame[i_cs] = segment;

    /* 実機の割り込み受理と同じく IF と TF を落とす。
     * ゲストの IRET がスタックから FLAGS を戻すので IF は自動で復帰する。 */
    frame[i_eflags] &= ~(keep_if ? EFLAGS_TF : (EFLAGS_IF | EFLAGS_TF));
    return 1;
}

static int v86_deliver_pending(u32 *frame, int ip, int cs, int flags, int sp, int ss)
{
    if (slice_context && v86_session.soft_input) {
        u32 elapsed = tick_count - v86_session.soft_jiffy;
        if (elapsed >= v86_tick_limit) {
            v86_exit_reason = V86_EXIT_TIMEOUT;
            return 1;
        }
        /* Bound delivery per host jiffy. Masking leaves elapsed time owed. */
        if (elapsed != v86_session.delivery_jiffy) {
            v86_session.delivery_jiffy = elapsed;
            v86_session.delivered = 0;
        }
        if (v86_session.ticks < elapsed && v86_session.delivered < 10)
            v86_pic_request(0);
    }
    if (!(frame[flags] & EFLAGS_IF)) return 0;
    u32 vector;
    int irq = v86_pic_candidate(&vector);
    if (irq < 0) return 0;
    if (!v86_do_int(frame, vector, ip, cs, flags, sp, ss, 0)) {
        v86_exit_reason = V86_EXIT_FAULT;
        return 1;
    }
    v86_pic_commit(irq);
    ++v86_irq_n;
    /* A cooperative session charges IRQ0 once, including a request held
     * across a refill or delivered after the guest unmasks the PIC. */
    if (slice_context && irq == 0) {
        ++v86_session.ticks;
        ++v86_session.delivered;
    }
    return 0;
}

/* A busy DOS loop need not trap after IRET. Use the intermediate PIT
 * interrupts to retire overdue guest periods without ending the slice. */
int v86_refill_timer_irq(u32 *frame)
{
    if (!slice_context || !v86_session.soft_input) return 0;
    if (tick_count - v86_session.soft_jiffy > v86_session.ticks &&
        v86_deliver_pending(frame, V86I_EIP, V86I_CS, V86I_EFLAGS, V86I_ESP, V86I_SS))
        return 1;
    if (v86_session.sound_refill) {
        save_slice(frame, V86I_EIP);
        return 1;
    }
    return 0;
}

void v86_reflect_irq(u32 *frame, u32 irq)
{
#ifdef TICK_PROBE
    if (irq == 0) tick_probe_soft_jiffy(v86_active && (frame[V86I_EFLAGS] & EFLAGS_VM));
#endif
    if (irq == 0 && v86_session.mouse_started && legacy_active()) {
        mouse_guest_poll();
        v86_mouse_tick();
    }
    if (!v86_active && !(irq == 1 && v86_session.soft_input)) return;
    if (irq == 0 && slice_context) slice_due = 1;
    if (irq || !slice_context || !v86_session.soft_input) v86_pic_request(irq);
    /* Hardware interrupt entry from VM is already past any STI shadow. */
    if (!(frame[V86I_EFLAGS] & EFLAGS_VM)) return;
    if (v86_deliver_pending(frame, V86I_EIP, V86I_CS, V86I_EFLAGS, V86I_ESP, V86I_SS)) {
        v86_exit_request = 1;
        return;
    }
    if (irq == 0 && slice_context && !v86_exit_request) {
        /* IRQ0 has acknowledged the physical PIC. Resume the reflected
         * guest handler if delivery changed the return frame. */
        save_slice(frame, V86I_EIP);
        v86_exit_request = 1;
    }
}

/* 戻り値 1 = 成功 / 0 = ゲストスタック不正 (呼び出し元でセッションを畳む) */
int v86_inject_int(u32 *frame, u32 vector)
{
    /* `v86 -g` の ROM 呼び出しだけは IF を落とさない (v86_gcap_keep_if)。
     * IOPL=3 ではゲストの IF が実 IF なので、落とすと ROM が STI しない限り
     * タイマ IRQ が来ず、時間の見切り (v86_tick_and_check_timeout) も
     * 脱出ホットキーも効かない。採取中はゲストの PIC を全部塞いでいるので、
     * 実 IRQ は OS32 の ISR へ行くだけでゲストへは反射しない。 */
    return v86_do_int(frame, vector,
                      V86F_EIP, V86F_CS, V86F_EFLAGS, V86F_ESP, V86F_SS,
                      (kdebug.ops.gcap_keep_if ? kdebug.ops.gcap_keep_if() : 0));
}

/* INT 80h reaches the DPL3 gate without #GP at IOPL3. Reuse the
 * software-INT injection policy with the error-code-free frame offsets.
 * EIP already points past INT; leave pushad and ES/DS/FS/GS untouched. */
void v86_int80(u32 *frame)
{
    if (!v86_do_int(frame, RING3_SYSCALL_VECTOR,
                    V86I_EIP, V86I_CS, V86I_EFLAGS, V86I_ESP, V86I_SS,
                    (kdebug.ops.gcap_keep_if ? kdebug.ops.gcap_keep_if() : 0))) {
        v86_exit_reason = V86_EXIT_FAULT;
        v86_exit_to_kernel();
    }
}

/* キーボード ISR から。脱出ホットキーを受けたことを記録する。
 * ここで longjmp しないのは、割り込みスタックの畳み方を 1 か所
 * (asm スタブ) に寄せるため。タイマのタイムアウトと同じ作法。 */
void v86_request_exit(void)
{
    if (!v86_sound_stop() && v86_session.soft_input) v86_session.soft_stop = 1;
    if (!v86_active) {
        return;
    }
    v86_exit_request = 1;
    v86_exit_reason = V86_EXIT_HOTKEY;
}

/* キーボード IRQ スタブから。畳むべきなら非 0 を返す。 */
int v86_check_exit_request(void)
{
    if (!v86_active || !v86_exit_request) {
        return 0;
    }
    v86_exit_request = 0;
    return 1;
}

/* タイマ IRQ の反射経路から呼ばれる。上限を超えたら非 0 を返す。 */
int v86_tick_and_check_timeout(void)
{
    if (!v86_active || v86_tick_limit == 0) {
        return 0;
    }
    /* 割り込み反射の失敗 (ゲストスタック不正) などで脱出要求が立って
     * いたら、タイマ経路でもセッションを畳む。ホットキー以外の要求は
     * キーボード IRQ が来ない限り放置されてしまうため。 */
    if (v86_exit_request && v86_exit_reason != V86_EXIT_SLICE) {
        v86_exit_request = 0;
        return 1;
    }
    /* 生きているタイマは「ゲストが暴走していない」ことの証明。
     * #GP ウォッチドッグの budget をここで戻す。 */
    v86_gp_since_tick = 0;

    if (!slice_context && ++v86_session.ticks >= v86_tick_limit) {
        v86_exit_reason = V86_EXIT_TIMEOUT;
        return 1;
    }
    return v86_check_exit_request();
}

/* #GP スタブから呼ばれる脱出口。v86_run() の setjmp 地点へ戻る。 */
void v86_longjmp_out(void)
{
    if (v86_active) input_work_invalidate_locked();
#ifdef TICK_PROBE
    if (slice_context) tick_probe_soft_begin(TP_SOFT_LEAVE);
#endif
    v86_active = 0;
    exec_longjmp(v86_jmpbuf);
}

/* ======================================================================== */
/*  v86_run — 1 セッションを実行して終了理由を返す                          */
/* ======================================================================== */
int v86_run(const struct v86_context *ctx)
{
    return v86_run_limit(ctx, V86_TICK_LIMIT);
}

int v86_run_slice(struct v86_context *ctx)
{
    if (!ctx || slice_context || v86_active) return -1;
    slice_due = 0;
    slice_context = ctx;
    int reason = v86_run_limit(ctx, V86_TICK_LIMIT);
    slice_context = 0;
    return reason;
}

/* Also called before the app fault longjmp. Keep exception IF disabled;
 * normal v86_run restores its caller EFLAGS after this common unwind. */
void v86_runtime_end(void)
{
    if (v86_active) input_work_invalidate_locked();
    slice_context = 0;
    v86_active = 0;
    if (!v86_session.running) return;
    if (platform_irq_reserved(V86_IRQ_SOUND)) irq_disable(V86_IRQ_SOUND);
    irq_disable(V86_IRQ_VSYNC);
    tss_set_esp0(v86_session.saved_esp0);
    v86_session.running = 0;
    irq_restore(v86_session.saved_eflags & ~EFLAGS_IF);
}

int v86_run_limit(const struct v86_context *ctx, u32 tick_limit)
{
    if (!v86_session.open || v86_active) {
        return -1;      /* 再入禁止 */
    }

    /* セッションから抜けるのは #GP ハンドラからの longjmp なので、
     * 戻ってきた時点の EFLAGS は「例外に入った直後の状態」になっている。
     *
     *   - IF は割り込みゲートが自動でクリアしている
     *   - IOPL は V86 ゲストの値 (3) がそのまま残る
     *
     * longjmp は EFLAGS を復元しないため、これを直さずに返すと
     * カーネルが割り込み禁止のまま動き続ける。実際にこれを踏んで、
     * シェルがタイマ待ちループから二度と抜けなくなった。
     * (irq_save は CLI も行うが、直後の v86_enter がゲスト EFLAGS を
     *  iretd でロードするので問題ない) */
    v86_session.saved_eflags = irq_save();
    if (!v86_session.mouse_started) {
        v86_mouse_buttons(mouse_guest_begin());
        v86_session.mouse_started = 1;
    }
    v86_session.running = 1;

    v86_exit_reason = V86_EXIT_NONE;
    v86_exit_request = 0;
    v86_gp_n = 0;
    v86_gp_since_tick = 0;
    v86_irq_n = 0;
    if (!slice_context) v86_session.ticks = 0;
    v86_tick_limit = tick_limit;
    v86_session.saved_esp0 = tss_get_esp0();

    /* サウンドボードの IRQ をセッション中だけ開ける。
     * ゲストの FM ドライバは OPN のタイマ割り込みで演奏を進めるので、
     * これを開けないと「音源は見えるのに曲が鳴らない」状態になる。 */
    if (platform_irq_reserved(V86_IRQ_SOUND)) irq_enable(V86_IRQ_SOUND);

    /* VSYNC もセッション中だけ開ける。OS32 は使わないので普段は塞いである。
     * Ys はフィールドに入ると自分で IRQ2 のマスクを外し (実測: master IMR が
     * 0x7D → 0x79)、VSYNC ハンドラでフレームカウンタを減らす。
     * 本体は 0160:0866 でそれが 0 になるのを待つので、届かないと
     * **タイトルは越えられても画面が 1 フレームも進まない**。 */
    irq_enable(V86_IRQ_VSYNC);

    if (exec_setjmp(v86_jmpbuf) == 0) {
        if (slice_context && v86_session.soft_input) {
            struct v86_context *c = slice_context;
            u32 frame[] = {c->eip, c->cs, c->eflags, c->esp, c->ss};
            if (v86_deliver_pending(frame, 0, 1, 2, 3, 4)) goto leave;
            c->eip = frame[0];
            c->cs = frame[1];
            c->eflags = frame[2];
            c->esp = frame[3];
        }
        input_work_invalidate_locked();
        v86_active = 1;
#ifdef TICK_PROBE
        if (slice_context) tick_probe_soft_end(TP_SOFT_ENTER);
        tick_probe_if_end(EFLAGS_IF); /* guest CLI is outside the OS32 interval */
#endif
        v86_enter(ctx);         /* 正常には戻らない */
    }

leave:
    /* longjmp で戻ってきた */
#ifdef TICK_PROBE
    tick_probe_if_begin(EFLAGS_IF);
#endif
    v86_runtime_end();
    irq_restore(v86_session.saved_eflags);

    return (int)v86_exit_reason;
}

/* ======================================================================== */
/*  Phase 1 スモークテスト                                                  */
/*                                                                          */
/*  最小の 16bit コードを V86 で実行し、以下を一度に確認する:               */
/*    - iretd による V86 遷移が成立する                                     */
/*    - ゲストがメモリと TVRAM に書ける (ページの USER 属性が効いている)    */
/*    - HLT が #GP としてカーネルに落ちてくる                               */
/*    - TSS.ESP0 経由のスタック切替が壊れていない                           */
/*    - longjmp でセッションから抜けてカーネルが生き残る                    */
/*                                                                          */
/*  当初は検証後に削除する予定だったが、KAPI (v86_smoke_test) と v86         */
/*  コマンドの自己診断に組み込まれて現役になった。削除すると KAPI            */
/*  レイアウトが変わり既存バイナリを全て無効化するため、残している。         */
/* ======================================================================== */

/* ゲストコード:
 *   MOV AX,8C00 / MOV ES,AX / XOR DI,DI / MOV AX,1234 / MOV ES:[DI],AX
 *   MOV AX,A000 / MOV ES,AX / MOV DI,009E / MOV AX,'V' / MOV ES:[DI],AX
 *   MOV AX,A200 / MOV ES,AX / MOV DI,009E / MOV AL,E1  / MOV ES:[DI],AL
 *   HLT
 * 0x8C000 に 0x1234 を書き、画面右上に白い 'V' を出してから HLT する。 */
/* ゲストコード。正本は sys/platform/pc98/legacy/v86_test16.asm。
 * 変更したら次で再生成すること:
 *   nasm -f bin sys/platform/pc98/legacy/v86_test16.asm -o /tmp/t.bin
 *
 * 動作: メモリ書き込み → 許可ポート I/O (トラップしない) →
 *       拒否ポート I/O (#GP で捕まる) → IVT[08h] に自前 ISR を登録 →
 *       STI して IRQ0 の反射を 3 回待つ → 証拠を書いて HLT */
static const u8 v86_test_code[] = {
    0xB8, 0x00, 0x8C, 0x8E, 0xC0, 0x31, 0xFF, 0xB8, 0x34, 0x12, 0x26, 0x89,
    0x05, 0xB0, 0x00, 0xE6, 0x5F, 0xE4, 0x60, 0xE4, 0x00, 0xB0, 0x55, 0xE6,
    0x00, 0x31, 0xC0, 0x8E, 0xC0, 0x26, 0xC7, 0x06, 0x20, 0x00, 0x5E, 0x00,
    0x26, 0xC7, 0x06, 0x22, 0x00, 0x00, 0x8A, 0xB8, 0x00, 0x8C, 0x8E, 0xD8,
    0xC7, 0x06, 0x04, 0x00, 0x00, 0x00, 0xFB, 0xA1, 0x04, 0x00, 0x83, 0xF8,
    0x03, 0x72, 0xF8, 0xFA, 0xB4, 0x04, 0xB0, 0x90, 0xCD, 0x1B, 0xBB, 0x00,
    0x00, 0x73, 0x08, 0x80, 0xFC, 0x60, 0x75, 0x03, 0xBB, 0x05, 0xB1, 0x89,
    0x1E, 0x06, 0x00, 0xC7, 0x06, 0x02, 0x00, 0x78, 0x56, 0xF4, 0x50, 0x1E,
    0xB8, 0x00, 0x8C, 0x8E, 0xD8, 0xFF, 0x06, 0x04, 0x00, 0xB0, 0x20, 0xE6, 0x00, 0x1F,
    0x58, 0xCF
};

/* スモークテストの結果を外から観測できるように残す。
 * 直接低位 (V86_LOW) はセッション終了で復元されるので、
 * 判定に使った値をカーネル側にコピーしておく (kernel.map 経由で読める)。 */
u32 v86_smoke_result = U32_MAX;
u32 v86_smoke_magic  = 0;
u32 v86_smoke_reason = 0;
u32 v86_smoke_magic2 = 0;   /* 拒否ポート #GP 後も継続できたか */
u32 v86_smoke_gp     = 0;   /* セッション中の #GP 回数 */
u32 v86_smoke_iotrap = 0;   /* うち I/O トラップ回数 */
u32 v86_smoke_irq    = 0;   /* ゲストへ反射した IRQ 回数 */
u32 v86_smoke_gcnt   = 0;   /* ゲスト ISR が数えた回数 */
u32 v86_smoke_bios   = 0;   /* ゲストから見た BIOS コールの結果 */
u32 v86_smoke_bcnt   = 0;   /* カーネルが処理した BIOS コール数 */
u32 v86_smoke_gpcs   = 0;   /* 最後に #GP したゲスト CS */
u32 v86_smoke_gpip   = 0;   /* 同 IP */
u32 v86_smoke_gpop   = 0;   /* 同 先頭オペコード 4 バイト */
u32 v86_smoke_gpfl   = 0;   /* 同 ゲスト EFLAGS (IOPL 確認用) */

int v86_smoke_test(void)
{
    struct v86_context ctx = {0};
    volatile u16 *magic;
    int reason;
    u32 i;

    if (v86_gui_refuse()) return -1;    /* 票 T8-2 */

    if (v86_mem_setup(exec_ledger_owner()) != 0) {
        v86_smoke_result = 0x8001;
        return -1;
    }

    /* 直接低位 (V86_LOW) をゲストに開放しているので、ここへの
     * 書き込みはそのままゲストのメモリになる。 */
    for (i = 0; i < sizeof(v86_test_code); i++) {
        ((volatile u8 *)V86_TEST_CODE_ADDR)[i] = v86_test_code[i];
    }
    /* 仮想 PIC の既定は実機どおり IRQ0 (タイマ) がマスクされている。
     * このテストは「反射したタイマ IRQ がゲスト ISR に届くこと」を
     * 確かめるものなので、ここだけ開ける。ゲストコード側で OCW1 を
     * 書くのが筋だが、あのバイト列は相対ジャンプと絶対 IVT 値
     * (mov es:[0x20], 0x005E) が混在していて先頭に命令を足せない。
     *
     * **IRQ0 以外は開けてはいけない。** 以前は 0x00 (全開) にしていたが、
     * セッション中は VSYNC (IRQ2) とキーボード (IRQ1) の実割り込みが
     * 走っている。ゲストの IVT は実機から引き継いだままなので、それらは
     * BIOS ROM のハンドラへ落ちて PIC のポートを叩き、I/O トラップが
     * 2 回を超えて **テストが不定期に FAILED になる**。
     * 実測した失敗時の v86_iolog:
     *   OUT 0000=0B / IN 0000=04 / OUT 0000=20  at FD80:0169-0187
     * この 3 件はゲストの動作ではなく実 IRQ の反射先の副作用でしかない。 */
    v86_pic_set_imr(0, 0xFE);       /* IRQ0 だけ通す */

    magic = (volatile u16 *)V86_TEST_MAGIC_ADDR;
    *magic = 0;
    *(volatile u16 *)(V86_TEST_MAGIC_ADDR + 2) = 0;

    ctx.eip    = 0x0000;
    ctx.cs     = (u32)(V86_TEST_CODE_ADDR >> 4);
    ctx.eflags = V86_EFLAGS_INIT;
    ctx.esp    = V86_TEST_STACK_TOP;
    ctx.ss     = (u32)(V86_TEST_STACK_ADDR >> 4);
    ctx.es     = ctx.ss;
    ctx.ds     = ctx.ss;
    ctx.fs     = ctx.ss;
    ctx.gs     = ctx.ss;

    reason = v86_run(&ctx);

    /* teardown で直接低位 (V86_LOW) を復元するので、判定材料を先に退避する */
    v86_smoke_magic  = (u32)*magic;
    v86_smoke_magic2 = (u32)*(volatile u16 *)(V86_TEST_MAGIC_ADDR + 2);
    v86_smoke_reason = (u32)reason;
    v86_smoke_gp     = v86_gp_count();
    v86_smoke_iotrap = v86_io_trap_count();
    v86_smoke_irq    = v86_irq_reflect_count();
    v86_smoke_gcnt   = (u32)*(volatile u16 *)(V86_TEST_MAGIC_ADDR + 4);
    v86_smoke_bios   = (u32)*(volatile u16 *)(V86_TEST_MAGIC_ADDR + 6);
    v86_smoke_bcnt   = v86_bios_call_count();
    v86_smoke_gpcs   = v86_last_gp_cs();
    v86_smoke_gpip   = v86_last_gp_ip();
    v86_smoke_gpop   = *(volatile u32 *)v86_ptr(v86_smoke_gpcs, v86_smoke_gpip);
    v86_smoke_gpfl   = v86_last_gp_eflags();

    v86_mem_teardown();

    /* 拒否ポートの IN/OUT に加え、IRQ0 の各 ISR が EOI を送る。 */
    v86_smoke_result = (reason == V86_EXIT_HLT &&
                        v86_smoke_magic  == V86_TEST_MAGIC &&
                        v86_smoke_magic2 == 0x5678U &&
                        v86_smoke_iotrap == 2U + v86_smoke_gcnt &&
                        v86_smoke_gcnt   >= 3U &&
                        v86_smoke_bios   == 0xB105U &&
                        v86_smoke_bcnt   == 1U) ? 0 : 1;
    return (int)v86_smoke_result;
}

/* ======================================================================== */
/*  ディスク読み出しテスト (Phase 3-3b)                                     */
/*                                                                          */
/*  ゲストに INT 1Bh の READ DATA を発行させ、読めた内容をカーネルが         */
/*  loop_dev で直接読んだものと突き合わせる。BIOS の HLE が本当に            */
/*  ディスクの中身を運べているかを、ゲスト側の自己申告に頼らず確かめる。    */
/* ======================================================================== */

/* 正本は sys/platform/pc98/legacy/v86_test16_disk.asm。
 *   nasm -f bin sys/platform/pc98/legacy/v86_test16_disk.asm -o /tmp/t.bin で再生成する。 */
static const u8 v86_disk_code[] = {
    0xB8, 0x00, 0x8C, 0x8E, 0xD8, 0xC7, 0x06, 0x08, 0x00, 0x00, 0x00, 0xB8,
    0x00, 0x8D, 0x8E, 0xC0, 0x31, 0xED, 0xB1, 0x00, 0xB5, 0x01, 0xB6, 0x00,
    0xB2, 0x01, 0xBB, 0x00, 0x01, 0xB8, 0x90, 0x06, 0xCD, 0x1B, 0x72, 0x06,
    0xC7, 0x06, 0x08, 0x00, 0x5C, 0xD1, 0xF4
};

/* 検証用に外へ出す値 */
u32 v86_disk_result = U32_MAX;
u32 v86_disk_marker = 0;        /* ゲストが書いた成功マーカー */
u32 v86_disk_cmp    = 0;        /* 直読との一致バイト数 */
u32 v86_disk_reason = 0;

int v86_disk_test(const char *path)
{
    struct v86_context ctx = {0};
    static u8 ref[V86_DISK_SECLEN];
    const u8 *got;
    u32 i, same;
    int reason;
    u16 cyls; u8 heads, spt; u16 bps; u32 total;

    if (v86_gui_refuse()) return -1;    /* 票 T8-2 */

    v86_disk_result = U32_MAX;
    v86_disk_marker = 0;
    v86_disk_cmp    = 0;

    /* 先にカーネル側で「正解」を読んでおく。
     * 直接低位 (V86_LOW) の session を始める前に読むこと
     * (session 中は低位がゲストの RAM になる)。 */
    if (v86_bios_attach_disk(path) != 0) {
        v86_disk_result = 0x8001;
        return -1;
    }
    /* ゲスト側のテストコードは 256 バイト/セクタ固定で書いてある
     * (PC-98 2HD のブートトラックは 256B x 16 が標準)。
     * イメージがそれ以外なら、突き合わせが成立しないので弾く。 */
    if (platform_loop_dev_get_geometry(V86_DISK_SLOT, &cyls, &heads, &spt,
                              &bps, &total) != 0) {
        v86_bios_detach_disk();
        v86_disk_result = 0x8004;
        return -1;
    }
    if (bps != V86_DISK_SECLEN) {
        v86_bios_detach_disk();
        v86_disk_result = 0x8005;
        return -1;
    }
    if (platform_loop_dev_read_chs(V86_DISK_SLOT, 0, 0, 1, ref) != 0) {
        v86_bios_detach_disk();
        v86_disk_result = 0x8002;
        return -1;
    }

    if (v86_mem_setup(exec_ledger_owner()) != 0) {
        v86_bios_detach_disk();
        v86_disk_result = 0x8003;
        return -1;
    }

    for (i = 0; i < sizeof(v86_disk_code); i++) {
        ((volatile u8 *)V86_TEST_CODE_ADDR)[i] = v86_disk_code[i];
    }
    *(volatile u16 *)(V86_TEST_MAGIC_ADDR + 8) = 0;

    ctx.eip    = 0x0000;
    ctx.cs     = (u32)(V86_TEST_CODE_ADDR >> 4);
    ctx.eflags = V86_EFLAGS_INIT;
    ctx.esp    = V86_TEST_STACK_TOP;
    ctx.ss     = (u32)(V86_TEST_STACK_ADDR >> 4);
    ctx.es     = ctx.ss;
    ctx.ds     = ctx.ss;
    ctx.fs     = ctx.ss;
    ctx.gs     = ctx.ss;

    reason = v86_run(&ctx);

    /* teardown で直接低位 (V86_LOW) を復元する前に結果を回収する */
    v86_disk_marker = (u32)*(volatile u16 *)(V86_TEST_MAGIC_ADDR + 8);
    got = (const u8 *)V86_TEST_BUF_ADDR;
    same = 0;
    for (i = 0; i < V86_DISK_SECLEN; i++) {
        if (got[i] == ref[i]) {
            same++;
        }
    }
    v86_disk_cmp = same;
    v86_disk_reason = (u32)reason;

    v86_mem_teardown();
    v86_bios_detach_disk();

    v86_disk_result = (reason == V86_EXIT_HLT &&
                       v86_disk_marker == 0xD15CU &&
                       same == V86_DISK_SECLEN) ? 0 : 1;
    return (int)v86_disk_result;
}

/* ======================================================================== */
/*  ディスクイメージからのブート                                            */
/*                                                                          */
/*  PC-98 の起動シーケンスをなぞる: IPL (C0/H0/S1) を 1FC0:0000 に読み、     */
/*  SS:SP をBIOS 相当の低位スタックに置いて、そこへ制御を渡す。             */
/*  あとはゲストが INT 1Bh を使って自力で続きを読み込む。                   */
/* ======================================================================== */

u32 v86_boot_reason  = 0;   /* 終了理由 */
u32 v86_boot_gp      = 0;   /* #GP 回数 */
u32 v86_boot_bios    = 0;   /* BIOS コール回数 */
u32 v86_boot_iotrap  = 0;   /* I/O トラップ回数 */
u32 v86_boot_ioport  = 0;   /* 最後にトラップした I/O ポート */
u32 v86_boot_gpcs    = 0;   /* 最後の #GP のゲスト CS */
u32 v86_boot_gpip    = 0;   /* 同 IP */
u32 v86_boot_gpop    = 0;   /* 同 オペコード 4 バイト */
u32 v86_boot_irq     = 0;   /* ゲストへ反射した IRQ 回数 */

int v86_boot_prepare(const char *path, const char *second, struct v86_context *ctx)
{

    if (v86_gui_refuse()) return -1;    /* 票 T8-2 */

    if (v86_bios_attach_disk(path) != 0) {
        return -1;
    }
    if (second != (const char *)0 &&
        v86_bios_attach_second(second) != 0) {
        v86_bios_detach_disk();
        return -1;
    }
    if (v86_mem_setup(exec_ledger_owner()) != 0) {
        v86_bios_detach_disk();
        return -2;
    }

    /* IPL を読む。ここはカーネルが直接読む (ゲストはまだ動いていない)。
     *
     * FDD: C0/H0/S1 の 1 セクタ (boot_fd1)。
     * HDD: **LBA 0 から 1024 バイト** (bios1b.c boot_hd() の
     *      `sxsi_read(..., 0, mem + 0x1fc00, 0x400)`)。
     *      1 セクタだけ読むと IPL 後半が欠けて静かに壊れる。 */
    if ((v86_bios_boot_daua() & BIOS_DA_TYPE_MASK) == V86_DAUA_HDD) {
        u16 bps = 0;
        u32 count;
        if (platform_loop_dev_get_geometry(V86_DISK_SLOT, 0, 0, 0, &bps, 0) != 0 ||
            bps == 0) {
            v86_mem_teardown();
            v86_bios_detach_disk();
            return -3;
        }
        count = V86_HDD_IPL_BYTES / bps;
        if (count == 0) {
            count = 1;
        }
        if (platform_loop_dev_read_lba(V86_DISK_SLOT, 0, count,
                              (void *)V86_IPL_ADDR) != 0) {
            v86_mem_teardown();
            v86_bios_detach_disk();
            return -3;
        }
    } else if (platform_loop_dev_read_chs(V86_DISK_SLOT, 0, 0, 1,
                                 (void *)V86_IPL_ADDR) != 0) {
        v86_mem_teardown();
        v86_bios_detach_disk();
        return -3;
    }

    ctx->eip    = 0x0000;
    ctx->cs     = V86_IPL_SEG;
    ctx->eflags = V86_EFLAGS_INIT;
    ctx->esp    = V86_BOOT_SP;
    ctx->ss     = V86_BOOT_SS;
    ctx->es     = 0x0000;
    ctx->ds     = 0x0000;
    ctx->fs     = 0x0000;
    ctx->gs     = 0x0000;

    return 0;
}

int v86_boot2(const char *path, const char *second)
{
    struct v86_context ctx = {0};
    if (v86_call_pinned() && v86_sound_candidate()) return v86_sound_boot(path, second);
    int reason = v86_boot_prepare(path, second, &ctx);
    if (reason) return reason;
    reason = v86_run(&ctx);

    /* teardown 前に観測値を回収する */
    v86_boot_reason = (u32)reason;
    v86_boot_gp     = v86_gp_count();
    v86_boot_bios   = v86_bios_call_count();
    v86_boot_iotrap = v86_io_trap_count();
    v86_boot_ioport = (u32)v86_io_last_port();
    v86_boot_irq    = v86_irq_reflect_count();
    v86_boot_gpcs   = v86_last_gp_cs();
    v86_boot_gpip   = v86_last_gp_ip();
    v86_boot_gpop   = *(volatile u32 *)v86_ptr(v86_boot_gpcs, v86_boot_gpip);

    v86_mem_teardown();
    v86_bios_detach_disk();
    return reason;
}

int v86_boot(const char *path)
{
    return v86_boot2(path, (const char *)0);
}

void v86_cui_display_restore(void)
{
    display_restore_98();
}
