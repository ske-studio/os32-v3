#include "kboot_info.h"
#include "kernel_boot.h"

u8 pm_irq_pci(int host, u32 bus, u32 dev, u32 fn)
{
    const struct pm_irq_boot *irq = &ppc_boot_info()->irq;
    u32 bdf = (bus << 16) | (dev << 11) | (fn << 8);
    for (unsigned i = 0; i < irq->count; i++)
        if (irq->row[i].host == host && irq->row[i].bdf == bdf)
            return irq->row[i].source;
    return 0xff;
}
