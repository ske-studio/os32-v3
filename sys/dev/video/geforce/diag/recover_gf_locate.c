#include "recover.h"
#include "../../../pci/pci_locate.h"

#ifdef GF_PRODUCTION_MODULE
#include "../production.h"
#include "../geforce_module.h"

/* The pinned module has its own BSS. Use the device selected by boot. */
u32 recover_gf_dev(void)
{
    return (geforce_context->platform->resources->identity.bdf >> 3) & 31;
}
u32 recover_gf_bus(void)
{
    return geforce_context->platform->resources->identity.bdf >> 8;
}
#else
u32 recover_gf_bus(void) { return 0; }
static struct pci_locate gf_loc;
u32 recover_gf_dev(void)
{
    if (!gf_loc.found) pci_locate_fn0(RECOVER_GF_BUS, RECOVER_GF_DEVICE, &gf_loc);
    return gf_loc.found ? gf_loc.dev : RECOVER_GF_DEV_FALLBACK;
}
u32 recover_gf_second(void)
{
    (void)recover_gf_dev();
    return gf_loc.second_found ? gf_loc.second : U32_MAX;
}
#endif
