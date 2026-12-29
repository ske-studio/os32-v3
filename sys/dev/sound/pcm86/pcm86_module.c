#include "pcm86_module.h"
#include "pcm86.h"
#include "pcm86_imports.h"
#include "config.h"
#include "os32_kapi_shared.h"
#include "kprintf.h"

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
    int rc = module_part_load(&pcm86_request,
        &(struct module_lifecycle){.start = start}, 0, &handle);
    if (!rc) {
        int dev = snd2_register(backend, &ctx, &info);
        if (dev < 0) rc = dev;
        else ctx.dev = dev;
    }
    module_part_log("pcm86", rc);
    return rc;
}
