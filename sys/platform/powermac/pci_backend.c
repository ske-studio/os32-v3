#include "lan_boot.h"
#include "pci_config_contract.h"
#include "sys/dev/pci/pci_bind.h"

static struct pm_pci root, alt;

int pm_pci_alt(const struct pm_pci *host)
{
    if (!host || !host->bridge) return -1;
    alt = *host;
    return 0;
}

void pm_pci_boot(const struct pm_pci *window, u32 probe_bdf)
{
    root = window ? *window : (struct pm_pci){0};
    root.target_bdf = probe_bdf;
}

void pm_pci_enumerate(void)
{
    pci_init();
    pci_bind_all(NULL, 0);
}

const char *pci_config_name(void)
{
    return "uni-north";
}

int pci_config_root_bus(u32 idx, u32 *bus)
{
    if (idx != 0 || !bus || !root.bridge)
        return -1;
    *bus = root.bus_first;
    return 0;
}

int pci_config_bar_measure(void)
{
    return 0;
}

int pci_config_probe(void)
{
    return root.bridge != NULL;
}

static int select_function(struct pm_pci *p, u32 bus, u32 dev, u32 fn, u32 reg)
{
    if (bus > 255 || dev > 31 || fn > 7 || reg > 255)
        return 0;
    if (alt.bridge && bus >= PM_PCI_ALT_BUS) {
        *p = alt;
        bus -= PM_PCI_ALT_BUS;
    } else {
        if (!root.bridge) return 0;
        *p = root;
    }
    p->target_bdf = (bus << 16) | (dev << 11) | (fn << 8);
    return 1;
}

u32 pci_config_read32(u32 bus, u32 dev, u32 fn, u32 reg)
{
    struct pm_pci p;
    u32 value;
    if (!select_function(&p, bus, dev, fn, reg) ||
        pm_pci_read32(&p, p.target_bdf, reg & ~3u, &value))
        return U32_MAX;
    return value;
}

void pci_config_write32(u32 bus, u32 dev, u32 fn, u32 reg, u32 value)
{
    struct pm_pci p;
    if (!(reg & 3u) && select_function(&p, bus, dev, fn, reg))
        pm_pci_write32(&p, p.target_bdf, reg, value);
}

void pci_config_write16(u32 bus, u32 dev, u32 fn, u32 reg, u16 value)
{
    struct pm_pci p;
    u32 v = value;
    if (select_function(&p, bus, dev, fn, reg))
        pm_pci_access(&p, p.target_bdf, reg, 2, 1, &v);
}

u32 pm_hwb_cfg_read(u32 bdf, u32 offset, u32 width, u32 *value)
{ return pm_pci_access(&root, bdf << 8, offset, width, 0, value); }

u32 pm_hwb_cfg_write(u32 bdf, u32 offset, u32 width, u32 value)
{ return pm_pci_access(&root, bdf << 8, offset, width, 1, &value); }
