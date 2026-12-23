#include "lgy98.h"
#include "ne2000.h"

static const struct Lgy98Ops ops = {.mac = ne2k_get_mac};

int lgy98_module_init(struct NicDriver *out)
{
    *out = (struct NicDriver){
        .name = "lgy98", .priority = 2,
        .attach = lgy98_attach, .tick = lgy98_tick,
        .adapter = &net_lgy98_adapter, .dev = &ops
    };
    return 0;
}
const struct {
    u32 version;
    int (*initialize)(struct NicDriver *);
} lgy98_module_ops = {LGY98_MODULE_OPS_VERSION, lgy98_module_init};
