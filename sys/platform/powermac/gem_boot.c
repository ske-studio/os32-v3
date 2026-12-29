#include "sys/dev/net/gem/gem.h"
#include "sys/net/nic_module.h"
#include "gem_imports.h"
#include "config.h"
#include "sys/kern/module/module.h"
#include "kprintf.h"

static struct nic_slot slot;
const struct NicDriver *gem_driver_get(struct GemWhere *where)
{
    int rc = nic_module_load(&slot, &gem_request, where);
    module_part_log("gem", rc);
    return rc ? 0 : &slot.drv;
}
