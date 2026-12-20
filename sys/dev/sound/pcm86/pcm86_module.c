#include "pcm86_module.h"
#include "pcm86.h"
#include "pcm86_imports.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "os32_kapi_shared.h"
#include "kprintf.h"

extern const u32 pcm86_kexports[];
extern const struct module_symbol_contract pcm86_import_contracts[];
extern const struct module_symbol_contract pcm86_export_contracts[];

static const SndBackend *backend;

static int start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)r;
    (void)exports;
    const SndBackend *(*init)(void) = (const SndBackend *(*)(void))(uptr)entry;
    backend = init();
    return 0;
}

int pcm86_module_load(void)
{
    static struct pcm86_context ctx;
    struct module_handle handle;
    const SND2_DevInfo info = {
        .kind = SND2_KIND_PCM_OUT, .name = "PC-9801-86", .driver = "pcm86"
    };
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path = SYS_PCM86_MOD, .name = "pcm86",
        .policy = {
            KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, PCM86_MODULE_ABI_GEN,
            pair, PCM86_MODULE_OPS_VERSION, pair_valid,
            PCM86_IMPORT_COUNT, pcm86_import_contracts, pcm86_export_contracts,
            MODULE_ID_PCM86
        },
        .imports = pcm86_kexports,
        .lifecycle = {.start = start}
    };
    int rc = module_load(&request, &handle);
    if (!rc) rc = module_start(handle);
    if (!rc) {
        int dev = snd2_register(backend, &ctx, &info);
        if (dev < 0) {
            module_abort(handle);
            rc = dev;
        } else {
            ctx.dev = dev;
        }
    }
    kprintf(KLOG_ATTR, "[pcm86] module rc=%d pair=%08x\n", rc, pair);
    return rc;
}
