/* Shared display policy. Each platform supplies a nonempty table ending in its initial fallback. */
#include "display_provider.h"
#include "sys/hal/gfx/v2/gfx2_int.h"
#include "pgalloc.h"
#include "kstring.h"
#include "kprintf.h"

static GfxBackend *fallback_backend = DISPLAY_FALLBACK_BACKEND;

GfxBackend *display_provider_fallback(void) { return fallback_backend; }
void display_provider_set_fallback(GfxBackend *be) { fallback_backend = be; }

const struct gfx_provider *display_provider_for(const GfxBackend *be)
{
    for (u32 i = 0; be && i < display_table_count; i++)
        if (display_table[i].v1 == be) return &display_table[i];
    return NULL;
}

u32 display_provider_ledger(const GfxBackend *be)
{
    const struct gfx_provider *device = display_provider_for(be);
    return device ? device->kind : 0;
}

const struct gfx_provider *display_provider_by_kind(u32 kind)
{
    for (u32 i = 0; i < display_table_count; i++)
        if (display_table[i].v1 && display_table[i].kind == kind) return &display_table[i];
    return NULL;
}

int display_provider_bundle_ok(u32 role, u32 kind)
{
    const struct gfx_provider *p = display_provider_by_kind(kind);
    return p && p->bundle_role && role == p->bundle_role;
}

int display_provider_client_before_init(const GfxBackend *be)
{
    const struct gfx_provider *p = display_provider_for(be);
    return p && p->client_before_init;
}

static int backend_pref;

int display_provider_preference(void) { return backend_pref; }

void gfx_set_backend_pref(int pref)
{
    backend_pref = display_provider_by_kind(pref) ? pref : GFX_PREF_AUTO;
}

int display_provider_pref_named(const char *name)
{
    for (u32 i = 0; name && i < display_table_count; i++) {
        const struct gfx_provider *p = &display_table[i];
        if (p->v1 && !kstrcmp(name, p->driver)) return p->kind;
    }
    return GFX_PREF_AUTO;
}

int display_surfaces_ready(u32 kind)
{
    return ledger_surface_find(kind, LEDGER_ROLE_DISPLAY) &&
           ledger_surface_find(kind, LEDGER_ROLE_CLIENT);
}

u32 display_provider_key(const GfxBackend *be)
{
    const struct gfx_provider *p = display_provider_for(be);
    if (!p) return 0;
    if (p->key) return p->key();
    return display_surfaces_ready(p->kind) ? LEDGER_OWNER_GFX : 0;
}

void display_provider_cancel(GfxBackend *be)
{
    const struct gfx_provider *p = display_provider_for(be);
    if (p && p->cancel) p->cancel();
}

int display_provider_initialized(GfxBackend *be)
{
    const struct gfx_provider *p = display_provider_for(be);
    if (!p) return 0;
    if (p->init_by_query) return be->query && be->query(NULL);
    return !be->probe || be->probe();
}

int display_provider_probe(GfxBackend *be)
{
    if (!be) return 0;
    if (be->prepare) be->prepare();
    if (!be->modes || !be->probe) return 0;
    return be->probe();
}

int display_provider_register_selected(const struct gfx_provider *device)
{
    if (!device) return 0;
    int rc = gfx2_adapter_register(device, GFX2_AF_ACTIVE);
    static int enumerated;
    if (!rc && !enumerated) {
        enumerated = 1;
        for (u32 i = 0; i < display_table_count; i++) {
            const struct gfx_provider *other = &display_table[i];
            GfxBackend *be = other->v1;
            if (!be || other == device || (!other->auto_probe && i + 1 != display_table_count))
                continue;
            if (display_provider_key(be) && be->modes && be->probe)
                (void)gfx2_adapter_register(other, 0);
        }
    }
    return rc == OS32_ERR_NOSYS ? 0 : rc;
}

int display_provider_select(int pref, int legacy200, GfxBackend *only, display_try_fn try_one)
{
    if (only) return try_one(only, legacy200);
    const struct gfx_provider *fallback = &display_table[display_table_count - 1];
    for (const struct gfx_provider *p = display_table; p < fallback; p++) {
        if (!p->v1 || (pref ? p->kind != (u32)pref : !p->auto_probe)) continue;
        int rc = try_one(p->v1, legacy200);
        if (!rc || rc == OS32_ERR_BUSY) return rc;
        if (pref)
            kprintf(KLOG_ATTR, "[gfx] %s stage=select rc=%d -> %s\n", p->driver, rc, fallback->driver);
    }
    return try_one(fallback->v1, legacy200);
}

void display_provider_load_modules(void)
{
    for (u32 i = 0; i < display_table_count; i++) {
        const struct gfx_provider *p = &display_table[i];
        if (p->v1 && p->load && (p->auto_probe || p->kind == (u32)backend_pref))
            (void)p->load();
    }
}
