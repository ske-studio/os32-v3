/* Reuse the ABI-complete endpoint. Override the rebind callback to inject
 * failure in the preparation work that current activate performs last. */
#define _start registry_abi_probe
#define v1_bridge_rebind abi_probe_rebind
#include "../fail.h"
#include "gfx2_backend_reg.c"
#undef v1_bridge_rebind
int v1_bridge_rebind(void);
#undef _start
#include "sys/hal/gfx/v2/backend_reg.c"
#include "expected_red.h"
struct gfx2_surf *gfx2_find_alias(u32 a, u32 h, u32 role) { return NULL; }


struct query_endpoint { u32 calls, width; };
static struct query_endpoint old_video = {.width = 640}, new_video = {.width = 800};
static int preparation_fault, prepare_calls;
static u32 old_seen, new_seen, old_gen_at_prepare;

static int query(void *ctx, u32 head, GFX2_HeadInfo *out)
{
    struct query_endpoint *e = ctx;
    ++e->calls;
    *out = (GFX2_HeadInfo){.w = e->width};
    return 0;
}

int v1_bridge_rebind(void)
{
    if (!gfx2_adapter_get(1)) return 0;
    ++prepare_calls;
    struct gfx2_adapter *old = gfx2_adapter_get(0), *candidate = gfx2_adapter_get(1);
    GFX2_HeadInfo info;
    old_gen_at_prepare = old->gen;
    if (!gfx2_head_info(old->index, 0, &info)) old_seen = info.w;
    if (!gfx2_head_info(candidate->index, 0, &info)) new_seen = info.w;
    return preparation_fault;
}

static int trial(void)
{
    GfxBackendV2 next_ops = ops;
    next_ops.ctx = &new_video;
    next_ops.enum_head = query;
    ops.ctx = &old_video;
    ops.enum_head = query;
    GfxBackend next_v1 = {.v2 = &next_ops};
    struct gfx_provider next = *display_provider_for(&v1[0]);
    next.v1 = &next_v1;
    v1[0].v2 = &ops;
    v1[0].shutdown = shutdown;
    if (gfx2_adapter_register(display_provider_for(&v1[0]), GFX2_AF_ACTIVE)) FAIL("probe exit 1");

    struct gfx2_adapter *old = gfx2_active();
    old->head[0].scan_sid = 9;
    old->head[0].pend_sid = 17;
    u32 previous;
    if (gfx2_adapter_gen(old->index, &previous)) FAIL("probe exit 1 generation");
    GfxBackend saved_v1 = *old->v1;
    GfxBackendV2 saved_v2 = *old->be;
    next_ops.abi++;
    if (gfx2_adapter_register(&next, 0) != OS32_ERR_INVAL || gfx2_adapter_get(1) ||
        shutdowns || stop_calls || old->gen != previous ||
        old->head[0].scan_sid != 9 || old->head[0].pend_sid != 17) FAIL("probe exit 1 pending");
    next_ops.abi--;
    if (gfx2_adapter_register(&next, 0)) FAIL("probe exit 1 next");
    struct gfx2_adapter *candidate = gfx2_adapter_get(1);
    if (!candidate || candidate->be != &next_ops || candidate->ctx != &new_video) FAIL("probe exit 1 context");

    preparation_fault = OS32_ERR_NOSPC;
    if (gfx2_adapter_activate(candidate) != OS32_ERR_NOSPC || gfx2_active() != old ||
        prepare_calls != 1 || shutdowns != 1 || stop_calls != 1 ||
        old->gen != previous + 1 || old_gen_at_prepare != old->gen ||
        old->head[0].scan_sid || old->head[0].pend_sid ||
        __builtin_memcmp(old->v1, &saved_v1, sizeof(saved_v1)) ||
        __builtin_memcmp(old->be, &saved_v2, sizeof(saved_v2))) FAIL("old registration failure state");
    if (old_seen != 640 || new_seen != 800 || old_video.calls != 1 || new_video.calls != 1)
        FAIL("query endpoint identity");
    EXPECTED_RED("K1b candidate failure: rebind NOSPC after old shutdown/detach/gen update");
    EXPECTED_RED("K1b candidate query: old and new head callbacks both reachable during preparation");

    preparation_fault = 0;
    if (gfx2_adapter_activate(candidate) || gfx2_active() != candidate ||
        prepare_calls != 2 || shutdowns != 2) FAIL("replacement generation");
    u32 published;
    GFX2_HeadInfo info;
    if (gfx2_adapter_gen(candidate->index, &published) || published != previous ||
        gfx2_head_info(gfx2_active()->index, 0, &info) || info.w != 800 ||
        old_video.calls != 2 || new_video.calls != 3) FAIL("replacement generation (calls)");
    EXPECTED_RED("K1b candidate generation: active replacement keeps the original registration generation");
    if (failed) FAIL("probe exit 5");
    return 0;
}

int memcmp(const void *left, const void *right, unsigned int n)
{
    const u8 *a = left, *b = right;
    for (unsigned int i = 0; i < n; ++i) if (a[i] != b[i]) return a[i] - b[i];
    return 0;
}

void _start(void)
{
    int rc = trial();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
