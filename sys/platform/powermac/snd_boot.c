/* PPC_SOUND_DESIGN §3. Same cache transition as the USB DMA pool. */
#include "kboot_info.h"
#include "usb_boot.h"
#include "memmap.h"
#include "platform_ppc_memmap.h"
#include "sys/kern/mm/paging.h"
#include "sys/dev/sound/awacs/awacs.h"
#include "sys/kern/module/module_runtime.h"
#include "platform_module_pair.h"
#include "os32_generations.h"
#include "os32_kapi_shared.h"
#include "awacs_imports.h"
#include "opna_module_contract.h"
#include "kprintf.h"

_Static_assert(PM_SND_POOL_BASE % 0x10000 == 0 &&
    PM_SND_POOL_BASE + PM_SND_PAGES * PAGE_SIZE <= PM_USB_POOL_BASE,
    "sound DMA must fit below USB in one 64 KiB window");
_Static_assert(PAGE_SIZE == AW_PAGE && PAGE_SIZE + AW_SLOTS * AW_BYTES ==
    PM_SND_PAGES * PAGE_SIZE, "command page and sample ring");

void ppc_dcbf_line(void *);
extern const u32 awacs_kexports[];
extern const struct module_symbol_contract awacs_import_contracts[];
extern const struct module_symbol_contract awacs_export_contracts[];

static const SndBackend *backend;

static int start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r;
    (void)exports;
    const SndBackend *(*init)(void) = (const SndBackend *(*)(void))(uptr)entry;
    backend = init();
    return 0;
}

static int load(void)
{
    struct module_handle handle;
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = PM_SND_MODULE_PATH, .name = "awacs",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, AWACS_MODULE_ABI_GEN,
            pair, 1, pair_valid,
            AWACS_IMPORT_COUNT, awacs_import_contracts, awacs_export_contracts,
            MODULE_ID_AWACS
        },
        .imports = awacs_kexports,
        .lifecycle = {.start = start}
    };
    int rc = module_load(&request, &handle);
    return rc ? rc : module_start(handle);
}

static int prepare(const struct pm_snd_boot *s, struct awacs_context *ctx)
{
    struct ppc_boot_alias reg, odma;
    if (!ppc_boot_alias_plan(s->reg_pa, PM_SND_REG_BYTES, PM_SND_REG_VA, &reg) ||
        !ppc_boot_alias_plan(s->odma_pa, PM_SND_ODMA_BYTES, PM_SND_ODMA_VA, &odma) ||
        paging_map_phys(PM_SND_REG_VA, reg.pa, 1, PAGE_RW | PTE_PCD) ||
        paging_map_phys(PM_SND_ODMA_VA, odma.pa, 1, PAGE_RW | PTE_PCD))
        return -1;
    ctx->reg = (volatile u8 *)reg.va;
    ctx->odma = (volatile u8 *)odma.va;
    ctx->cmd_pa = PM_SND_POOL_BASE;
    ctx->cmd = P2V(PM_SND_POOL_BASE);
    ctx->ring = ctx->cmd + PAGE_SIZE;
    for (u32 off = 0; off < PM_SND_PAGES * PAGE_SIZE; off += PPC_CACHE_LINE)
        ppc_dcbf_line(ctx->cmd + off);
    __asm__ volatile("sync" ::: "memory");
    return paging_map_phys(ctx->cmd_pa, ctx->cmd_pa, PM_SND_PAGES, PAGE_RW | PTE_PCD);
}

void pm_snd_boot(void)
{
    static struct awacs_context ctx;
    const struct pm_snd_boot *s = &ppc_boot_info()->snd;
    if (!s->found) {
#ifdef PM_SND_LOAD_TEST
        u32 pair = 0;
        platform_module_pair(&pair);
        int rc = opna_module_need();
        kprintf(KLOG_ATTR, "[opna] module rc=%d pair=%08x\n", rc < 0 ? -rc : rc, pair);
        kprintf(KLOG_ATTR, "[awacs] module rc=%d\r\n", load());
#endif
        return;
    }
    int rc = prepare(s, &ctx);
    if (!rc) rc = load();
    if (!rc) {
        const SND2_DevInfo info = {
            .kind = SND2_KIND_PCM_OUT, .name = "Screamer", .driver = "awacs"
        };
        int dev = snd2_register(backend, &ctx, &info);
        if (dev >= 0) {
            ctx.dev = dev;
            return;
        }
        rc = dev;
    }
    kprintf(KLOG_ATTR, "[awacs] boot rc=%d\r\n", rc);
}
