#include "sys/dev/usb/usb_shell.h"
#include "sys/dev/usb/usb_parts.h"
#include "usb_probe.h"
#include "sys/dev/pci/pci.h"
#include "memory_boot.h"
#include "kprintf.h"

int pc98_usb_load(void)
{
    int rc = usb_load();
    if (!rc) usb_shell_start();
    return rc;
}

void pc98_usb_boot(void)
{
    if (!memory_boot_dma_available()) {
        kprintf(KLOG_ATTR, "[BOOT] usb module skipped: DMA unavailable\n");
        return;
    }
    struct pci_dev dev;
    for (u32 i = 0; !pci_get(i, &dev); i++) {
        if (pc98_usb_is_ohci(&dev)) {
            pc98_usb_load();
            return;
        }
    }
    kprintf(KLOG_ATTR, "[usb] no OHCI candidate\n");
}
