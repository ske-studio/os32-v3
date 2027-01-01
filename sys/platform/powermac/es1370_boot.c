/* ES1370_DESIGN §§4–5. The card reads the uncached ring directly. */
#include "kboot_info.h"
#include "sys/kern/mm/dma_pool.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "memmap.h"
#include "platform_ppc_memmap.h"
#include "sys/kern/mm/paging.h"
#include "sys/dev/sound/es1370/es1370.h"
#include "sys/kern/module/module_runtime.h"
#include "os32_kapi_shared.h"
#include "es1370_imports.h"
#include "sys/kern/irq/irq.h"
#include "dac_window.h"
#include "lan_boot.h"
#include "mpic.h"
#include "snd_boot.h"

static struct es1370_context ctx;
static const SndBackend *(*initialize)(struct es1370_context *);

static int start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r;
    (void)exports;
    initialize = (const SndBackend *(*)(struct es1370_context *))(uptr)entry;
    return 0;
}

static int attach(const struct pm_pci_capture *c, int i)
{
    u32 pa, bytes;
    const struct pm_of_assignment *a = pm_pci_window(c, i, 0x10, 1, &pa, &bytes);
    if (!a || bytes > PAGE_SIZE - (pa & (PAGE_SIZE - 1))) return -1;
    const struct pm_of_bridge *host = &c->bridge[c->bridge[c->function[i].bridge].host];
    u32 bdf = a->hi & 0x00ffff00;
    ctx.irq = pm_irq_pci(host->id, bdf >> 16, (bdf >> 11) & 31, (bdf >> 8) & 7);
    if (ctx.irq == 0xff || pm_mpic_line_add(ctx.irq) < 0) return -1;

    struct module_handle handle;
    int rc = module_part_load(&es1370_request, &(struct module_lifecycle){.start = start}, 0, &handle);
    if (rc) return rc;

    struct ppc_boot_alias page;
    if (!ppc_boot_alias_plan(pa & ~(PAGE_SIZE - 1), PAGE_SIZE, PM_PCI_IO_VA, &page) ||
        paging_map_phys(PM_PCI_IO_VA, page.pa, 1, PAGE_RW | PTE_PCD)) return -1;
    ctx.io = PM_PCI_IO_VA + (pa & (PAGE_SIZE - 1));

    struct pm_pci pci = {host->first, host->last, bdf, pm_bridge_lookup(host->id)};
    u32 cmd;
    if (pm_pci_access(&pci, bdf, 4, 2, 0, &cmd)) return -1;
    cmd |= 5; /* I/O and bus master */
    if (pm_pci_access(&pci, bdf, 4, 2, 1, &cmd) ||
        pm_pci_access(&pci, bdf, 4, 2, 0, &cmd) || (cmd & 5) != 5) return -1;
    struct dma_buf buf;
    if (dma_alloc(ES_FRAMES * 4, 0, DMA_PHYS_LIMIT, &buf)) return -1;
    ctx.ring = buf.va;
    ctx.ring_bus = buf.pa;

    const SndBackend *backend = initialize(&ctx);
    if (!backend) return -1;
    const SND2_DevInfo info = {
        .kind = SND2_KIND_PCM_OUT, .name = "ES1370", .driver = "es1370"
    };
    int dev = snd2_register(backend, &ctx, &info);
    if (dev < 0) return dev;
    ctx.dev = dev;
    rc = irq_register(ctx.irq, ctx.isr, &ctx, IRQ_F_SHARED);
    if (rc) snd2_unregister(ctx.dev);
    return rc;
}

int pm_es1370_boot(void)
{
    const struct pm_pci_capture *c = &ppc_boot_info()->pci;
    for (unsigned i = 0; i < c->functions; i++) {
        if (c->function[i].vendor != PM_ES1370_VENDOR ||
            c->function[i].device != PM_ES1370_DEVICE) continue;
        int rc = attach(c, i);
        if (rc) module_part_log("es1370", rc);
        return rc ? -1 : (int)ctx.dev;
    }
    return -1;
}
