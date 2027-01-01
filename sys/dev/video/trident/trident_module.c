#include "sys/dev/video/trident/trident_display.h"
#include "debug_probe.h"
#include "sys/hal/time/cpu_calibrate.h"
/* Resident loans and pin precede prepare/arm; no hardware initialization here. */
#include "trident_module.h"
#include "trident_imports.h"
#include "sys/kern/module/module_runtime.h"
#include "platform_module_pair.h"
#include "config.h"
#include "os32_generations.h"
#include "gfx_internal.h"
#include "sys/hal/gfx/gfx_module.h"
#include "sys/hal/gfx/gfx_emergency.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "sys/hal/gfx/gfx.h"
#include "kprintf.h"
#include "sys/kern/kstring.h"

extern const u32 trident_kexports[];
extern const struct module_symbol_contract trident_import_contracts[], trident_export_contracts[];
/* F10's VGA DAC width, independent of the framebuffer pixel depth. */
#define TRI_MODULE_DAC_BITS 6u
static struct gfx_module mod;
static bool armed;
static u32 restore_entry;
static const struct TridentDiagnosticOps *diagnostic_candidate, *diagnostic_slot;
const struct TridentDiagnosticOps *trident_diagnostic_ops(void)
{
    return diagnostic_slot;
}
GfxBackend gfx_backend_trident = GFX_BACKEND_ABSENT;
static int arm(int (*restore)(void *), void *opaque, u32 owner)
{
    if (!mod.registered || (u32)(uptr)restore != restore_entry) return TRI_E_STATE;
    int rc = gfx_arm_emergency(restore, opaque, owner);
    if (!rc) armed = true;
    return rc;
}
static int display_owner(void) { return (int)gfx_screen_owner(); }
static TridentModuleContext context = {
    .backend=&mod.candidate, .counters=&gfx_counters, .arm=arm,
    .height=&gfx_current_height, .flip=&gfx_flip_enabled, .page=&gfx_display_page,
    .display_owner=display_owner, .size=TRIDENT_MODULE_CONTEXT_SIZE,
    .diagnostic_out=&diagnostic_candidate
};
/* The runtime retains RO separately, but modes and the production device
 * live in DATA/BSS. The body allocation excludes the container prefix. */
static int resident_data(const struct module_record *r, const void *p, u32 bytes)
{
    u32 a = (u32)(uptr)p;
    if (r->prefix_pages > r->pages) return 0;
    u32 size = (r->pages - r->prefix_pages) * MODULE_PAGE_SIZE;
    return a >= r->ro && a >= r->base && bytes <= size &&
           a - r->base <= size - bytes;
}
static int modes_valid(const struct module_record *r, bool prepared)
{
    if (!mod.candidate.mode_count || mod.candidate.mode_count > TRI_MODE_COUNT ||
        mod.candidate.default_mode >= mod.candidate.mode_count ||
        !resident_data(r, mod.candidate.modes, mod.candidate.mode_count * sizeof(GfxMode)))
        return 0;
    if (mod.candidate.selected_mode) {
        u32 selected = (u32)(uptr)mod.candidate.selected_mode;
        u32 first = (u32)(uptr)mod.candidate.modes;
        if (selected < first || (selected - first) % sizeof(GfxMode) ||
            (selected - first) / sizeof(GfxMode) >= mod.candidate.mode_count) return 0;
    }
    const struct trident_resources *res = context.resources;
    for (u32 i = 0; i < mod.candidate.mode_count; ++i) {
        const GfxMode *m = &mod.candidate.modes[i];
        u32 cpp;
        switch (m->format) {
        case GFX_FMT_PACKED8: cpp = 1; break;
        case GFX_FMT_RGB565: cpp = 2; break;
        case GFX_FMT_XRGB8888: cpp = 4; break;
        default: return 0;
        }
        /* F10 publishes the six-bit VGA DAC and packed byte pitches. */
        if (!m->width || !m->height || m->dac_bits != TRI_MODULE_DAC_BITS || m->reserved ||
            m->pitch < (u32)m->width * cpp || m->pitch % cpp ||
            m->pitch > res->mapped_bytes / m->height ||
            m->pitch > res->decode_bytes / m->height) return 0;
    }
    const GfxMode *selected = gfx_backend_mode(&mod.candidate);
    /* F10 keeps the legacy BB marker; the mode format carries the depth. */
    if (mod.candidate.bb_pitch != selected->pitch || mod.candidate.bb_format != GFX_BB_PACKED8)
        return 0;
    if (!prepared && !mod.candidate.bb_base && !mod.candidate.bb_size) return 1;
    return mod.candidate.bb_base == res->client && mod.candidate.bb_size == res->client_bytes &&
           mod.candidate.bb_base && selected->pitch <= mod.candidate.bb_size / selected->height &&
           (!res->client_surface.pitch || res->client_surface.pitch == selected->pitch);
}
static int diagnostics_valid(const struct module_record *r)
{
    const struct TridentDiagnosticOps *d = diagnostic_candidate;
    if (!d) return 1; /* Optional diagnostics do not gate display startup. */
    if (!gfx_module_in_ro(r, d, sizeof(*d)) ||
        d->version != TRIDENT_DIAGNOSTIC_OPS_VERSION ||
        d->size != TRIDENT_DIAGNOSTIC_OPS_SIZE ||
        !resident_data(r, d->context, sizeof(*d->context))) return 0;
    const u32 entries[] = {
        (u32)(uptr)d->set_mode, (u32)(uptr)d->dpms,
        (u32)(uptr)d->cursor_image, (u32)(uptr)d->cursor_move,
        (u32)(uptr)d->cursor_show, (u32)(uptr)d->sync,
        (u32)(uptr)d->clear_sync, (u32)(uptr)d->copy_direction,
        (u32)(uptr)d->line_setup, (u32)(uptr)d->fill,
        (u32)(uptr)d->copy, (u32)(uptr)d->pattern,
        (u32)(uptr)d->line, (u32)(uptr)d->pattern_upload,
        (u32)(uptr)d->video_query, (u32)(uptr)d->video_put,
        (u32)(uptr)d->video_set_key, (u32)(uptr)d->video_stop,
        (u32)(uptr)d->poll, (u32)(uptr)d->video_surface_alloc,
        (u32)(uptr)d->video_surface_display, (u32)(uptr)d->video_surface_stop,
        (u32)(uptr)d->video_surface_free, (u32)(uptr)d->present, (u32)(uptr)d->set_present, (u32)(uptr)d->clear_present
    };
    for (u32 i = 0; i < sizeof(entries)/sizeof(entries[0]); ++i)
        if (entries[i] && !module_text_contains(r, entries[i])) return 0;
    return 1;
}
static int started(struct module_record *r, u32 *exports)
{
    if (!gfx_module_in_ro(r, mod.candidate.name, sizeof("trident")) || !modes_valid(r, false))
        return MODULE_INIT_FAILED;
    if (kstrcmp(mod.candidate.name, "trident")) return MODULE_INIT_FAILED;
    restore_entry = exports[3];
    const struct probe_decl *probe_table = 0;
    u32 probe_count = 0;
    if (!module_text_contains(r, exports[4])) return MODULE_INIT_FAILED;
    probe_get_decls_fn get_decls = (probe_get_decls_fn)(uptr)exports[4];
    if (get_decls(&probe_table, &probe_count) ||
        debug_probe_register(mod.handle, probe_table, probe_count)) return MODULE_INIT_FAILED;
    int (*prepare)(void) = (int (*)(void))(uptr)exports[2];
    int rc = prepare(); /* real bind and descriptor checks, no indexed access */
    if (!rc && (!modes_valid(r, true) || !diagnostics_valid(r))) rc = MODULE_INIT_FAILED;
    if (!rc) {
        diagnostic_slot = diagnostic_candidate;
        return 0;
    }
    kprintf(KLOG_ATTR, "[trident] stage=prepare rc=%d\n", rc);
    return rc;
}

static struct gfx_module mod = {
    .backend = &gfx_backend_trident, .context = &context, .started = started
};

static int detach(struct module_record *r)
{
    (void)r;
    if (debug_probe_unregister(mod.handle)) return 0;
    if (armed) return 0;
    gfx2_adapter_unregister(&gfx_backend_trident);
    diagnostic_candidate = diagnostic_slot = NULL;
    gfx_module_withdraw(&mod);
    return trident_resources_rollback(false) == 0;
}
int trident_module_load(void)
{
    if (mod.handle.generation) return MODULE_BUSY;
    diagnostic_candidate = diagnostic_slot = NULL;
    context.resources = trident_resources_get();
    if (!context.resources) {
        kprintf(KLOG_ATTR, "[trident] stage=resources rc=%d\n", TRI_E_RESOURCE);
        return TRI_E_RESOURCE;
    }
    context.declared = gfx_monitor_declared();
    context.write_gap_lpt = cpu_loops_per_tick();
    u32 pair = 0;
    int pair_valid = platform_module_pair(&pair);
    const struct module_request request = {
        .path=SYS_TRIDENT_MOD, .name="trident",
        .policy={KAPI_VERSION, OS32_MEMORY_LAYOUT_GENERATION, TRIDENT_MODULE_ABI_GEN,
            pair, TRIDENT_MODULE_OPS_VERSION, pair_valid,
            TRIDENT_IMPORT_COUNT, trident_import_contracts, trident_export_contracts,
            MODULE_ID_TRIDENT},
        .imports=trident_kexports, .lifecycle={.detach=detach}
    };
    int rc = gfx_module_load(&mod, &request);
    if (!rc) context.backend = &gfx_backend_trident;
    else diagnostic_candidate = diagnostic_slot = NULL;
    kprintf(KLOG_ATTR, "[trident] stage=module rc=%d pair=%08x pinned=%d\n", rc, pair, mod.registered);
    return rc;
}
