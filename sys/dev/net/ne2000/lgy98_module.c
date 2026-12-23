#include "../../../kern/irq/tick.h"
#include "tick_order.h"
_Static_assert(PC98_TICK_COUNT <= TICK_SLOT_COUNT, "PC98 tick slots exceed table");
#include "sys/net/nic_module.h"
#include "lgy98.h"
#include "sys/net/nic.h"
#include "lgy98_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "ne2000.h"
#include "../../char/np2sysp.h"
#include "os32_generations.h"
#include "../../../kern/module/module.h"
#include "kprintf.h"
#include <stddef.h>

extern const u32 lgy98_kexports[];
extern const struct module_symbol_contract lgy98_import_contracts[];
extern const struct module_symbol_contract lgy98_export_contracts[];
static struct nic_slot slot;
static void lgy98_tick_entry(void) { nic_slot_tick(&slot); }

void ne2k_get_mac(u8 mac[ETH_ALEN])
{
    if (nic_slot_callable(&slot)) {
        const struct Lgy98Ops *ops = slot.drv.dev;
        ops->mac(mac);
    }
}

void lgy98_boot(void)
{
    static struct Lgy98Where where;
    if (!CONFIG_LGY98_BASE) return;
    where = (struct Lgy98Where){
        CONFIG_LGY98_BASE, CONFIG_LGY98_IRQ, CONFIG_LGY98_FLAGS, np2_detect()
    };
    if (tick_register(PC98_TICK_LGY98, lgy98_tick_entry)) return;
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_LGY98_MOD, .name = "lgy98",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, LGY98_MODULE_ABI_GEN,
            pair, LGY98_MODULE_OPS_VERSION, pair_valid,
            LGY98_IMPORT_COUNT, lgy98_import_contracts, lgy98_export_contracts, MODULE_ID_LGY98
        },
        .imports = lgy98_kexports,
    };
    int rc = nic_module_load(&slot, &request, &where);
    if (rc == MODULE_INIT_FAILED) return;
    if (!rc && !(where.flags & LGY98_FLAG_REFLECT)) {
        rc = nic_slot_publish(&slot, NULL);
        if (!rc) rc = net_start(NET_NIC_AUTO, NULL);
    }
    kprintf(KLOG_ATTR, "[lgy98] module rc=%d pair=%08x\n", rc, pair);
}
