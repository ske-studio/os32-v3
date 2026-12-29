#include "../../../kern/irq/tick.h"
#include "tick_order.h"
_Static_assert(PC98_TICK_COUNT <= TICK_SLOT_COUNT, "PC98 tick slots exceed table");
#include "sys/net/nic_module.h"
#include "lgy98.h"
#include "sys/net/nic.h"
#include "lgy98_imports.h"
#include "config.h"
#include "ne2000.h"
#include "../../../kern/module/module.h"
#include <stddef.h>

static struct nic_slot slot;
static void lgy98_tick_entry(void) { nic_slot_tick(&slot); }

void ne2k_get_mac(u8 mac[ETH_ALEN])
{
    if (nic_slot_callable(&slot)) {
        const struct Lgy98Ops *ops = slot.drv.dev;
        ops->mac(mac);
    }
}

void lgy98_boot(int rx_count_no_fcs)
{
    static struct Lgy98Where where;
    where = (struct Lgy98Where){
        CONFIG_LGY98_BASE, CONFIG_LGY98_IRQ, CONFIG_LGY98_FLAGS, rx_count_no_fcs
    };
    if (tick_register(PC98_TICK_LGY98, lgy98_tick_entry)) return;
    int rc = nic_module_load(&slot, &lgy98_request, &where);
    if (rc == MODULE_INIT_FAILED) return;
    if (!rc && !(where.flags & LGY98_FLAG_REFLECT)) {
        rc = nic_slot_publish(&slot, NULL);
        if (!rc) rc = net_start(NET_NIC_AUTO, NULL);
    }
    module_part_log("lgy98", rc);
}
