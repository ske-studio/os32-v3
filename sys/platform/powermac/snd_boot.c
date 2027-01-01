/* PPC_SOUND_DESIGN §3. USB and sound share the uncached DMA pool. */
#include "kboot_info.h"
#include "sys/kern/mm/dma_pool.h"
#include "sys/arch/ppc/kernel_boot.h"
#include "memmap.h"
#include "platform_ppc_memmap.h"
#include "sys/kern/mm/paging.h"
#include "sys/dev/sound/awacs/awacs.h"
#include "sys/kern/module/module_runtime.h"
#include "os32_kapi_shared.h"
#include "awacs_imports.h"
#include "opna_module_contract.h"
#include "kprintf.h"
#include "platform_sys.h"

_Static_assert(PAGE_SIZE == AW_PAGE && PAGE_SIZE + AW_SLOTS * AW_BYTES ==
    PM_SND_PAGES * PAGE_SIZE, "command page and sample ring");

static const SndBackend *backend;
static int output = -1;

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
    return module_part_load(&awacs_request, &(struct module_lifecycle){.start = start}, 0, &handle);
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
    struct dma_buf buf;
    if (dma_alloc(PM_SND_PAGES * PAGE_SIZE, 0, DMA_PHYS_LIMIT, &buf)) return -1;
    ctx->cmd_pa = buf.pa;
    ctx->cmd = buf.va;
    ctx->ring = ctx->cmd + PAGE_SIZE;
    return 0;
}

static void awacs_boot(void)
{
    static struct awacs_context ctx;
    const struct pm_snd_boot *s = &ppc_boot_info()->snd;
    if (!s->found) {
#ifdef PM_SND_LOAD_TEST
        int rc = opna_module_need();
        module_part_log("opna", rc < 0 ? -rc : rc);
        module_part_log("awacs", load());
#endif
        return;
    }
    /* 部品が読めない時に、返せない DMA の領域を取らない。 */
    int rc = load();
    if (!rc) rc = prepare(s, &ctx);
    if (!rc) {
        const SND2_DevInfo info = {
            .kind = SND2_KIND_PCM_OUT, .name = "Screamer", .driver = "awacs"
        };
        int dev = snd2_register(backend, &ctx, &info);
        if (dev < 0) rc = dev;
        else output = ctx.dev = dev;
    }
    module_part_log("awacs", rc);
}

void pm_snd_boot(void)
{
    awacs_boot();
    int dev = pm_es1370_boot();
    if (output < 0 && dev >= 0) output = dev;
}

/* No buzzer on this machine: a 2 kHz square wave (22050 / 11) on the PCM output.
 * Silent while another stream owns the output. The stream ends with its owner. */
static u32 buzzer;
static int buzzing;

static void square_wave(void *source, short *out, unsigned frames)
{
    static unsigned phase;
    (void)source;
    for (; frames--; phase = (phase + 1) % 11, out += 2)
        out[0] = out[1] = __builtin_bswap16(phase < 5 ? 8000 : -8000);     /* S16LE */
}

void platform_buzzer_on(void)
{
    if (output < 0 || snd2_source_open(output, square_wave, 0, &buzzer)) return;
    buzzing = 1;
    snd2_stream_start(buzzer);
}

void platform_buzzer_off(void)
{
    if (buzzing) snd2_source_abort(buzzer);
    buzzing = 0;
}
