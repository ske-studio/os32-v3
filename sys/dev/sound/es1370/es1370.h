#pragma once
#include "sys/hal/sound/snd2_int.h"

#define ES_FRAMES 4096U
struct es1370_context {
    u32 io, irq;          /* io = inpd・outpd に渡す番地 (PC-98 は BAR0 のポート、PowerMac は窓の仮想番地) */
    u8 *ring;
    u32 ring_bus;       /* 4096 フレーム = 16 KiB と、装置に渡す番地 */
    int (*isr)(unsigned int irq, void *arg);   /* 部品が es_irq を入れる。機種の側が irq_register に渡す */
    u32 dev, period, ctrl, sic;   /* dev は機種の側が登録の後に入れる。ctrl・sic は 00h・20h の控え */
};
const SndBackend *es1370_module_init(struct es1370_context *c);   /* 失敗は 0 */
