#include "platform_v86_isr.h"
;; ============================================================
;; isr_stub.asm — 割り込みハンドラASMスタブ (32ビット)
;;
;; CPU例外とIRQの割り込みを受け取り、Cハンドラにディスパッチする。
;; 全レジスタを保存・復帰し、IRETDで復帰する。
;; ============================================================

%include "sys/arch/x86/kernel/cpu_flags.inc"
;; セレクタの正典は sys/arch/x86/kernel/gdt.h (値の一致は host 試験で固定)。
%include "sys/arch/x86/kernel/entry_layout.inc"
%include "sys/arch/x86/kernel/iret_user.inc"

cpu 386

;; ============================================================
;; V86 からの遷移では CPU が DS/ES/FS/GS を null セレクタにクリアする。
;; C ハンドラは DS がカーネルデータセグメントであることを前提に動くので、
;; 復元しないまま呼ぶと即座に #GP を起こす。しかもその #GP ハンドラも
;; DS=0 のまま C を呼ぶため、例外が無限再帰してカーネルスタックを食い潰し、
;; ガードページに当たる。現在は専用 #DF task gate で診断して停止する。
;;
;; 実際 Phase 1 の初回検証でこれを踏んだ (#PF の一次原因が完全に隠れ、
;; 「原因不明のトリプルフォルト」に見えた)。全スタブで必ず復元すること。
;;
;; PUSHAD の後に置けば EAX を潰しても POPAD で戻るので安全。
;; ============================================================
%macro RESTORE_KSEG 0
        mov     ax, GDT_KERNEL_DS
        mov     ds, ax
        mov     es, ax
        mov     fs, ax
        mov     gs, ax
%endmacro
;; ============================================================
;; 文脈の深さ (観測用、TASK_T1_LEDGER §3-5 / R1)。
;;
;; 台帳の操作が割り込み / 例外フレームの上で走った回数を数えるための深さ。
;; **全部の IRQ スタブ** の入口で IRQ_ENTER、iretd で戻る直前に IRQ_LEAVE。
;; **全部の例外の入口** (isr_common・#GP / #PF・V86 分岐) で EXC_ENTER、
;; 復帰する経路 (popad → iretd) で EXC_LEAVE。longjmp で抜ける経路
;; (ring3_abort_check・ring3_fault_kill・v86_exit_to_kernel) は LEAVE を通らず、
;; exec_longjmp が jmpbuf の控えへ戻す (sys/arch/x86/kernel/setjmp.asm)。
;;
;; **ss: で書く**: IRQ7 のスタブは RESTORE_KSEG をしない (DS は割り込まれた
;; 側の値のまま)。SS は V86 / CPL=3 からの入口なら TSS の ss0 = 0x10、CPL=0
;; からなら既存の flat SS 0x10 なので、どちらでも同じ flat 番地を指す。
;; inc / dec はフラグを変えるので、test と jcc の間には置かない。
;;
;; T2a R1: broker も kctx_irq_depth を読む。irq_in_irq はその互換名。
;; ============================================================
#ifdef TICK_PROBE
#include "../../../kern/time/tick_probe_ids.h"
extern bulk_irq
extern tick_probe_begin
extern tick_probe_end
extern tick_probe_soft_if_begin
extern tick_probe_soft_if_end
extern tick_probe_irq_enter
extern tick_probe_irq_leave
;; The temporary PUSHAD preserves live results and the interrupted registers.
;; RESTORE_KSEG + CLD are required even before IRQ_ENTER (V86 null DS).
%macro TP_CALL 2
        pushad
        RESTORE_KSEG
        cld
        push dword %2
        call %1
        add esp, ABI_WORD_BYTES
        popad
%endmacro
%macro TP_ENTER 1
        TP_CALL tick_probe_irq_enter, %1
%endmacro
%macro TP_LEAVE 1
        TP_CALL tick_probe_irq_leave, %1
%endmacro
%macro TP_BEGIN 1
        TP_CALL tick_probe_begin, %1
%endmacro
%macro TP_END 1
        TP_CALL tick_probe_end, %1
%endmacro
#else
%macro TP_ENTER 1
%endmacro
%macro TP_LEAVE 1
%endmacro
%macro TP_BEGIN 1
%endmacro
%macro TP_END 1
%endmacro
#endif
extern kctx_irq_depth
extern kctx_exc_depth

%macro IRQ_ENTER 0
#ifdef TICK_PROBE
        TP_CALL bulk_irq, 1
        TP_CALL tick_probe_soft_if_begin, EFLAGS_IF
#endif
        inc     dword [ss:kctx_irq_depth]
%endmacro
%macro IRQ_LEAVE 0
#ifdef TICK_PROBE
        TP_CALL bulk_irq, 0
        TP_CALL tick_probe_soft_if_end, EFLAGS_IF
#endif
        dec     dword [ss:kctx_irq_depth]
%endmacro
%macro EXC_ENTER 0
        inc     dword [ss:kctx_exc_depth]
%endmacro
%macro EXC_LEAVE 0
        dec     dword [ss:kctx_exc_depth]
%endmacro

;; 外部Cハンドラ (GCC ELFではアンダースコアなし)
extern exception_handler
extern page_fault_handler
extern timer_handler
extern kbd_irq_handler
extern serial_irq_handler
extern tick_clock_step
extern mouse_irq_handler
;; CPL=3 アプリの強制脱出 (CTRL+STOP)。要求があれば longjmp して戻らない
;; (sys/kern/exec/exec.c、票 K2 作業 4)。
extern ring3_abort_check

;; ============================================================
;; V86 実行中なら、この IRQ をゲストにも見せる (割り込み反射)。
;;
;; ハードウェア割り込みはエラーコードを積まないので、PUSHAD 後の
;; EFLAGS は [esp+40] にある ([esp+32]=EIP, +36=CS, +40=EFLAGS)。
;; セッション中の要求を記録し、VM フレームの時だけ配送する。
;;
;; 引数は (frame*, irq 番号) の順。**ベクタ番号ではない。**
;; どのベクタに落とすかはゲストが ICW2 に書いた値で決まるので、
;; C 側が仮想 PIC に問い合わせて決める。マスクの判定も同じ場所。
;; ============================================================
%macro V86_REFLECT 1
        push    dword %1                        ;; IRQ 番号
        lea     eax, [esp + ABI_WORD_BYTES]  ;; frame 先頭 (PUSHAD)
        push    eax
        call    v86_reflect_irq
        add     esp, 2 * ABI_WORD_BYTES
%if %1 == 2 || %1 == 12 || %1 == 13
        ;; VSYNC・音源・マウスの入口でも、保留中の IRQ0 の配送で上限に達しうる。
        ;; IRQ0 と鍵盤の入口はそれぞれ専用の後処理で脱出する。
        test    dword [esp + ISR_IRQ_EFLAGS_OFF], EFLAGS_VM
        jz      %%done
        call    v86_check_exit_request
        test    eax, eax
        jz      %%done
        call    v86_exit_to_kernel
%%done:
%endif
%endmacro

section .text

;; ============================================================
;; CPU例外スタブ: 例外番号をpushしてからCハンドラへ
;; ============================================================

;; マクロ: エラーコードあり例外
%macro ISR_ERR 1
global isr_stub_%1
isr_stub_%1:
        cli
        ;; エラーコードはCPUが自動push済み
        push    %1              ;; 例外番号
        jmp     isr_common
%endmacro


;; マクロ: エラーコードなし例外 — V86 分岐付き
;;
;; V86 中の例外を汎用ハンドラに流してはいけない。EFLAGS.VM を見ずに
;; 「カーネルが EIP=0x120 で落ちた」と表示してしまい、ゲストのフォルトが
;; カーネルのバグに化けて見える (実際 #UD でこれを踏んだ)。
;;
;; エントリ時のスタックは [EIP][CS][EFLAGS] なので VM は [esp+8]。
%macro ISR_NOERR_V86 1
global isr_stub_%1
isr_stub_%1:
        cli
        test    dword [esp + IRET_EFLAGS_OFF], EFLAGS_VM  ;; EFLAGS.VM
        jnz     %%from_v86

        push    0               ;; ダミーエラーコード
        push    %1              ;; 例外番号
        jmp     isr_common

%%from_v86:
        EXC_ENTER               ;; 戻らない (v86_exit_to_kernel が longjmp)
        ;; #GP スタブと同じフレーム形にするため errcode 相当を積む
        push    0
        pushad

        RESTORE_KSEG

        mov     eax, esp
        push    dword %1                ;; 引数2: ベクタ
        push    eax                     ;; 引数1: フレーム先頭 (u32*)
        call    v86_fault_handler
        add     esp, 2 * ABI_WORD_BYTES

        ;; 復帰できる種類の例外ではないのでセッションを畳む (戻らない)
        call    v86_exit_to_kernel
%%hang:
        cli
        hlt
        jmp     %%hang
%endmacro

;; マクロ: エラーコードあり例外 — V86 分岐付き
;;
;; エラーコードは CPU が自動 push 済みなので、エントリ時のスタックは
;; [errcode][EIP][CS][EFLAGS]。VM ビットは [esp+12] にある。
;; V86 側フレーム形は ISR_NOERR_V86 と同じ ([PUSHAD][errcode][EIP]...)。
%macro ISR_ERR_V86 1
global isr_stub_%1
isr_stub_%1:
        cli
        test    dword [esp + ISR_ERROR_EFLAGS_OFF], EFLAGS_VM  ;; EFLAGS.VM
        jnz     %%from_v86

        push    %1              ;; 例外番号
        jmp     isr_common

%%from_v86:
        EXC_ENTER               ;; 戻らない (v86_exit_to_kernel が longjmp)
        pushad

        RESTORE_KSEG

        mov     eax, esp
        push    dword %1                ;; 引数2: ベクタ
        push    eax                     ;; 引数1: フレーム先頭 (u32*)
        call    v86_fault_handler
        add     esp, 2 * ABI_WORD_BYTES

        call    v86_exit_to_kernel
%%hang:
        cli
        hlt
        jmp     %%hang
%endmacro

;; 例外スタブ生成 — ベクタ 0-31 をすべて専用スタブで受ける。
;; 以前は未登録の例外がデフォルトスタブ (EOI なし iretd) に落ちて
;; 無限フォルトループになっていた。
ISR_NOERR_V86 0                ;; #DE ゼロ除算
ISR_NOERR_V86 1                ;; #DB デバッグ (V86シングルステップ用)
ISR_NOERR_V86 2                ;; NMI
ISR_NOERR_V86 3                ;; #BP ブレークポイント
ISR_NOERR_V86 4                ;; #OF オーバーフロー
ISR_NOERR_V86 5                ;; #BR BOUND範囲外
ISR_NOERR_V86 6                ;; #UD 未定義命令
;; #NM alone can resume after emulation. Keep the original segments, including
;; null selectors, instead of IRETD_USER's replacement with USER_DS.
extern nm_handler
global isr_stub_7
isr_stub_7:
        cli
        test    dword [esp + IRET_EFLAGS_OFF], EFLAGS_VM
        jnz     .from_v86
        push    0
        push    7
        EXC_ENTER
        pushad
        push    ds
        push    es
        push    fs
        push    gs
        RESTORE_KSEG
        cld
        push    esp
        call    nm_handler
        add     esp, ABI_WORD_BYTES
        EXC_LEAVE
        pop     gs
        pop     fs
        pop     es
        pop     ds
        popad
        add     esp, ISR_COMMON_SKIP_BYTES
        iretd
.from_v86:
        EXC_ENTER
        push    0
        pushad
        RESTORE_KSEG
        cld
        mov     eax, esp
        push    7
        push    eax
        call    v86_fault_handler
        add     esp, 2 * ABI_WORD_BYTES
        call    v86_exit_to_kernel
.hang:
        cli
        hlt
        jmp     .hang
ISR_ERR   8                    ;; #DF ダブルフォルト
ISR_NOERR_V86 9                ;; コプロセッサセグメントオーバーラン
ISR_ERR_V86   10               ;; #TS 無効TSS
ISR_ERR_V86   11               ;; #NP セグメント不在
ISR_ERR_V86   12               ;; #SS スタックフォルト
;; #GP (13) は V86 分岐が要るので専用スタブ (下記)
;; #PF は専用スタブを使用 (下記 pf_stub)
ISR_NOERR_V86 15               ;; 予約
ISR_NOERR_V86 16               ;; #MF x87 FPUエラー
ISR_ERR_V86   17               ;; #AC アライメントチェック
ISR_NOERR_V86 18               ;; #MC マシンチェック
ISR_NOERR_V86 19               ;; #XM SIMD FPU例外
ISR_NOERR_V86 20               ;; 予約 (20-31)
ISR_NOERR_V86 21
ISR_NOERR_V86 22
ISR_NOERR_V86 23
ISR_NOERR_V86 24
ISR_NOERR_V86 25
ISR_NOERR_V86 26
ISR_NOERR_V86 27
ISR_NOERR_V86 28
ISR_NOERR_V86 29
ISR_NOERR_V86 30
ISR_NOERR_V86 31

;; ============================================================
;; #GP 一般保護例外 (ISR 13) — V86 分岐付き
;;
;; V86 ゲストの IN/OUT・未対応命令はすべてここに落ちる。
;; 通常の #GP と区別するため、CPU が積んだ EFLAGS の VM ビットを見る。
;;
;; CPU自動push後のスタック (ESP低位→高位):
;;   [error_code] [EIP] [CS] [EFLAGS] (V86ならさらに [ESP][SS][ES][DS][FS][GS])
;; ============================================================

global isr_stub_13
isr_stub_13:
        cli
        test    dword [esp + ISR_ERROR_EFLAGS_OFF], EFLAGS_VM  ;; EFLAGS.VM
        jnz     .from_v86

        ;; --- 通常の #GP: 従来どおり例外ハンドラへ ---
        push    13
        jmp     isr_common

.from_v86:
        EXC_ENTER
        pushad

        RESTORE_KSEG

        cld                     ;; C uses the host direction; IRET restores guest DF
        mov     eax, esp
        push    eax                     ;; 引数: フレーム先頭 (u32*)
        call    v86_gp_handler
        add     esp, ABI_WORD_BYTES

        test    eax, eax
        jnz     .v86_exit               ;; 戻らない (longjmp が深さを戻す)

        ;; 0 が返った → V86 に復帰
        EXC_LEAVE
        popad
        add     esp, ISR_ERROR_BYTES  ;; error_code をスキップ
        IRETD_USER

.v86_exit:
        ;; 非0 が返った → セッション終了 (longjmp するので戻らない)
        call    v86_exit_to_kernel
.hang:
        cli
        hlt
        jmp     .hang

;; ============================================================
;; 例外共通ハンドラ
;; pushad後のスタック (低→高):
;;   [PUSHAD(32)] [vector(4)] [error_code(4)] [EIP(4)] [CS(4)] [EFLAGS(4)]
;;
;; exception_handler(u32 error_code, u32 vector, u32 fault_eip, u32 *regs)
;; ============================================================
isr_common:
        EXC_ENTER               ;; 全ベクタ (#DE / #UD / #GP ...) がここを通る
        pushad                  ;; 全汎用レジスタ保存 (32B)
        RESTORE_KSEG            ;; V86 由来だと DS/ES/FS/GS が null
                                ;; ESP = base とする
                                ;; base+0..31: PUSHAD
                                ;; base+32: vector
                                ;; base+36: error_code
                                ;; base+40: fault EIP

        ;; 引数4: regs (PUSHAD配列先頭)
        mov     eax, esp
        push    eax             ;; ESP=base-4

        ;; 引数3: fault_eip
        mov     eax, [esp + ABI_WORD_BYTES + ISR_COMMON_EIP_OFF]  ;; base-4+44 = base+40 ✓
        push    eax             ;; ESP=base-8

        ;; 引数2: vector
        mov     eax, [esp + 2 * ABI_WORD_BYTES + ISR_COMMON_VECTOR_OFF]  ;; base-8+40 = base+32 ✓
        push    eax             ;; ESP=base-12

        ;; 引数1: error_code
        mov     eax, [esp + 3 * ABI_WORD_BYTES + ISR_COMMON_ERROR_OFF]  ;; base-12+48 = base+36 ✓
        push    eax             ;; ESP=base-16

        call    exception_handler   ;; fault kill は longjmp で戻らない
        add     esp, 4 * ABI_WORD_BYTES

        EXC_LEAVE
        popad
        add     esp, ISR_COMMON_SKIP_BYTES  ;; error_code + vector をスキップ
        IRETD_USER

;; ============================================================
;; #PF ページフォルト専用スタブ (ISR 14)
;;
;; CPUが自動pushするエラーコードに加え、
;; CR2 (障害アドレス) をCハンドラに渡す。
;;
;; CPU自動push後のスタック (ESP低位→高位):
;;   [error_code] [EIP] [CS] [EFLAGS]
;;
;; page_fault_handler(u32 error_code, u32 fault_addr, u32 fault_eip, u32 *regs)
;; regs[0]=EDI, [1]=ESI, [2]=EBP, [3]=ESP_orig, [4]=EBX, [5]=EDX, [6]=ECX, [7]=EAX
;; ============================================================
global isr_stub_14
isr_stub_14:
        cli
        EXC_ENTER               ;; 両分岐 (V86 は longjmp、通常は下の EXC_LEAVE)
        ;; V86 ゲストの #PF はカーネルのページフォルトではない。
        ;; 汎用ハンドラに渡すとカーネルのバグとして表示されてしまう。
        test    dword [esp + ISR_ERROR_EFLAGS_OFF], EFLAGS_VM  ;; EFLAGS.VM
        jz      .not_v86

        pushad
        RESTORE_KSEG
        mov     eax, esp
        push    dword 14
        push    eax
        call    v86_fault_handler
        add     esp, 2 * ABI_WORD_BYTES
        call    v86_exit_to_kernel
.v86_hang:
        cli
        hlt
        jmp     .v86_hang

.not_v86:
        pushad                  ;; 全汎用レジスタ保存 (32B)
        RESTORE_KSEG            ;; V86 由来だと DS/ES/FS/GS が null

        ;; PUSHAD配列のポインタ (引数4: regs)
        mov     eax, esp
        push    eax             ;; 引数4: regs (PUSHAD配列先頭)

        ;; フォルト時EIP取得 (PUSHAD=32B + push×1=4B + error_code=4B の上)
        mov     eax, [esp + ABI_WORD_BYTES + ISR_PF_EIP_OFF]  ;; EIP
        push    eax             ;; 引数3: fault_eip

        ;; CR2 (障害アドレス) 取得
        mov     eax, cr2
        push    eax             ;; 引数2: fault_addr (CR2)

        ;; エラーコード取得 (PUSHAD=32B + push×3=12B の上)
        mov     eax, [esp + 3 * ABI_WORD_BYTES + ISR_PF_ERROR_OFF]  ;; error_code
        push    eax             ;; 引数1: error_code

        call    page_fault_handler
        add     esp, 4 * ABI_WORD_BYTES

        EXC_LEAVE
        popad
        add     esp, ISR_ERROR_BYTES  ;; error_code をスキップ
        IRETD_USER

;; ============================================================
;; デフォルトハンドラ (ベクタ 0x30 以降の未使用ソフトウェア割り込み用)
;;
;; 例外 (0-31) とハード IRQ (0x20-0x2F) はすべて専用スタブを持つので、
;; ここに落ちるのはカーネル内の明示的な INT n だけ。何もせず復帰する。
;; ============================================================
global isr_stub_default
isr_stub_default:
        EXC_ENTER
        EXC_LEAVE
        IRETD_USER

;; ============================================================
;; 動的 IRQ の共通スタブ (票 TASK_HAL_WIRING §1-1)
;;
;; 以前はここが IRQ_UNEXP (EOI + 診断だけ) だった。PCI の装置は BIOS が
;; IRQ を割り当て、複数の装置が 1 本を共有し得るので、「起動時に読んだ番号で
;; ハンドラを結ぶ口」が要る。C 側 irq_dispatch() が表の全登録者を 2 巡ぶん
;; 呼び、**EOI は irq_finish() の 1 経路だけ**で送る (誰も受けなくても送る —
;; 送らないと PIC の ISR ビットが立ったままになり、同順位以下が永久ブロック
;; される。実際 IRQ9 で起きた)。
;;
;; **V86 ゲストへは反射しない** (V86_REFLECT を置かない)。動的登録の IRQ は
;; ホスト (OS32) 所有の装置で、ゲストのものではない。V86 フレームからの復帰は
;; IRETD_USER が面倒を見る。
;;
;; cld: 割り込みの入口は DF を自動で消さない。V86 ゲストが STD の直後に
;; 割り込まれると、C 側から呼ばれる kstrcmp (lodsb) が逆向きに走る (往復 3 B3)。
;; ============================================================
extern irq_dispatch

%macro IRQ_COMMON 1
global irq_stub_common_%1
irq_stub_common_%1:
        TP_ENTER %1
        IRQ_ENTER
        pushad
        RESTORE_KSEG
        cld
        push    dword %1                ;; IRQ 番号 (ベクタではない)
        call    irq_dispatch
        add     esp, ABI_WORD_BYTES
        TP_LEAVE %1
        IRQ_LEAVE
        popad
        IRETD_USER
%endmacro

IRQ_COMMON 3                    ;; INT 0x23
IRQ_COMMON 5                    ;; INT 0x25
IRQ_COMMON 6                    ;; INT 0x26
IRQ_COMMON 8                    ;; INT 0x28
IRQ_COMMON 9                    ;; INT 0x29
IRQ_COMMON 10                   ;; INT 0x2A
IRQ_COMMON 11                   ;; INT 0x2B (FDC、V86 反射なし)
IRQ_COMMON 14                   ;; INT 0x2E
IRQ_COMMON 15                   ;; INT 0x2F

;; ============================================================
;; IRQ0: タイマ割り込み (INT 0x20)
;; ============================================================
global irq_stub_0
irq_stub_0:
        TP_ENTER 0
        IRQ_ENTER
        pushad
        RESTORE_KSEG
        cld                     ;; 割り込みの入口は DF を消さない (往復 3 B3)

        call    tick_clock_step
        test    eax, 1          ;; TICK_STEP_JIFFY
        jz      .phys_only

        ;; Cハンドラを呼び出し
        TP_BEGIN TP_TIMER
        call    timer_handler
        TP_END TP_TIMER

        ;; マスタPICにEOI送出 (PC-98: ポート 0x00)
        TP_BEGIN TP_EOI
        mov     al, OCW2_EOI
        out     PIC1_CMD, al
        TP_END TP_EOI

        TP_BEGIN TP_REFLECT
        V86_REFLECT 0           ;; IRQ0 (タイマ)。既定では INT 08h に落ちる

        TP_END TP_REFLECT
        TP_BEGIN TP_TIMEOUT

        ;; V86 セッションが長すぎたら畳む。暴走したゲストを無限に
        ;; 走らせないための保険。EOI も反射も済ませた後に判定する。
        test    dword [esp + ISR_IRQ_EFLAGS_OFF], EFLAGS_VM  ;; EFLAGS.VM
        jz      .no_timeout
        call    v86_tick_and_check_timeout
        test    eax, eax
        jz      .no_timeout
        TP_END TP_TIMEOUT
        TP_LEAVE 0
        call    v86_exit_to_kernel              ;; longjmp するので戻らない
.no_timeout:
        TP_END TP_TIMEOUT
        jmp     .done
.phys_only:
        TP_BEGIN TP_EOI
        mov     al, OCW2_EOI
        out     PIC1_CMD, al
        TP_END TP_EOI
        test    dword [esp + ISR_IRQ_EFLAGS_OFF], EFLAGS_VM
        jz      .done
        push    esp
        call    v86_refill_timer_irq
        add     esp, ABI_WORD_BYTES
        test    eax, eax
        jz      .done
        TP_LEAVE 0
        call    v86_exit_to_kernel
.done:
        IRQ_LEAVE
        TP_LEAVE 0
        popad
        IRETD_USER

;; ============================================================
;; IRQ1: キーボード割り込み (INT 0x21)
;; ============================================================
global irq_stub_1
irq_stub_1:
        TP_ENTER 1
        IRQ_ENTER
        pushad
        RESTORE_KSEG
        cld                     ;; 同上 (C 呼び出しの前に DF=0)

        ;; Cハンドラを呼び出し。V86 セッション中はここでスキャンコードが
        ;; ゲスト用 FIFO に積まれ、OS32 のリングバッファには入らない。
        ;; 戻り値 (eax) = 反射してよいか。0041h から実データを読んだときだけ
        ;; 非 0 — 空 IRQ (RxRDY=0) やエラー (PE/FE) で反射すると、ゲストが
        ;; 空の仮想 FIFO から偽の打鍵を読む (docs/POLICY_DEBUG.md#4-57-キーボード-8251-の信号線)。
        ;; ebx に移すのは EOI の `out` が al を使うから。ebx は pushad が
        ;; 退避済みで、V86_REFLECT が呼ぶ C (v86_reflect_irq) も保存する。
        call    kbd_irq_handler
        mov     ebx, eax

        ;; マスタPICにEOI送出 (PC-98: ポート 0x00)
        mov     al, OCW2_EOI
        out     PIC1_CMD, al

        test    ebx, ebx
        jz      .no_reflect
        V86_REFLECT 1           ;; IRQ1 (キーボード)。既定では INT 09h に落ちる
.no_reflect:

        ;; 脱出ホットキー (CTRL+GRPH+DEL) が押されていたら畳む。
        ;; EOI と反射を済ませてから判定するのはタイマ側と同じ理由。
        test    dword [esp + ISR_IRQ_EFLAGS_OFF], EFLAGS_VM  ;; EFLAGS.VM
        jz      .no_exit
        call    v86_check_exit_request
        test    eax, eax
        jz      .no_exit
        call    v86_exit_to_kernel              ;; longjmp するので戻らない
.no_exit:

        ;; CPL=3 アプリの強制脱出 (CTRL+STOP、契約 T6 / 票 K2 作業 4)。
        ;; kbd_irq_handler が要求を立て、ここで畳む。**割り込まれた文脈が
        ;; CPL=3 (= アプリのコードそのもの) のときだけ**: カーネル内 (KAPI の
        ;; wrap 実行中など) で longjmp するとカーネル状態が中途半端になるので、
        ;; その場合は要求を残し ring3_syscall_dispatch の入口で畳む。
        ;; EOI と V86 反射を済ませてから判定するのは V86 の脱出と同じ理由。
        ;; フレーム: pushad(32B) の上に [esp+32]=EIP [esp+36]=CS [esp+40]=EFLAGS
        test    dword [esp + ISR_IRQ_EFLAGS_OFF], EFLAGS_VM  ;; EFLAGS.VM (V86 は対象外)
        jnz     .no_abort
        test    dword [esp + ISR_IRQ_CS_OFF], X86_SEL_RPL_MASK  ;; CS.RPL == 3 (CPL=3 を割り込んだ)?
        jz      .no_abort
        call    ring3_abort_check               ;; 要求があれば longjmp (戻らない)
.no_abort:

        IRQ_LEAVE
        popad
        IRETD_USER

;; ============================================================
;; IRQ4: RS-232C 割り込み (INT 0x24)
;; ============================================================
global irq_stub_4
irq_stub_4:
        IRQ_ENTER
        pushad
        RESTORE_KSEG
        cld

        ;; Cハンドラを呼び出し
        call    serial_irq_handler

        ;; マスタPICにEOI送出 (PC-98: ポート 0x00)
        mov     al, OCW2_EOI
        out     PIC1_CMD, al

        ;; IRQ1 と同じ安全点。カーネル文脈では syscall に要求を残す。
        test    dword [esp + ISR_IRQ_EFLAGS_OFF], EFLAGS_VM
        jnz     .no_abort
        mov     eax, [esp + ISR_IRQ_CS_OFF]
        and     eax, X86_SEL_RPL_MASK
        cmp     eax, X86_SEL_RPL_MASK
        jne     .no_abort
        call    ring3_abort_check
.no_abort:
        IRQ_LEAVE
        popad
        IRETD_USER

;; ============================================================
;; IRQ7: スプリアス対策 (INT 0x27)
;; PC-98ではIR7がスレーブカスケードだが、スプリアスは起こりうる
;; ============================================================
global irq_stub_7
irq_stub_7:
        IRQ_ENTER
        push    eax
        ;; ISR読み出しでスプリアスか確認
        mov     al, OCW3_ISR  ;; OCW3: ISR読み出し指定
        out     PIC1_CMD, al
        in      al, PIC1_CMD
        mov     ah, al          ;; ISR 値を退避
        ;; OCW3 を IRR 読み出しに戻す (pic_init が設定した既定モード)。
        ;; 戻さないと以後の PIC1_CMD リードが全部 ISR を返してしまう。
        mov     al, OCW3_IRR  ;; OCW3: IRR読み出し指定
        out     PIC1_CMD, al
        test    ah, PIC_LAST_ISR_BIT  ;; IR7がセットされているか
        jnz     .real            ;; 本物の割り込みなら処理

        ;; スプリアス → EOIを送らずに無視
        IRQ_LEAVE
        pop     eax
        IRETD_USER

.real:
        ;; 本物のIR7割り込み (スレーブカスケード等)
        mov     al, OCW2_EOI
        out     PIC1_CMD, al
        IRQ_LEAVE
        pop     eax
        IRETD_USER

;; ============================================================
;; IRQ12: サウンドボード (INT 0x2C) — スレーブPIC IR4
;;
;; OS32 自身はサウンドボードの割り込みを使っていない。このスタブは
;; V86 ゲストのために存在する。
;;
;; Phase 0 の実測で、Ys が差し替えている割り込みは IRQ12 (ゲストの
;; INT 14h) ただ 1 本で、FM の演奏はこれだけに依存していることが
;; 確定している。前回の実装は IRQ0/1/2 しか注入しておらず、ゲストが
;; 使う唯一の IRQ を落としていた — それが「音源は検出できるのに
;; 曲が鳴らない」の正体だった。
;; (docs/archive/v21/v86v2/03_ys_profile.md §4)
;; ============================================================
;; ============================================================
;; IRQ2: VSYNC (INT 0x22)
;;
;; OS32 自身は VSYNC 割り込みを使わない。ここに居るのは
;; **ゲストに渡すためだけ**で、セッション中しか有効にしない
;; (v86_run が irq_enable/irq_disable する)。
;;
;; Ys はフィールドに入ると PIC の IRQ2 を開け (実測: master IMR が
;; 0x7D → 0x79)、VSYNC ハンドラでフレームカウンタを減らす。
;; ゲーム本体は 0160:0866 でそのカウンタが 0 になるのを待つので、
;; これが届かないと**画面が止まったまま二度と進まない**。
;; ============================================================
global irq_stub_2
irq_stub_2:
        IRQ_ENTER
        pushad
        RESTORE_KSEG
        cld                     ;; V86_REFLECT も C (v86_reflect_irq) を呼ぶ

        ;; マスタPICにEOI送出 (PC-98: ポート 0x00)
        mov     al, OCW2_EOI
        out     PIC1_CMD, al

        V86_REFLECT 2           ;; IRQ2 (VSYNC)。既定では INT 0Ah に落ちる

        IRQ_LEAVE
        popad
        IRETD_USER

extern irq_dyn_index
global irq_stub_12
irq_stub_12:
        IRQ_ENTER
        pushad
        RESTORE_KSEG
        cld                     ;; 同上
        push    dword 12
        call    irq_dyn_index
        test    eax, eax
        js      .legacy_sound
        call    irq_dispatch
        add     esp, ABI_WORD_BYTES
        jmp     .done_sound
.legacy_sound:
        add     esp, ABI_WORD_BYTES

        ;; スレーブPICにEOI送出 → マスタPICにもEOI送出 (カスケード)
        mov     al, OCW2_EOI
        out     PIC2_CMD, al
        out     PIC1_CMD, al

        V86_REFLECT 12          ;; IRQ12 (サウンド)。既定では INT 14h に落ちる
.done_sound:

        IRQ_LEAVE
        popad
        IRETD_USER

;; ============================================================
;; IRQ13: マウス割り込み (INT 0x2D) — スレーブPIC IR5
;; ============================================================
global irq_stub_13
irq_stub_13:
        IRQ_ENTER
        pushad
        RESTORE_KSEG
        cld

        ;; Cハンドラを呼び出し
        call    mouse_irq_handler

        ;; スレーブPICにEOI送出 (PC-98: ポート 0x08)
        mov     al, OCW2_EOI
        out     PIC2_CMD, al
        ;; マスタPICにもEOI送出 (カスケード)
        out     PIC1_CMD, al

        V86_REFLECT 13

        IRQ_LEAVE
        popad
        IRETD_USER

;; ============================================================
;; LAN (LGY-98 / NE2000) の IRQ 入口は **共通スタブに移した**
;; (票 TASK_HAL_WIRING §1-1)。sys/dev/net/ne2000/lgy98.c が
;;   irq_register(irq, ne2k_irq_shared, NULL, IRQ_F_SHARED)
;; で結ぶので、専用の irq_stub_nic_3/5/6 も idt_register_irq() も要らない。
;; EOI は irq_finish() が 1 回だけ送る。
;; ============================================================

;; #DF task switch has already loaded flat segments, IF=0 and a fresh ESP.
;; CPU pushed the zero error code. No IRET: old task state is not resumable.
section .text
global double_fault_entry
extern double_fault_halt
double_fault_entry:
        cli
        cld
        mov     eax, cr2
        and     esp, -16
        sub     esp, 12
        push    eax
        call    double_fault_halt
.df_stop:
        cli
        hlt
        jmp     .df_stop

;; Test-only callers are compiled out of the normal image. The push really
;; touches the NP guard; #PF delivery must fail on that same stack -> #DF.
global double_fault_touch_guard
double_fault_touch_guard:
        cli
        mov     eax, [esp + 4]
        mov     esp, eax
        push    dword 0
        ud2
        jmp     .df_stop_guard
.df_stop_guard:
        cli
        hlt
        jmp     .df_stop_guard
