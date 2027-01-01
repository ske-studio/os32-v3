/* PCI Bus Binding to IEEE 1275 §2.2.1 (ranges).
 * QEMU Standard VGA: BAR2 contains the memory-mapped VGA registers. */
#include "dac_window.h"
#include "memmap.h"

int pm_pci_translate(const struct pm_pci_capture *c, int bridge, unsigned space,
                     unsigned long long base, unsigned long long bytes, u32 *pa)
{
    while (bridge >= 0) {
        const struct pm_of_range *match = 0;
        if (c->bridge[bridge].incomplete) return 0;
        for (unsigned i = 0; i < c->ranges; i++) {
            const struct pm_of_range *r = &c->range[i];
            if (r->bridge != bridge || r->space != space ||
                base + bytes <= r->base || r->base + r->bytes <= base) continue;
            if (match || base < r->base || base + bytes > r->base + r->bytes) return 0;
            match = r;
        }
        if (!match) return 0;
        base = match->parent_base + (base - match->base);
        space = match->parent_space;
        bridge = c->bridge[bridge].parent;
    }
    if (base > U32_MAX || bytes-1 > U32_MAX-base) return 0;
    *pa = base;
    return 1;
}

const struct pm_of_assignment *pm_pci_window(const struct pm_pci_capture *c,
    int function, unsigned reg, unsigned space, u32 *pa, u32 *bytes)
{
    int bridge = c->function[function].bridge;
    if (c->incomplete || bridge < 0 || (unsigned)bridge >= c->bridges) return 0;
    for (unsigned i = 0; i < c->assigned; i++) {
        const struct pm_of_assignment *a = &c->assignment[i];
        if (a->function != function || (a->hi & 255) != reg || ((a->hi >> 24) & 3) != space) continue;
        if (!a->bytes || a->bytes > U32_MAX ||
            !pm_pci_translate(c, bridge, space, a->base, a->bytes, pa) ||
            (space == 2 && (*pa & (MEM_PAGE_SIZE - 1)))) return 0;
        *bytes = a->bytes;
        return a;
    }
    return 0;
}

int pm_dac_window(const struct pm_pci_capture *c, int node, u32 *pa)
{
    if (!node || c->incomplete) return 0;
    for (unsigned i = 0; i < c->assigned; i++) {
        const struct pm_of_assignment *a = &c->assignment[i];
        const struct pm_of_function *f = &c->function[a->function];
        unsigned space = (a->hi >> 24) & 3, reg = a->hi & 255;
        if (f->id != node || f->vendor != 0x1234 || f->device != 0x1111 ||
            f->bridge < 0 || (unsigned)f->bridge >= c->bridges ||
            space != 2 || reg != 0x18 || a->bytes != MEM_PAGE_SIZE) continue;

        u32 addr;
        if (pm_pci_translate(c, f->bridge, space, a->base, a->bytes, &addr) &&
            !(addr & (MEM_PAGE_SIZE - 1))) {
            *pa = addr;
            return 1;
        }
    }
    return 0;
}
