/* OpenHCI 1.0a §5.1, FreeBSD (BSD-2) controller/ohci.c:183-214. */
#include "usb_shell.h"
#include "ohci_priv.h"
#include "pci_decode_contract.h"

int ohci_takeover(struct usb_hc *hc)
{
    volatile u8 *r = hc->regs;
    if (usbp_cfg_cmd(&hc->pci, PCI_CMD_MEM_ENABLE, 0)) return -1;
    u32 ctl = mmio_rd32_le(r + OHCI_CONTROL);
    hc->firmware = ohci_firmware_read(r, ctl);
    if (ctl & OHCI_CTL_IR) {
        mmio_wr32_le(r + OHCI_COMMAND_STATUS, OHCI_CMD_OCR);
        for (u32 i = 0; i < 100; i++) {
            usbp_udelay(1000);
            if (!(mmio_rd32_le(r + OHCI_CONTROL) & OHCI_CTL_IR)) break;
        }
        /* FreeBSD controller/ohci.c:ohci_controller_init */
        if (mmio_rd32_le(r + OHCI_CONTROL) & OHCI_CTL_IR)
            usbp_log("[usb] %u:%u.%u warning: IR remains after OCR, forcing reset",
                     hc->pci.bus, hc->pci.dev, hc->pci.fn);
    }
    mmio_wr32_le(r + OHCI_INTERRUPT_DISABLE, OHCI_INTR_ALL);
    /* NetBSD dev/usb/ohci.c:ohci_init preserves firmware RWC. */
    mmio_wr32_le(r + OHCI_CONTROL, (ctl & OHCI_CTL_RWC) | OHCI_CTL_RESET);
    usbp_udelay(100000);
    return usbp_cfg_cmd(&hc->pci, 0, PCI_CMD_BUS_MASTER);
}
