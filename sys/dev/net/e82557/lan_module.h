/* Private paired LAN facade; public KAPI and core PCI/VFS remain unchanged. */
#ifndef LAN_MODULE_H
#define LAN_MODULE_H
#include "lan_contract.h"
#include "nic_driver_contract.h"
#include "../../../net/nic.h"
#include "pci_bind_contract.h"
#include "net_eth.h"
#include "../../../kern/module/module_runtime.h"
#include "../../../kern/irq/irq.h"
#include "../../../kern/mm/dma_pool.h"
extern const struct NetAdapter net_e82557_adapter;
#define LAN_MODULE_OPS_VERSION 7u
struct E82557Ops {
    int (*send)(const void *buf, u32 len);
    void (*mac)(u8 *mac);
    int (*state)(void);
    u32 (*stat)(u32 idx);
};
int e82557_attach(struct nic_slot *host, const void *where);
int lan_module_probe(const struct pci_dev *dev);
int platform_lan_phy_vendor(void);
const struct pci_driver *platform_lan_driver(void);
void lan_module_load(void);
void lan_module_pci_bind_fallback(void);
int lan_module_dma_alloc(u32 size, u32 align, u32 limit, struct dma_buf *out);
int lan_module_dma_free(const struct dma_buf *buf);
void lan_module_trace(u32 stage);
#endif
