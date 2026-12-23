#include "../../../kern/irq/tick.h"
#include "tick_order.h"
_Static_assert(PC98_TICK_COUNT <= TICK_SLOT_COUNT, "PC98 tick slots exceed table");
#include "sys/net/nic_module.h"
#include "e82557_module.h"
#include "sys/net/nic.h"
#include "e82557_imports.h"
#include "pci_bind_contract.h"
#include "pci_bind.h"
#include "platform_module_pair.h"
#include "config.h"
#include "e82557_regs.h"
#include "sys/kern/init/sysconfig.h"
#include "os32_generations.h"
#include "../../../kern/module/module.h"
#include "kstring.h"
#include "kprintf.h"
#include <stddef.h>

extern const u32 e82557_kexports[];
extern const struct module_symbol_contract e82557_import_contracts[];
extern const struct module_symbol_contract e82557_export_contracts[];
static struct nic_slot slot;
static int pci_bound;

static const struct E82557Ops *e82557_ops(void)
{
    return nic_slot_callable(&slot) ? slot.drv.dev : NULL;
}

void e82557_trace(u32 stage)
{
    if (kdebug.ops.nic_trace) kdebug.ops.nic_trace(stage);
}

static void e82557_tick_entry(void) { nic_slot_tick(&slot); }
static enum NetRxState e82557_rx_entry(void) { return slot.drv.rx_state(); }

int e82557_up(void) { return nic_slot_callable(&slot); }

int e82557_send(const void *buf, u32 len)
{
    const struct E82557Ops *ops = e82557_ops();
    return ops ? ops->send(buf, len) : OS32_ERR_NOSYS;
}

void e82557_get_mac(u8 *mac)
{
    const struct E82557Ops *ops = e82557_ops();
    if (ops) ops->mac(mac);
    else if (mac) kmemset(mac, 0, ETH_ALEN);
}

int e82557_state(void)
{
    const struct E82557Ops *ops = e82557_ops();
    return ops ? ops->state() : E82557_OFF;
}

u32 e82557_stat(u32 idx)
{
    const struct E82557Ops *ops = e82557_ops();
    return ops ? ops->stat(idx) : 0;
}

int e82557_dma_alloc(u32 size, u32 align, u32 limit, struct dma_buf *out)
{
    struct module_record *r = module_record_get(slot.handle);
    if (!r || !module_ref_acquire(slot.handle, r->owner, MODULE_REF_DMA, 0))
        return DMA_POOL_ERR_STATE;
    int rc = dma_alloc(size, align, limit, out);
    if (rc) module_ref_release(slot.handle, MODULE_REF_DMA);
    return rc;
}
int e82557_dma_free(const struct dma_buf *buf)
{
    int rc = dma_free(buf);
    if (!rc) module_ref_release(slot.handle, MODULE_REF_DMA);
    return rc;
}

static int pc98_e82557_probe(const struct pci_dev *dev)
{
    if (slot.handle.generation) return PCI_PROBE_DECLINE;
    if (!sysconfig_get_int(SYS_SYSTEM_CFG, "E82557", 1)) return PCI_PROBE_DECLINE;
    if (tick_register(PC98_TICK_E82557, e82557_tick_entry)) return PCI_PROBE_DECLINE;
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_E82557_MOD, .name = "e82557",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, E82557_MODULE_ABI_GEN,
            pair, E82557_MODULE_OPS_VERSION, pair_valid,
            E82557_IMPORT_COUNT, e82557_import_contracts, e82557_export_contracts, MODULE_ID_E82557
        },
        .imports = e82557_kexports,
    };
    int rc = nic_module_load(&slot, &request, dev);
    int up = rc;
    if (!rc) {
        up = nic_slot_publish(&slot, e82557_rx_entry);
        if (!up) up = net_start(NET_NIC_AUTO, NULL);
    }
    kprintf(KLOG_ATTR, "[e82557] module rc=%d pair=%08x tick=%d\n", up, pair, slot.tick_fn != 0);
    if (!rc) return PCI_PROBE_OK;
    struct module_record *r = module_record_get(slot.handle);
    return r && r->state == MODULE_QUARANTINED ? PCI_PROBE_QUARANTINE : PCI_PROBE_DECLINE;
}

int platform_lan_phy_vendor(void)
{
    return sysconfig_get_int(SYS_SYSTEM_CFG, "E82557_PHYVENDOR", 1);
}

void e82557_boot(void)
{
    static const struct pci_driver driver = {
        sizeof(struct pci_driver), E82557_VENDOR, E82557_DEVICE,
        PCI_CLASS_NETWORK, PCI_SUB_NET_ETHERNET, "e82557", pc98_e82557_probe
    };
    const struct pci_driver *const drivers[] = {&driver};
    pci_bound = 1;
    pci_bind_all(drivers, 1);
}

void e82557_pci_bind_fallback(void)
{
    if (!pci_bound) {
        pci_bound = 1;
        pci_bind_all(NULL, 0);
    }
}
