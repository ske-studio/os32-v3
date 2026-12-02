/* ======================================================================== */
/*  MOUSE_BUS.C — バスマウスドライバ (IRQ13 + 8255 PPI)                     */
/*                                                                          */
/*  PC-9801標準バスマウスインターフェースを制御する。                        */
/*  IRQ13 (スレーブPIC IR5, INT 0x2D) でカウンタを定期的にラッチし、         */
/*  相対移動量を累積する。                                                  */
/*                                                                          */
/*  出典: PC9800Bible §2-11, UNDOCUMENTED io_mouse.md,                      */
/*        NP21/W io/mouseif.c                                               */
/* ======================================================================== */

#include "mouse.h"
#include "pc98.h"
#include "io.h"

#define MOUSE_COUNTER_NIBBLE_MASK 0x0F
#define MOUSE_COUNTER_NIBBLE_SHIFT 4

/* ====================================================================== */
/*  8255 ポートC 制御ビット                                                */
/* ====================================================================== */
/* bit7: HC    — 0->1でラッチ＆カウンタクリア                               */
/* bit6: SXY   — 0=X軸, 1=Y軸                                              */
/* bit5: SHL   — 0=下位4bit, 1=上位4bit                                     */
/* bit4: -INT  — 0=割り込み許可, 1=割り込み禁止                             */
#define PORTC_HC    0x80

/* ====================================================================== */
/*  mouse_read_buttons — ポートAからボタン状態を読取                        */
/*                                                                          */
/*  PC9800Bible §2-11 / UNDOCUMENTED:                                       */
/*    D7=LEFT(0=押下), D6=MIDDLE(0=押下), D5=RIGHT(0=押下)                  */
/*  → ビット反転して MOUSE_BTN_xxx マスクに変換                            */
/* ====================================================================== */
u8 mouse_read_buttons(void)
{
    u8 raw;
    u8 btn = 0;
    raw = (u8)inp(MOUSE_DATA);
    /* ボタンは負論理 (0=押下) → 反転してマスク */
    if (!(raw & MOUSE_LEFT))   btn |= MOUSE_BTN_LEFT;
    if (!(raw & MOUSE_RIGHT))  btn |= MOUSE_BTN_RIGHT;
    if (!(raw & MOUSE_MIDDLE)) btn |= MOUSE_BTN_MIDDLE;
    return btn;
}

/* ====================================================================== */
/*  bus_mouse_read — カウンタをラッチして相対の移動量とボタンを読む        */
/*                                                                          */
/*  HC を 0→1 にしてラッチ＆クリアし、4nibble で 8bit 符号付きの差分を得る  */
/*  (UNDOCUMENTED io_mouse.md の手順)。intr は -INT (bit4) の値で、0 なら   */
/*  IRQ13 を許可のまま、BUS_MOUSE_INT_OFF なら禁止のまま読む。戻り値はボタンの生値。*/
/* ====================================================================== */
u8 bus_mouse_read(u8 intr, i8 *dx, i8 *dy)
{
    u8 nibble[4];
    u8 raw = 0;

    outp(MOUSE_CTRL, intr);
    for (unsigned i = 0; i < 4; i++) {
        /* SXY:SHL = X 下位、X 上位、Y 下位、Y 上位の順 */
        outp(MOUSE_CTRL, PORTC_HC | (i << 5) | intr);
        raw = (u8)inp(MOUSE_DATA);
        nibble[i] = raw & MOUSE_COUNTER_NIBBLE_MASK;
    }
    *dx = (i8)((nibble[1] << MOUSE_COUNTER_NIBBLE_SHIFT) | nibble[0]);
    *dy = (i8)((nibble[3] << MOUSE_COUNTER_NIBBLE_SHIFT) | nibble[2]);
    return raw & (MOUSE_LEFT | MOUSE_MIDDLE | MOUSE_RIGHT);
}

/* ====================================================================== */
/*  mouse_irq_handler — IRQ13 割り込みハンドラ                              */
/*                                                                          */
/*  isr_stub.asm の irq_stub_13 から呼ばれる。共通状態へ一度だけ採取。      */
/* ====================================================================== */
void mouse_irq_handler(void)
{
    i8 dx, dy;
    u8 raw = bus_mouse_read(0, &dx, &dy);
    mouse_hal_capture(dx, dy, raw);
}

/* ====================================================================== */
/*  bus_mouse_init — バスマウス初期化                                       */
/*                                                                          */
/*  8255をモード0入力に設定し、IRQ13を有効化する。                          */
/* ====================================================================== */
int bus_mouse_init(void)
{
    mouse_hal_init();

    /* 8255 モード設定: モード0, PortA入力, PortB入力, PortCH出力, PortCL入力 */
    outp(MOUSE_MODE, MOUSE_8255_MODE_INPUT);

    /* 割り込み周期: 120Hz (T1:T0 = 00) — UNDOCUMENTED: リセット時初期値 */
    outp(MOUSE_INTERVAL, 0x00);

    /* 割り込み許可 (PortC bit4 = 0) */
    outp(MOUSE_CTRL, 0x00);  /* HC=0, SXY=0, SHL=0, INT=0(許可) */

    /* IRQ13のPIC有効化は呼び出し元 (mouse.c) で行う */

    return 1;
}
