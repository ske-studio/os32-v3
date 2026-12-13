#include "pci.h"
#include "device_reservation.h"
#include "../../kern/mm/pgalloc.h"
#include "../../kern/mm/physmem.h"

static int verified_width(const struct ledger_resource *r)
{
    if (r->width_basis >= LEDGER_WB_SIZING && r->width_basis <= LEDGER_WB_GLUE_CONST)
        return 1;
    return r->width_basis == LEDGER_WB_BARLEN_UPPER &&
           r->vendor == 0x1023 && r->device == 0x9660 && r->revision == 0xd3 &&
           r->bar <= 2 && !(r->raw_bar & PCI_BAR_MEM_ATTR_MASK);
}

/* 保存した装置と BAR の現在値だけを照合する。長さの根拠は呼出側で検証。 */
int pci_resource_match(const struct ledger_resource *saved)
{
    if (!saved || saved->bus != LEDGER_BUS_PCI || saved->bar >= PCI_CFG_BAR_COUNT ||
        saved->vendor == PCI_VENDOR_NONE)
        return DEVRES_E_INVAL;
    if (saved->decode_first >= saved->decode_end || saved->decode_end > PHYSMEM_MAX_PFN)
        return DEVRES_E_INVAL;

    u32 base = saved->raw_bar & PCI_BAR_MEM_ADDR_MASK;
    int kind = pci_bar_kind(saved->raw_bar);
    if (!base || (base >> PHYSMEM_PAGE_SHIFT) != saved->decode_first ||
        (kind != PCI_BAR_MEM32 &&
         !(kind == PCI_BAR_MEM64 && saved->bar + 1U < PCI_CFG_BAR_COUNT)))
        return DEVRES_E_INVAL;
    if (!verified_width(saved))
        return DEVRES_E_UNVERIFIED;

    u32 bus = saved->bdf >> 8, dev = (saved->bdf >> 3) & 31, fn = saved->bdf & 7;
    u32 id = pci_cfg_read32(bus, dev, fn, PCI_CFG_VENDOR_ID);
    if ((u16)id != saved->vendor || (id >> 16) != saved->device)
        return DEVRES_E_CHANGED;
    u32 rev = pci_cfg_read32(bus, dev, fn, PCI_CFG_REVISION_ID);
    if ((u8)rev != saved->revision)
        return DEVRES_E_CHANGED;
    u32 header = pci_cfg_read32(bus, dev, fn, PCI_CFG_CACHE_LINE);
    if (pci_header_layout(pci_extract8(header, PCI_CFG_HEADER_TYPE)) != PCI_HDR_LAYOUT_DEVICE)
        return DEVRES_E_CHANGED;

    for (u32 i = 0; i <= saved->bar; ++i) {
        u32 reg = PCI_CFG_BAR0 + i * PCI_CFG_BAR_STRIDE;
        u32 raw = pci_cfg_read32(bus, dev, fn, reg);
        if (i == saved->bar) {
            if (raw != saved->raw_bar)
                return DEVRES_E_CHANGED;
            if (kind == PCI_BAR_MEM64 &&
                pci_cfg_read32(bus, dev, fn, reg + PCI_CFG_BAR_STRIDE) != 0)
                return DEVRES_E_CHANGED;
            return DEVRES_OK;
        }
        if (pci_bar_kind(raw) == PCI_BAR_MEM64)
            ++i; /* 上位 DWORD が対象ならループを抜けて拒否。 */
    }
    return DEVRES_E_CHANGED;
}
