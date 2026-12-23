#include "../fail.h"
#include "gfx2_v1_bridge.c"

/* Any storage return here violates the outstanding mapping. */
int gfx2_heap_free(struct gfx2_heap *heap, u32 off) { frees++; return 0; }
int gfx2_gart_free(struct gfx2_adapter *a, struct gfx2_surf *s) { frees++; return 0; }
int gfx2_sysmem_free(struct gfx2_surf *s) { frees++; return 0; }

static int revoke_failure(void)
{
    current = &spaces[0];
    current->owner = 7;
    current->generation = 1;
    cr3 = current->pd_phys = PAGE_SIZE;
    sync_mode = GFXSYNC_DIRECT;
    host_adapter.v1 = &backend;
    host_adapter.kind = FIXTURE_KIND_PEGC;
    host_adapter.heads = 1;
    host_adapter.flags = GFX2_AF_ACTIVE;
    ledger_surfaces[LEDGER_ROLE_DISPLAY] = (struct ledger_surface){
        .first = 0x100, .npages = 2, .width = 64, .height = 128, .pitch = 64,
        .format = GFX2_FMT_INDEX8, .backing = LEDGER_SB_VRAM
    };
    u32 sid, pitch, published = 0;
    void *va;
    if (v1_bridge_rebind() || gfx2_screen_surface(0, 0, GFX2_ROLE_DISPLAY, &sid) ||
        gfx2_lock(sid, 0, &va, &pitch) || allocated != 2) FAIL("locked alias setup");
    const u32 ptes[] = {pages[0], pages[1]};
    const u32 pte_attrs[] = {attrs[0], attrs[1]};
    if (!ptes[0] || !ptes[1] || !surf.staging) FAIL("locked alias setup (pages)");
    surf.staging[0] = 0x37;
    surf.staging[PAGE_SIZE] = 0x51;
    ledger_surfaces[LEDGER_ROLE_DISPLAY].width = 32;
    unmap_fail = 1;
    if (v1_bridge_rebind() != OS32_ERR_IO || unmap_calls != 1 || frees ||
        allocated != 2 || writes || surf.sid != sid || surf.w != 64 ||
        surf.map_as != current || !surf.staging) FAIL("failed mapping retained");
    if (gfx2_screen_surface(0, 0, GFX2_ROLE_DISPLAY, &published) != OS32_ERR_INVAL ||
        published) FAIL("revoke-only unlock");
    if (gfx2_lock(sid, 0, &va, &pitch) != OS32_ERR_STALE) FAIL("revoke-only unlock (lock)");
    current = &spaces[1];
    current->owner = 8;
    cr3 = current->pd_phys = 2 * PAGE_SIZE;
    if (gfx2_unlock(sid) != OS32_ERR_STALE || unmap_calls != 1) FAIL("revoke-only unlock (unlock)");
    if (allocated != 2 || frees || writes || pages[0] != ptes[0] || pages[1] != ptes[1] ||
        attrs[0] != pte_attrs[0] || attrs[1] != pte_attrs[1] ||
        staging_pages[0] != 0x37 || staging_pages[PAGE_SIZE] != 0x51) FAIL("revoke-only unlock (staging)");
    return 0;
}

void revoke_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(revoke_failure()));
    __builtin_unreachable();
}
