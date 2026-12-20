#include "ra266_bwce.h"
#include "pci_decode.h"
#include "io.h"

/* Intel 290549-001 §3.2.13. Ra266 0:0.0 from the HW-BASIC PCI
 * measurements recorded in TRI_BWCE_DESIGN.md. */
#define FX_DEVICE_ID  0x1237u
#define FX_DBC        0x53u
#define FX_BWCE       (1u << 1)
#define FX_ID         ((FX_DEVICE_ID << 16) | PCI_VENDOR_INTEL)
#define FX_ROOT_ADDR  PCI_CFG_ADDR_ENABLE
#define FX_DBC_ADDR   (FX_ROOT_ADDR | (FX_DBC & PCI_CFG_ADDR_REG_MASK))
#define FX_DBC_PORT   (PCI_CFG_DATA_PORT + (FX_DBC & PCI_CFG_BYTE_LANE_MASK))
#define FX_DBC_SHIFT  (8u * (FX_DBC & PCI_CFG_BYTE_LANE_MASK))

/* A saved byte always includes BWCE, so zero means no write to undo. */
static u8 saved_dbc;

void ra266_bwce_enter(void)
{
    unsigned int flags = irq_save();
    outpd(PCI_CFG_ADDR_PORT, FX_ROOT_ADDR);
    if (inpd(PCI_CFG_DATA_PORT) == FX_ID) {
        outpd(PCI_CFG_ADDR_PORT, FX_DBC_ADDR);
        u8 dbc = inpd(PCI_CFG_DATA_PORT) >> FX_DBC_SHIFT;
        if (dbc & FX_BWCE) {
            saved_dbc = dbc;
            outp(FX_DBC_PORT, saved_dbc & ~FX_BWCE);
        }
    }
    irq_restore(flags);
}

void ra266_bwce_leave(void)
{
    if (!saved_dbc) return;
    unsigned int flags = irq_save();
    outpd(PCI_CFG_ADDR_PORT, FX_DBC_ADDR);
    outp(FX_DBC_PORT, saved_dbc);
    saved_dbc = 0;
    irq_restore(flags);
}
