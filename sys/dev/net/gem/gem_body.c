#include "gem.h"
static const struct GemOps ops = { gem_enter_reset, gem_reset_step, gem_mif_init, gem_phy_sample, gem_phy_step,
                                   gem_ring_prepare, gem_mac_init, gem_ring_publish, gem_mac_enable_step };
#if defined(OS32_GEM_MODULE) || KBOOT_LINK
#include "nic_gem.h"
#define GEM_NIC .attach = nic_gem_attach, .adapter = &net_gem_adapter,
#else
#define GEM_NIC
#endif
const struct NicDriver gem_nic_driver = { .name = PM_NET_NIC_GEM, .priority = 3, GEM_NIC .dev = &ops };
#ifdef OS32_GEM_MODULE
int gem_module_init(struct NicDriver *out) { *out = gem_nic_driver; return 0; }
const struct { u32 version; int (*initialize)(struct NicDriver *); } gem_module_ops = { GEM_MODULE_OPS_VERSION, gem_module_init };
#else
const struct NicDriver *gem_driver_get(struct GemWhere *where)
{
    if (gem_nic_driver.attach) gem_nic_driver.attach(0, where);
    return &gem_nic_driver;
}
#endif
