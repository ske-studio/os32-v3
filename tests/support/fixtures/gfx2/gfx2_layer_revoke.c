#include "gfx2_v1_bridge.c"

/* Any storage return here violates the outstanding mapping. */
int gfx2_heap_free(struct gfx2_heap *heap, u32 off) { frees++; return 0; }
int gfx2_gart_free(struct gfx2_adapter *a, struct gfx2_surf *s) { frees++; return 0; }
int gfx2_sysmem_free(struct gfx2_surf *s) { frees++; return 0; }

/* 5b keeps the failed mapping until its owner retries. Exercise unmap with
 * the mapping captured by the real lock while the base lacks that lookup. */
static int retry_saved(struct gfx2_surf *saved)
{
    if (current != saved->map_as) return OS32_ERR_STALE;
    return gfx2_unmap(saved);
}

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
        gfx2_lock(sid, 0, &va, &pitch) || allocated != 2) return 1;
    struct gfx2_surf saved = surf;
    ledger_surfaces[LEDGER_ROLE_DISPLAY].width = 32;
    unmap_fail = 1;
    int rc = v1_bridge_rebind();
    if (unmap_calls != 1 || frees || allocated != 2 || writes) return 2;
    int lookup = gfx2_screen_surface(0, 0, GFX2_ROLE_DISPLAY, &published);
    if (!rc && !lookup && published != sid && surf.w == 32 && !surf.map_as) {
        /* On the base the failed mapping is detached and a new sid published. */
        if (gfx2_unlock(sid) != OS32_ERR_STALE || writes) return 3;
        static const char msg[] = "XFAIL 5b: failed revoke published a new alias; owner retry unimplemented\n";
        __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(msg), "d"(sizeof(msg)-1) : "memory");
        if (gfx2_lock(sid, 0, &va, &pitch) != OS32_ERR_STALE) return 3;
        current = &spaces[1];
        current->owner = 8;
        cr3 = current->pd_phys = 2 * PAGE_SIZE;
        if (gfx2_unlock(sid) != OS32_ERR_STALE || !retry_saved(&saved) || unmap_calls != 1)
            return 3;
        current = &spaces[0];
        cr3 = current->pd_phys;
        if (!retry_saved(&saved) || unmap_calls != 2 || saved.map_as != current) return 3;
        gfx2_closing_sweep(&host_adapter);
        if (allocated != 2 || frees || writes || !pages[0] || !pages[1]) return 3;
        return 0;
    }
    if (!rc || !lookup || !gfx2_lock(sid, 0, &va, &pitch)) return 3;
    current = &spaces[1];
    current->owner = 8;
    cr3 = current->pd_phys = 2 * PAGE_SIZE;
    if (!gfx2_unlock(sid) || unmap_calls != 1) return 3;
    current = &spaces[0];
    cr3 = current->pd_phys;
    if (!gfx2_unlock(sid) || unmap_calls != 2 || writes || frees) return 3;
    gfx2_closing_sweep(&host_adapter);
    if (allocated != 2 || frees || writes) return 3;
    return 0;
}

void revoke_start(void)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(revoke_failure()));
    __builtin_unreachable();
}
