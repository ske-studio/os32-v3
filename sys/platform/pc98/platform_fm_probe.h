/* Caller holds IF=0 across the ownership query and the active probe. */
#ifndef PLATFORM_FM_PROBE_H
#define PLATFORM_FM_PROBE_H
#include "irq.h"

extern int platform_fm_native, platform_fm_guest;
int platform_fm_irq12_claim(irq_handler_fn handler);
void platform_fm_irq12_ready(void);
void platform_fm_irq12_drop(irq_handler_fn handler);
int platform_fm_irq12_held(void);
void platform_fm_block_irq12(void);
void platform_fm_release_irq12(void);
int platform_fm_irq12_released(void);

/* PC-98 sound IRQ selectors INT0, INT4, INT5, INT6. */
static inline int platform_fm_probe_busy(void)
{
    static const unsigned lines[] = {3, 10, 12, 13};
    for (unsigned i = 0; i < sizeof(lines) / sizeof(lines[0]); ++i) {
        int index = irq_dyn_index(lines[i]);
        if (index >= 0 && (irq_lines[index].count || irq_lines[index].quarantined))
            return 1;
    }
    return 0;
}

#endif
