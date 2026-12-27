/* HAL v2 adapter registry (HAL_V2_DESIGN §11-7, C1). */
#include "gfx2_int.h"
#include "display_provider.h"
#include "module_runtime.h"
#include "redir_access.h"
#include "kprintf.h"
#include "app_ids.h"

struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
u32 gfx2_quar_owner;
static u8 heap_retry[GFX2_MAX_ADAPTERS];
static int quar_warned, heap_warned;

static struct gfx2_adapter *adapter_by_provider(const struct gfx_provider *device)
{
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++)
        if (device && gfx2_adapters[i].provider == device) return &gfx2_adapters[i];
    return NULL;
}

struct gfx2_adapter *gfx2_adapter_get(u32 index)
{
    if (index >= GFX2_MAX_ADAPTERS || !gfx2_adapters[index].v1) return NULL;
    return &gfx2_adapters[index];
}

int gfx2_adapter_gen(u32 index, u32 *gen)
{
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    if (!a || !gen) return OS32_ERR_INVAL;
    *gen = a->gen;
    return 0;
}

struct gfx2_adapter *gfx2_active(void)
{
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++)
        if (gfx2_adapters[i].flags & GFX2_AF_ACTIVE) return &gfx2_adapters[i];
    return NULL;
}

int gfx2_backend_check(const GfxBackendV2 *be, const struct module_record *mod)
{
    if (be->abi != GFX_HAL2_ABI) return OS32_ERR_INVAL;
#define CHECK_HOOK(hook) do { \
    if (!be->hook) return OS32_ERR_INVAL; \
    if (mod && !module_text_contains(mod, (u32)(uptr)be->hook)) return OS32_ERR_INVAL; \
} while (0)
    CHECK_HOOK(caps);
    CHECK_HOOK(check);
    CHECK_HOOK(heap_range);
    CHECK_HOOK(alloc);
    CHECK_HOOK(release);
    CHECK_HOOK(kva);
    CHECK_HOOK(gart_bind);
    CHECK_HOOK(gart_unbind);
    CHECK_HOOK(emit);
    CHECK_HOOK(readback);
    CHECK_HOOK(kick);
    CHECK_HOOK(fence_emit);
    CHECK_HOOK(fence_state);
    CHECK_HOOK(fence_wait);
    CHECK_HOOK(enum_head);
    CHECK_HOOK(enum_conn);
    CHECK_HOOK(enum_mode);
    CHECK_HOOK(edid);
    CHECK_HOOK(mode_set);
    CHECK_HOOK(flip);
    CHECK_HOOK(flip_done);
    CHECK_HOOK(vblank_wait);
    CHECK_HOOK(palette);
    CHECK_HOOK(gamma);
    CHECK_HOOK(cursor_image);
    CHECK_HOOK(cursor_move);
    CHECK_HOOK(cursor_show);
    CHECK_HOOK(dpms);
    CHECK_HOOK(stop);
#undef CHECK_HOOK
    return 0;
}

/* Retry only an empty heap left by failure; repeated init preserves allocations. */
static void adapter_heap_init(struct gfx2_adapter *a)
{
    u32 base = 0, size = 0, phys = 0;
    for (u32 i = 0; i < GFX2_MAX_SURFACES; ++i) {
        const struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->adapter == a->index && s->state != GFX2_ST_FREE &&
            !(s->flags & GFX2_SF_ALIAS) && s->pool == GFX2_POOL_VRAM) return;
    }
    int rc = a->be->heap_range(a->ctx, &base, &size, &phys);
    if (!rc) rc = gfx2_heap_init(&a->heap, base, size);
    heap_retry[a->index] = rc != 0;
    if (rc) {
        phys = 0;
        (void)gfx2_heap_init(&a->heap, 0, 0);
        if (!heap_warned) {
            heap_warned = 1;
            kprintf(KLOG_ATTR, "[gfx2] heap unavailable; using empty heap\n");
        }
    }
    a->vram_phys = phys;
}

int gfx2_adapter_register(const struct gfx_provider *device, u32 flags)
{
    struct gfx2_adapter *a;
    const GfxBackendV2 *be;
    int rebound;
    if (!device || !device->v1 || !device->kind ||
        (flags & ~(GFX2_AF_ACTIVE | GFX2_AF_ONBOARD))) return OS32_ERR_INVAL;
    GfxBackend *v1 = device->v1;
    const struct native_ops *ops = v1->native_ops;
    if (ops && (!ops->native_mode || !ops->bind_screen || !ops->check_native ||
                !ops->run_native || !ops->rows || !ops->present || !ops->front_row || !v1->native_release))
        return OS32_ERR_INVAL;
    be = v1->v2 ? v1->v2 : device->software_ops;
    if (!be) return OS32_ERR_INVAL;
    if (v1->v2 && gfx2_backend_check(be, v1->v2_mod)) return OS32_ERR_INVAL;
    a = adapter_by_provider(device);
    if (a && a->be != be && a->be != &gfx2_lost_be)
        return OS32_ERR_INVAL;
    if (!a) {
        for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++) {
            if (!gfx2_adapters[i].v1) { a = &gfx2_adapters[i]; break; }
        }
        if (!a) return OS32_ERR_FULL;
    }
    /* All rejecting checks precede the first shared-state change. */
    if (!gfx2_quar_owner &&
        !ledger_owner_new(LEDGER_KIND_MODULE, 0, "gfx2-quar", &gfx2_quar_owner) &&
        !quar_warned) {
        quar_warned = 1;
        kprintf(KLOG_ATTR, "[gfx2] quarantine owner unavailable\n");
    }
    if (!a->v1) {
        a->index = (u32)(a - gfx2_adapters);
        a->gen = 1;
        a->provider = device;
        a->v1 = v1;
        a->kind = device->kind;
        a->flags = flags & GFX2_AF_ONBOARD;
    }
    rebound = a->be != be;
    if (rebound) {
        a->be = be;
        a->ctx = v1->v2 ? be->ctx : a;
        heap_retry[a->index] = 1;
    }
    if (heap_retry[a->index]) adapter_heap_init(a);
    if (rebound) gfx2_caps_refresh(a);
    a->heads = a->caps.heads < 2 ? a->caps.heads : 2;
    if (flags & GFX2_AF_ACTIVE) {
        if (a->state != GFX2_AD_OK &&
            (a->state != GFX2_AD_LOST_HELD || !a->be->stop(a->ctx)))
            gfx2_adapter_recovered(a);
        return gfx2_adapter_activate(a);
    }
    return 0;
}

static int detach_stopped_heads(struct gfx2_adapter *a, bool stop)
{
    int rc = stop && a->provider && a->provider->stop_before_detach ? a->be->stop(a->ctx) : 0;
    if (rc) {
        gfx2_adapter_lost(a, 1);
        return rc;
    }
    if (a->state != GFX2_AD_LOST_HELD)
        for (u32 h = 0; h < a->heads; h++) gfx2_head_detach(a, h);
    return 0;
}

void gfx2_detach_stopped_heads(struct gfx2_adapter *a)
{
    int rc = detach_stopped_heads(a, true);
    if (rc)
        kprintf(KLOG_ATTR, "[gfx2] adapter %u stop rc=%d, retaining surfaces\n", a->index, rc);
}

int gfx2_adapter_activate(struct gfx2_adapter *a)
{
    struct gfx2_adapter *old = gfx2_active();
    int stop_rc = 0;
    if (old && old != a) {
        u32 gen = old->gen;
        old->flags &= ~GFX2_AF_ACTIVE;
        bool held = old->v1 == g_backend && devres_current() &&
                    devres_current() == display_provider_key(old->v1);
        if (held) gfx2_prop_before_stop(old);
        if (held && old->provider && old->provider->shutdown_on_switch && old->v1->shutdown) old->v1->shutdown();
        stop_rc = detach_stopped_heads(old, held);
        old->gen = gen + 1;
        if (!old->gen) old->gen = 1;
    }
    a->flags |= GFX2_AF_ACTIVE;
    int rc = v1_bridge_rebind();
    if (rc) {
        a->flags &= ~GFX2_AF_ACTIVE;
        if (old) old->flags |= GFX2_AF_ACTIVE;
    }
    if (stop_rc)
        kprintf(KLOG_ATTR, "[gfx2] adapter %u stop rc=%d, switch rc=%d, retaining surfaces\n",
                old->index, stop_rc, rc);
    return rc;
}

int gfx2_adapter_unregister(GfxBackend *v1)
{
    struct gfx2_adapter *a = adapter_by_provider(display_provider_for(v1));
    if (!a) return 0;
    if (a->be == &gfx2_lost_be) return a->state == GFX2_AD_LOST_HELD ? OS32_ERR_IO : 0;
    gfx2_adapter_lost(a, 0);
    for (u32 h = 0; h < a->heads; h++) {
        gfx2_binding_invalidate(&a->head[h].binding);
        gfx2_binding_release(a, &a->head[h].binding);
    }
    if (a->state == GFX2_AD_LOST) gfx2_fence_drain_stopped(a);
    a->be = &gfx2_lost_be;
    a->ctx = a;
    return a->state == GFX2_AD_LOST_HELD ? OS32_ERR_IO : 0;
}

static const struct gfx2_caller wm = { .app_id = APP_ID_SHELL, .owner = LEDGER_OWNER_GSHELL };
static const struct gfx2_caller *wm_caller;

void gfx2_wm_enter(int active)
{
    wm_caller = active ? &wm : NULL;
}

int gfx2_caller_get(struct gfx2_caller *c)
{
    struct caller_access caller;
    if (!c) return OS32_ERR_INVAL;
    if (wm_caller) {
        *c = *wm_caller;
        return 0;
    }
    if (!caller_access_get_user(&caller)) return OS32_ERR_INVAL;
    c->app_id = caller.app_id;
    c->as = caller.as;
    c->owner = caller.owner;
    return 0;
}

int gfx2_sync_publish(u32 kind, u32 head, GfxSyncCtx *ctx)
{
    const struct gfx_provider *device = display_provider_by_kind(kind);
    if (!device || !device->sync || head >= 2) return OS32_ERR_INVAL;
    device->sync[head] = ctx;
    return 0;
}

int gfx2_sync_get(const struct gfx2_adapter *a, u32 head, GfxSyncCtx **ctx, u32 *mode)
{
    *ctx = NULL;
    *mode = 0;
    if (!a || !a->provider || !a->provider->sync || head >= 2 ||
        !a->provider->sync[head]) return OS32_ERR_NOTFOUND;
    *ctx = a->provider->sync[head];
    *mode = (u32)gfxsync_mode(*ctx);
    return 0;
}
