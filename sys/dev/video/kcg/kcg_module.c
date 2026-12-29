#include "kcg_module.h"
#include "kcg_imports.h"
#include "kcg_contract.h"
#include "config.h"
#include "os32_kapi_shared.h"
#include "kstring.h"
#include "kprintf.h"
#include "../../../include/platform_display.h"

static struct module_handle kcg_handle;
static KcgModuleApi candidate;

/* The void glyph ABI uses blank pixels; TVRAM CUI does not need this reader. */
static void stub_ank(u8 ch, u8 *buf) { (void)ch; kmemset(buf, 0, KCG_ANK_H); }
static void stub_kanji(u16 jis, u8 *buf) { (void)jis; kmemset(buf, 0, KCG_KANJI_H * KCG_KANJI_BPL); }
static void stub_invalidate(void) {}
static const KcgModuleApi stub_api = {stub_ank, stub_kanji, stub_invalidate};
static const KcgModuleApi *public_api(void)
{
    return kcg_module_ready() ? &candidate : &stub_api;
}
#include "kcg_read_provider.inc"
int kcg_module_ready(void) { return module_exports(kcg_handle) != 0; }

void kcg_v86_restore(void)
{
    /* Bible §2-6-5 / UNDOCUMENTED io_disp 0068h KAC Mode.
     * The mode belongs to core; absent/failed modules retain no cache. */
    platform_display_kcg_code();
    public_api()->invalidate();
}

static int kcg_start(struct module_record *r, u32 entry, u32 *exports)
{
    (void)exports;
    int (*init)(KcgModuleApi *) = (int (*)(KcgModuleApi *))(uptr)entry;
    int rc = init(&candidate);
    if (rc) return rc;
    u32 entries[KCG_MODULE_API_SLOTS];
    STATIC_ASSERT(sizeof(candidate) == sizeof(entries), kcg_facade_size);
    kmemcpy(entries, &candidate, sizeof(entries));
    for (u32 i = 0; i < KCG_MODULE_API_SLOTS; i++)
        if (!module_text_contains(r, entries[i]))
            return MODULE_INIT_FAILED;
    return 0;
}
static int kcg_detach(struct module_record *r)
{
    (void)r;
    /* Synchronous glyph reads retain no callbacks or external pointers. */
    kmemset(&candidate, 0, sizeof(candidate));
    return 1;
}
int kcg_module_load(void)
{
    if (kcg_handle.generation) return MODULE_BUSY;
    int rc = module_part_load(&kcg_request,
        &(struct module_lifecycle){.start = kcg_start, .detach = kcg_detach},
        0, &kcg_handle);
    module_part_log("KCG", rc);
    kprintf(KLOG_ATTR, "[KCG] cache=%u\n", KCG_ROM_CACHE_BYTES);
    if (rc) kprintf(KLOG_ATTR, "[KCG] ROM stub; TVRAM CUI retained\n");
    return rc;
}
