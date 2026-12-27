#include "platform_boot.h"
#include "idt.h"
#include "pc98.h"
#include "irq.h"

void platform_boot_irq_controller(void)
{
    pic_init();
    irq_enable(ICU_SLAVEID);
}
