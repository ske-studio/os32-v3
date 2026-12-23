/* PC-9821 resident NIC match wiring; callbacks never point into lan.mod. */
#include "lan_module.h"
#include "e82557_regs.h"
#include "sys/kern/init/sysconfig.h"
#include "config.h"

int platform_lan_phy_vendor(void)
{
    return sysconfig_get_int(SYS_SYSTEM_CFG, "E82557_PHYVENDOR", 1);
}

static int pc98_lan_probe(const struct pci_dev *dev)
{
    if (!sysconfig_get_int(SYS_SYSTEM_CFG, "E82557", 1)) return PCI_PROBE_DECLINE;
    return lan_module_probe(dev);
}

static const struct pci_driver e82557_driver = {
    sizeof(struct pci_driver), E82557_VENDOR, E82557_DEVICE,
    PCI_CLASS_NETWORK, PCI_SUB_NET_ETHERNET, "e82557", pc98_lan_probe
};

const struct pci_driver *platform_lan_driver(void)
{
    return &e82557_driver;
}
