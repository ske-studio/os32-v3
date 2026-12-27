#define GFX2_REAL_BIND
#define GFX2_REAL_POLICY
#include "../fail.h"
#include "mode_endpoint.h"
#include "surface_endpoint.h"
#include "expected_red.h"

int gfx2_fence_query(u32 adapter, u32 *completed, u32 *failed) { return 0; }
static const struct gfx_provider providers[] = {
    { .v1 = &packed_v1, .kind = LEDGER_SF_PC98, .bundle_role = LEDGER_ROLE_DISPLAY }
};
const struct gfx_provider *const display_table = providers;
const u32 display_table_count = 1;

struct gfx2_adapter *gfx2_active(void) { return &adapter; }
/* The linked bind entries are never reached: no head owns a DRAW binding. */
void *kzalloc(u32 bytes) { __builtin_trap(); }
void kfree(void *p) { __builtin_trap(); }
void *kmemset(void *dst, int value, u32 n) { __builtin_trap(); }

static const struct gfx2_rect dirty = {1, 2, 3, 4};
static u32 alias_calls, alias_budget, sid_at_alias, grants_at_alias;
static u32 tick;
static int restore_alias(void)
{
    const u32 end = 200250;
    ++alias_calls;
    sid_at_alias = adapter.head[0].scan_sid;
    grants_at_alias = 0;
    struct surface_query_result out;
    if (!surface_api_query(LEDGER_ROLE_DISPLAY, &out) && out.count == 4)
        grants_at_alias |= 1;
    if (!surface_api_query(LEDGER_ROLE_CLIENT, &out) && out.count == 1)
        grants_at_alias |= 2;
    alias_budget = end - tick;
    tick += alias_budget;
    return OS32_ERR_TIMEOUT;
}

static int bound_lease(void)
{
    static const struct surface_ref display[] = {{1, 7}, {2, 7}, {3, 7}, {4, 7}};
    static const struct surface_ref client = {0, 7};
    struct surface_lease_result out;
    unsigned char *bytes = (unsigned char *)&out;
    for (u32 i = 0; i < sizeof(out); ++i) bytes[i] = 0xa5;
    struct gfx2_binding *binding = &adapter.head[0].binding;
    binding->alias = &gfx2_surfs[PARENT_SCAN];
    binding->generation = adapter.gen;
    if (surface_api_bundle(LEDGER_ROLE_DISPLAY, display, 4, LEDGER_PERM_RW, &out) != OS32_ERR_BUSY ||
        maps || unmaps) FAIL("bound DISPLAY bundle is BUSY without a lease");
    for (u32 i = 0; i < sizeof(out); ++i)
        if (bytes[i] != 0xa5) FAIL("bound DISPLAY bundle is BUSY without a lease (bytes)");
    for (u32 i = 0; i < MEM_LEASE_MAX; ++i)
        if (space.leases[i].token) FAIL("bound DISPLAY bundle is BUSY without a lease (token)");
    for (u32 i = 1; i <= 4; ++i)
        if (ledger_surfaces[i].lease_count) FAIL("bound DISPLAY bundle is BUSY without a lease (count)");

    struct lease_view view;
    if (surface_api_lease(LEDGER_ROLE_CLIENT, &client, LEDGER_PERM_RW, &view) ||
        view.token != 1 || maps != 1 || surface_api_unlease(view.token)) FAIL("bound DISPLAY bundle is BUSY without a lease (single)");
    binding->alias = NULL;
    if (surface_api_bundle(LEDGER_ROLE_DISPLAY, display, 4, LEDGER_PERM_RW, &out) ||
        out.count != 4 || out.views[0].token != 2 || maps != 5) FAIL("bound DISPLAY bundle is BUSY without a lease (batch)");
    for (u32 i = 0; i < out.count; ++i)
        if (surface_api_unlease(out.views[i].token)) FAIL("bound DISPLAY bundle is BUSY without a lease (unlease)");
    return 0;
}

static int trial(void)
{
    init_scans();
    init_planar_records();
    gfx2_surfs[OLD_SCAN].dirty = dirty;
    if (gfx2_mode_set(0, 0, 1, 1, OLD_SCAN)) FAIL("probe exit 1");
    /* A failure before the endpoint is reached leaves the old head intact. */
    wait_rc = OS32_ERR_TIMEOUT;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) != OS32_ERR_TIMEOUT ||
        issues != 1 || publications != 1 || adapter.head[0].scan_sid != OLD_SCAN) FAIL("pre-issue rejection preserves head");

    wait_rc = 0;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) || adapter.head[0].scan_sid != NEXT_SCAN) FAIL("probe exit 3");
    adapter.be = &gfx2_v1_shim;
    bridge_rebind = restore_alias;
    tick = 195250;
    int rc = gfx2_mode_set(0, 0, 1, 1, OLD_SCAN);
    if (alias_calls != 1 || role_reinits != 1 || tick != 200250 || alias_budget != 5000) FAIL("alias failure publication");
    if (rc || sid_at_alias != OLD_SCAN || grants_at_alias != 3 ||
        adapter.head[0].scan_sid != OLD_SCAN || gfx2_surfs[OLD_SCAN].scan_ref != 1 ||
        gfx2_surfs[NEXT_SCAN].scan_ref || publications != 3 || issues != 3) FAIL("alias failure publication (references)");
    if (gfx2_surfs[OLD_SCAN].dirty.x != dirty.x || gfx2_surfs[OLD_SCAN].dirty.y != dirty.y ||
        gfx2_surfs[OLD_SCAN].dirty.w != dirty.w || gfx2_surfs[OLD_SCAN].dirty.h != dirty.h) FAIL("parent dirty");
    EXPECTED_RED("K1a/K1c alias: restore publishes head and old CLIENT/DISPLAY before failing rebind");

    GFX2_SessionInfo session = {.lease_count = 23};
    if (gfx2_session_info(0, &session) || session.owner_app != 1 ||
        session.adapter_gen != adapter.gen || session.display_fmt != GFX2_FMT_INDEX8 ||
        session.colors != 256 || session.lease_count != 240 ||
        gfx2_present_draw(0, 0, 0, 0, 640, 400) != OS32_ERR_STALE) FAIL("session and unbound DRAW");
    return bound_lease();
}

void _start(void)
{
    int rc = trial();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}

/* The wrapped bind never allocates a layer. */
struct gfx2_adapter gfx2_adapters[GFX2_MAX_ADAPTERS];
u32 pgalloc_limit_pfn(void) { __builtin_trap(); }
int pgalloc_alloc_n_owner(u32 owner, int n, u32 first, u32 end, u32 flags, u32 *pfn)
{ __builtin_trap(); }
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { __builtin_trap(); }
