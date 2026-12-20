/* PC98 fixed stubs and dynamic registration order. */
#include "platform_irq.h"
#include "irq_math.h"
#include "pc98.h"
#include "platform_fm_probe.h"
#include "platform_pic.h"
#include "io.h"

int platform_fm_native, platform_fm_guest;
static int pcm86_line, hold_mask, saved_mask;

static const unsigned dynamic_lines[PLATFORM_IRQ_DYNAMIC_COUNT] = {
    3, 5, 6, 8, 9, 10, 11, 14, 15, 12
};
static const struct irq_topology topology = {
    PLATFORM_IRQ_LINES, PLATFORM_IRQ_DYNAMIC_COUNT, dynamic_lines
};
/* Append IRQ12 so entries installed before the probe keep their indices. */
static const struct irq_topology legacy_topology = {
    PLATFORM_IRQ_LINES, PLATFORM_IRQ_DYNAMIC_COUNT - 1, dynamic_lines
};
const struct irq_topology *platform_irq_topology(void)
{
    return (pcm86_line || platform_fm_irq12_released()) ? &topology : &legacy_topology;
}
int platform_irq_reserved(unsigned line)
{
    return irq_dyn_index_in(platform_irq_topology(), line) < 0;
}

/* IF clear. Registration normally unmasks immediately. Defer that
 * until both devices have been prepared, without changing absent. */
int platform_fm_irq12_held(void) { return hold_mask; }

static void restore_line(void)
{
    pcm86_line = hold_mask = 0;
    if (!saved_mask) platform_irq_unmask(12);
}

int platform_fm_irq12_claim(irq_handler_fn handler)
{
    int i = irq_dyn_index_in(&topology, 12);
    if (irq_lines[i].count || irq_lines[i].quarantined) return 0;
    saved_mask = inp(PIC2_DATA) & 0x10;
    platform_irq_mask(12);
    pcm86_line = hold_mask = 1;
    if (!irq_register(12, handler, 0, 0)) return 1;
    restore_line();
    return 0;
}

void platform_fm_irq12_ready(void)
{
    hold_mask = 0;
    platform_irq_unmask(12);
}

void platform_fm_irq12_drop(irq_handler_fn handler)
{
    platform_irq_mask(12);
    irq_unregister(12, handler, 0);
    restore_line();
}

int irq_eoi_plan(unsigned int irq, int slave_isr_bit7)
{
    if (irq >= (unsigned int)IRQ_LINE_MAX) return IRQ_EOI_NONE;

    if (irq == PIC_SLAVE_LAST_IRQ) {
        /* スレーブ側スプリアス: ISR の IR7 が立っていなければスレーブへは
         * 送らない (カスケード分のマスタだけ)。**handled とは無関係** —
         * 受け手が居たかどうかでスプリアスかどうかは決まらない。 */
        return slave_isr_bit7 ? IRQ_EOI_SLAVE_MASTER : IRQ_EOI_MASTER;
    }
    return (irq >= PIC_IRQS) ? IRQ_EOI_SLAVE_MASTER : IRQ_EOI_MASTER;
}
