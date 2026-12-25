#include "product_boot.h"
#include "apm.h"
#include "bootinfo.h"
#include "ofw.h"
#include "platform_module_pair.h"

struct pm_product_boot_v2 pm_product_handoff __attribute__((section(".product.handoff")));
const volatile struct pm_boot_plan pm_expected_plan __attribute__((section(".product.plan"))) = {0};
extern char pm_distribution_pair[];
static int valid;

const volatile struct pm_boot_plan *pm_boot_plan(void)
{
    return pm_product_handoff.v1.kind == 2 ? &pm_product_handoff.v1.plan : &pm_expected_plan;
}

int pm_validate_product(ppc_ci ci)
{
    const struct pm_product_boot *h = &pm_product_handoff.v1;
    const volatile struct pm_boot_plan *expected = pm_boot_plan();
    const struct pm_boot_plan *p = &h->plan;
    unsigned n = 0;
    while (n < sizeof(h->path) && h->path[n]) ++n;
    if (p->root_partition != expected->root_partition) {
        int out;
        static const char message[] = "HDD root partition number mismatch\r\n";
        ofw_init(ci);
        if (ofw_getprop(ofw_finddevice("/chosen"), "stdout", &out, sizeof(out)) == sizeof(out))
            ofw_write(out, message, sizeof(message)-1);
        return 0;
    }
    int ext = h->kind == 2 && h->version == 2 && h->size == sizeof(pm_product_handoff) &&
        pm_product_handoff.image_size && !pm_expected_plan.boot_partition &&
        !pm_expected_plan.root_partition && !pm_expected_plan.root_start &&
        !pm_expected_plan.root_sectors && !pm_expected_plan.root_type;
    valid = h->magic == PM_BOOT_MAGIC &&
        (ext || (h->kind == 1 && h->version == 1 && h->size == sizeof(*h))) &&
        n && n < sizeof(h->path) && n == h->path_bytes && h->path[0] == '/' &&
        p->root_partition && p->root_partition <= PM_APM_MAX_ENTRIES &&
        p->root_partition != p->boot_partition && p->boot_partition &&
        p->boot_partition <= PM_APM_MAX_ENTRIES && p->root_sectors &&
        p->root_type == 3 && expected->root_type == p->root_type &&
        p->boot_partition == expected->boot_partition &&
        p->root_start == expected->root_start && p->root_sectors == expected->root_sectors;
    if (valid && ext) {
        struct boot_common image = {1, pm_product_handoff.image_crc, pm_product_handoff.image_size};
        boot_common_set(&image, BOOTINFO_SRC_HDD);
    }
    return valid;
}

int platform_module_pair(u32 *out)
{
    if (!valid) return 0;
    *out = (u32)pm_distribution_pair;
    return 1;
}
