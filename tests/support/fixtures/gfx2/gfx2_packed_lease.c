#include "../fail.h"
#include "mode_endpoint.h"
#include "lease_endpoint.h"
#include "expected_red.h"

struct gfx2_adapter *gfx2_active(void) { return &adapter; }

static u32 token_at_publication, pte_at_publication, leases_at_publication;
static int restore_calls, restores_at_publication;
static const GfxMode old_mode = {.hw_mode = 1, .width = 640, .height = 400};
static GfxBackend old_v1 = {.selected_mode = &old_mode};

static int observe_issue(const GFX2_ModeInfo *mode, const struct gfx2_surf *scan)
{
    if (mode->id == 1 && scan->sid == OLD_SCAN) ++restore_calls;
    return 0;
}
static void observe_publication(void)
{
    token_at_publication = space.leases[0].token;
    pte_at_publication = ptes[0];
    leases_at_publication = ledger_surfaces[0].lease_count;
    restores_at_publication = restore_calls;
}

static int trial(void)
{
    init_scans();
    adapter.v1 = &old_v1;
    gfx2_surfs[OLD_SCAN].flags = GFX2_SF_ALIAS;
    gfx2_surfs[OLD_SCAN].role = GFX2_ROLE_DISPLAY;
    mode_issue = observe_issue;
    init_record(0, LEDGER_SF_CIRRUS, LEDGER_ROLE_DISPLAY, 7);
    struct surface_ref ref = {0, 7};
    struct lease_authority auth = {space.owner, LEDGER_SF_CIRRUS, LEDGER_ROLE_DISPLAY};
    struct lease_view view;
    if (lease_acquire(&space, &auth, &ref, 1, LEDGER_PERM_RW, &view) ||
        !view.token || !ptes[0]) FAIL("probe exit 1");
    const u32 old_pte = ptes[0];
    adapter.restore_on_leave = 1;
    scan_changed = observe_publication;

    /* Fail before hardware issue while the old token is still live. */
    wait_rc = OS32_ERR_NOSPC;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) != OS32_ERR_NOSPC || issues || publications ||
        unmaps || space.leases[0].token != view.token || ptes[0] != old_pte ||
        !adapter.restore_on_leave || ledger_surfaces[0].lease_count != 1) FAIL("reservation preserves live lease");
    wait_rc = 0;
    if (gfx2_mode_set(0, 0, 1, 2, NEXT_SCAN) || issues != 1 || publications != 1 ||
        adapter.head[0].scan_sid != NEXT_SCAN || restores_at_publication) FAIL("single mode issue scan");
    if (token_at_publication != view.token || pte_at_publication != old_pte ||
        leases_at_publication != 1 || unmaps) FAIL("old lease at publication");
    EXPECTED_RED("K1c packed grant: product publishes with old DISPLAY token and PTE live");

    if (lease_release(&space, view.token) || space.leases[0].token || ptes[0] ||
        ledger_surfaces[0].lease_count || unmaps != 1 || issues != 2 || publications != 2 ||
        adapter.head[0].scan_sid != OLD_SCAN ||
        gfx2_active()->restore_on_leave || restore_calls != 1) FAIL("single mode issue");
    EXPECTED_RED("K1c packed grant: releasing final old DISPLAY invokes normal restore");
    return 0;
}

void _start(void)
{
    int rc = trial();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
