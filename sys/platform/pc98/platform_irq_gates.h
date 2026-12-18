#ifndef OS32_PLATFORM_IRQ_GATES_H
#define OS32_PLATFORM_IRQ_GATES_H

#include "platform_pic.h"

/* 動的 IRQ は共通スタブから irq_dispatch() で登録者を呼ぶ。
 * 登録が 0 件でも irq_finish() が EOI を送る。 */
#define PLATFORM_IRQ_GATES(APPLY) \
    APPLY(0, irq_stub_0) /* タイマ */ \
    APPLY(1, irq_stub_1) /* キーボード */ \
    APPLY(4, irq_stub_4) /* RS-232C */ \
    APPLY(7, irq_stub_7) /* スプリアス対策 */ \
    APPLY(2, irq_stub_2) /* VSYNC (V86 ゲスト専用) */ \
    APPLY(12, irq_stub_12) /* サウンド (V86 ゲスト用) */ \
    APPLY(13, irq_stub_13) /* マウス */ \
    APPLY(3, irq_stub_common_3) \
    APPLY(5, irq_stub_common_5) \
    APPLY(6, irq_stub_common_6) \
    APPLY(8, irq_stub_common_8) \
    APPLY(9, irq_stub_common_9) \
    APPLY(10, irq_stub_common_10) \
    APPLY(11, irq_stub_common_11) /* FDC */ \
    APPLY(14, irq_stub_common_14) \
    APPLY(15, irq_stub_common_15)

#endif
