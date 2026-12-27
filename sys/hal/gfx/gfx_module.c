/* Display modules start synchronously. Registration keeps their tables resident. */
#include "gfx_module.h"
#include "v2/gfx2_int.h"
#include "kprintf.h"

static struct gfx_module *loading;

int gfx_module_in_ro(const struct module_record *r, const void *p, u32 bytes)
{
    u32 a = (u32)(uptr)p;
    return a >= r->ro && bytes <= r->ro_size && a - r->ro <= r->ro_size - bytes;
}

static int v1_valid(const struct module_record *r, const GfxBackend *b)
{
#define REQUIRED(fn) if (!module_text_contains(r, (u32)(uptr)(fn))) return 0
#define OPTIONAL(fn) if ((fn) && !module_text_contains(r, (u32)(uptr)(fn))) return 0
    REQUIRED(b->probe);
    REQUIRED(b->init);
    REQUIRED(b->child_defaults);
    REQUIRED(b->query);
    REQUIRED(b->shutdown);
    REQUIRED(b->present_rect);
    REQUIRED(b->set_palette);
    REQUIRED(b->enter);
    REQUIRED(b->leave);
    OPTIONAL(b->prepare);
    OPTIONAL(b->fill_rect);
    OPTIONAL(b->blit);
    OPTIONAL(b->fill_rop);
    OPTIONAL(b->put);
    OPTIONAL(b->mono);
    OPTIONAL(b->get);
    OPTIONAL(b->shadow_fill_rect);
    OPTIONAL(b->shadow_blit);
    OPTIONAL(b->set_mode);
    OPTIONAL(b->dpms);
    OPTIONAL(b->cursor_image);
    OPTIONAL(b->cursor_move);
    OPTIONAL(b->cursor_show);
    OPTIONAL(b->vsync);
    OPTIONAL(b->page_flip);
    OPTIONAL(b->gamma);
    OPTIONAL(b->osri_show);
    OPTIONAL(b->native_release);
    OPTIONAL(b->direct_ok);
    const GfxDirectOps *d = b->direct_ops;
    if (d) {
        if (!gfx_module_in_ro(r, d, sizeof(*d))) return 0;
        OPTIONAL(d->fill_rect);
        OPTIONAL(d->blit);
        OPTIONAL(d->fill_rop);
        OPTIONAL(d->put);
        OPTIONAL(d->mono);
        OPTIONAL(d->get);
    }
#undef OPTIONAL
#undef REQUIRED
    return 1;
}

void gfx_module_withdraw(struct gfx_module *m)
{
    *m->backend = (GfxBackend)GFX_BACKEND_ABSENT;
    if (m->registered) {
        module_ref_release(m->handle, MODULE_REF_REGISTRATION);
        m->registered = false;
    }
}

static int start(struct module_record *r, u32 entry, u32 *exports)
{
    struct gfx_module *m = loading;
    GfxBackend *b = &m->candidate;
    int (*init)(GfxBackend *, const void *) = (int (*)(GfxBackend *, const void *))(uptr)entry;
    int rc = init(b, m->context);
    if (rc) {
        kprintf(KLOG_ATTR, "[gfx] module init rc=%d\n", rc);
        return rc;
    }
    if (!v1_valid(r, b)) return MODULE_INIT_FAILED;
    if (b->v2 && (!gfx_module_in_ro(r, b->v2, sizeof(*b->v2)) ||
                  gfx2_backend_check(b->v2, r))) return MODULE_INIT_FAILED;
    b->v2_mod = r;
    if (!module_ref_acquire(m->handle, r->owner, MODULE_REF_REGISTRATION, 0))
        return MODULE_INIT_FAILED;
    m->registered = true;
    if (m->started) rc = m->started(r, exports);
    if (rc) gfx_module_withdraw(m);
    return rc;
}

int gfx_module_load(struct gfx_module *m, const struct module_request *q)
{
    if (m->handle.generation) return MODULE_BUSY;
    struct module_request request = *q;
    request.lifecycle.start = start;
    int rc = module_load(&request, &m->handle);
    if (rc) return rc;
    loading = m;
    rc = module_start(m->handle);
    loading = NULL;
    if (rc) return rc;
    if (!module_exports(m->handle)) return MODULE_INIT_FAILED;
    *m->backend = m->candidate;
    return 0;
}
