/* ======================================================================== */
/*  IDT.C — IDT構築                                  */
/*                                                                          */
/*  出典: FreeBSD sys/x86/isa/atpic.c, PC9800Bible                         */
/* ======================================================================== */

#include "idt.h"
#include "gdt.h"
#include "io.h"
#include "platform_irq_gates.h"

/* ======================================================================== */
/*  IDT テーブル (256エントリ, 各8バイト = 2048バイト)                      */
/* ======================================================================== */
static struct idt_entry idt[IDT_ENTRIES];
static struct idt_ptr   idtp;


/* ======================================================================== */
/*  外部ASMスタブ (isr_stub.asm で定義)                                     */
/* ======================================================================== */

/* CPU例外ハンドラ (0-31) — 全ベクタに専用スタブを用意する */
extern void isr_stub_0(void);     /* #DE ゼロ除算 */
extern void isr_stub_1(void);     /* #DB デバッグ (V86シングルステップ) */
extern void isr_stub_2(void);     /* NMI */
extern void isr_stub_3(void);     /* #BP ブレークポイント */
extern void isr_stub_4(void);     /* #OF オーバーフロー */
extern void isr_stub_5(void);     /* #BR BOUND範囲外 */
extern void isr_stub_6(void);     /* #UD 未定義命令 */
extern void isr_stub_7(void);     /* #NM コプロセッサ不在 */
extern void isr_stub_8(void);     /* #DF ダブルフォルト */
extern void isr_stub_9(void);     /* コプロセッサセグメントオーバーラン */
extern void isr_stub_10(void);    /* #TS 無効TSS */
extern void isr_stub_11(void);    /* #NP セグメント不在 */
extern void isr_stub_12(void);    /* #SS スタックフォルト */
extern void isr_stub_13(void);    /* #GP 一般保護例外 */
extern void isr_stub_14(void);    /* #PF ページフォルト */
extern void isr_stub_15(void);    /* 予約 */
extern void isr_stub_16(void);    /* #MF x87 FPUエラー */
extern void isr_stub_17(void);    /* #AC アライメントチェック */
extern void isr_stub_18(void);    /* #MC マシンチェック */
extern void isr_stub_19(void);    /* #XM SIMD FPU例外 */
extern void isr_stub_20(void);    /* 予約 (20-31) */
extern void isr_stub_21(void);
extern void isr_stub_22(void);
extern void isr_stub_23(void);
extern void isr_stub_24(void);
extern void isr_stub_25(void);
extern void isr_stub_26(void);
extern void isr_stub_27(void);
extern void isr_stub_28(void);
extern void isr_stub_29(void);
extern void isr_stub_30(void);
extern void isr_stub_31(void);

#define DECLARE_GATE(n, stub) extern void stub(void);
PLATFORM_IRQ_GATES(DECLARE_GATE)
#undef DECLARE_GATE

/* デフォルトハンドラ (ベクタ 0x30 以降のみ) */
extern void isr_stub_default(void);

/* リング3 システムコール入口 (sys/arch/x86/kernel/ring3_entry.asm, v2 M1/M2)。
 * ベクタ 0x80, ゲート DPL=3 で CPL=3 から呼べる。M1 では sys_exit のみ。 */
extern void int80_stub(void);

/* ======================================================================== */
/*  idt_set_gate — IDTエントリを設定                                        */
/* ======================================================================== */
static void idt_set_gate(int num, void (*handler)(void), u8 type_attr)
{
    u32 addr = (u32)handler;
    idt[num].offset_low  = (u16)(addr & U16_MAX);
    idt[num].selector    = KERNEL_CS;
    idt[num].zero        = 0;
    idt[num].type_attr   = type_attr;
    idt[num].offset_high = (u16)((addr >> 16) & U16_MAX);
}

/* ======================================================================== */
/*  idt_init — IDTを構築してLIDTでロード                                    */
/* ======================================================================== */
void idt_init(void)
{
    int i;

    /* 全エントリをデフォルトハンドラで埋める */
    for (i = 0; i < IDT_ENTRIES; i++) {
        idt_set_gate(i, isr_stub_default, IDT_ATTR_INT_GATE32);
    }

    /* CPU例外ハンドラ — 0-31 全ベクタを専用スタブで受ける */
    {
        static void (*const exc_stubs[EXC_VECTOR_COUNT])(void) = {
            isr_stub_0,  isr_stub_1,  isr_stub_2,  isr_stub_3,
            isr_stub_4,  isr_stub_5,  isr_stub_6,  isr_stub_7,
            isr_stub_8,  isr_stub_9,  isr_stub_10, isr_stub_11,
            isr_stub_12, isr_stub_13, isr_stub_14, isr_stub_15,
            isr_stub_16, isr_stub_17, isr_stub_18, isr_stub_19,
            isr_stub_20, isr_stub_21, isr_stub_22, isr_stub_23,
            isr_stub_24, isr_stub_25, isr_stub_26, isr_stub_27,
            isr_stub_28, isr_stub_29, isr_stub_30, isr_stub_31
        };
        for (i = 0; i < EXC_VECTOR_COUNT; i++) {
            idt_set_gate(i, exc_stubs[i], IDT_ATTR_INT_GATE32);
        }
    }

    /* #DF must not push a frame on the faulting stack. Intel SDM Vol.3A
     * 6.15 (#DF), 8.2.5/8.3: IDT task gate, dedicated available 32-bit TSS. */
    idt[EXC_DOUBLE_FAULT].offset_low = idt[EXC_DOUBLE_FAULT].offset_high = 0;
    idt[EXC_DOUBLE_FAULT].selector = GDT_DF_TSS_SEL;
    idt[EXC_DOUBLE_FAULT].type_attr = IDT_ATTR_TASK_GATE;

    /* IRQハンドラ (PIC再マッピング後) */
#define SET_GATE(n, stub) idt_set_gate(IRQ_TO_INT(n), stub, IDT_ATTR_INT_GATE32);
    PLATFORM_IRQ_GATES(SET_GATE)
#undef SET_GATE

    /* リング3 システムコール (int 0x80): ゲート DPL=3 で CPL=3 から呼べる。
     * 他の例外/IRQ ゲートは DPL=0 のまま (ユーザから直接呼べない, C4)。 */
    idt_set_gate(RING3_SYSCALL_VECTOR, int80_stub, IDT_ATTR_INT_GATE32_DPL3);

    /* IDTRをロード */
    idtp.limit = sizeof(idt) - 1;
    idtp.base  = (u32)&idt;
    _lidt(&idtp);
}

/* ======================================================================== */
/*  idt_register_irq — ハード IRQ のスタブを差し替える (ドライバの起動時登録)  */
/*  呼び出し側はデバイス初期化後に irq_enable() すること。                     */
/* ======================================================================== */
void idt_register_irq(unsigned int irq, void (*stub)(void))
{
    if (irq >= IRQ_LINE_MAX || !stub) return;
    idt_set_gate(IRQ_TO_INT(irq), stub, IDT_ATTR_INT_GATE32);
}
