/* HAL v2 AS teardown and quarantine: HAL_V2_DESIGN §7-3. */
#include "gfx2_int.h"
#include "gfx2_exec.h"
#include "gfx2_sw.h"
#include "paging.h"

#define GFX2_RELEASE_DL 1000000u

/* Pages still retained across all adapters at the last drain. */
u32 gfx2_leak_pages;
int gfx2_surf_quarantine(struct gfx2_surf *s)
{
    int rc = 0;
    if (s->map_as) gfx2_map_detach(s);
    if (s->pool == GFX2_POOL_GART)
        rc = gfx2_gart_quarantine(s);
    s->owner = GFX2_QUAR_OWNER;
    (void)gfx2_surf_state_set(s, GFX2_ST_QUAR);
    return rc;
}

/* The table slot in a sid is not an ownership check: inspect the live sid. */
static int head_owned(u32 sid, u32 owner)
{
    const struct gfx2_surf *s = &gfx2_surfs[sid % GFX2_MAX_SURFACES];
    return s->state != GFX2_ST_FREE && s->sid == sid && s->owner == owner;
}

static int retain_surface(struct gfx2_surf *s, struct addrspace *as)
{
    s->held_as = as;
    s->flags |= GFX2_SF_KEEP;
    return OS32_ERR_IO;
}

int gfx2_owner_release(struct addrspace *as)
{
    gfx2_ext_owner_exit(as->owner);
    gfx2_layer_owner_exit(as->owner);
    int held = 0;
    for (u32 i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->state == GFX2_ST_FREE ||
            (s->owner != as->owner && s->map_as != as && s->held_as != as)) continue;
        /* A failed reservation may never have reached the public fence. */
        int pending = s->pool == GFX2_POOL_GART && (s->last_read || s->last_write) &&
                      gfx2_surf_quiesce(s, GFX2_RELEASE_DL) &&
                      gfx2_adapter_get(s->adapter)->state == GFX2_AD_LOST_HELD;
        if (!pending && s->map_as == as) {
            /* Carry a failed close into the exit record before retrying it
             * on master entry, with the original VA and backing intact. */
            if (((s->flags & (GFX2_SF_ALIAS | GFX2_SF_KEEP)) ==
                 (GFX2_SF_ALIAS | GFX2_SF_KEEP) && !s->held_as) || gfx2_unmap(s)) {
                s->role = 0; /* unpublish the retained alias */
                pending = 1;
            }
        }
        if (pending) {
            (void)gfx2_surf_state_set(s, GFX2_ST_QUAR);
            held = retain_surface(s, as);
            continue;
        }
        if (s->held_as == as) {
            if (s->scan_ref && !(s->flags & GFX2_SF_ALIAS)) {
                held = OS32_ERR_IO;
                continue;
            }
            if (s->pool == GFX2_POOL_GART && s->owner == GFX2_QUAR_OWNER &&
                gfx2_gart_quarantine(s)) {
                held = OS32_ERR_IO;
                continue;
            }
            s->flags &= ~GFX2_SF_KEEP;
            gfx2_staging_drop(s);
            if (s->flags & GFX2_SF_ALIAS) {
                s->state = GFX2_ST_IDLE; /* role stays unpublished until rebind */
            } else {
                if (s->pool == GFX2_POOL_GART && s->owner == as->owner)
                    s->gart_moved = s->gart_n; /* all PFNs still belong to child */
                if (gfx2_surf_destroy(s)) {
                    held = retain_surface(s, as);
                    continue;
                }
            }
            s->held_as = NULL;
            continue;
        }
        gfx2_staging_drop(s);
        if (s->flags & GFX2_SF_ALIAS) s->flags &= ~GFX2_SF_KEEP;
        if (s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW)
            (void)gfx2_surf_state_set(s, GFX2_ST_IDLE);
    }
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++) {
        struct gfx2_adapter *a = gfx2_adapter_get(i);
        if (!a || a->state == GFX2_AD_LOST_HELD) continue;
        for (u32 h = 0; h < a->heads; h++) {
            if (head_owned(a->head[h].scan_sid, as->owner) ||
                head_owned(a->head[h].pend_sid, as->owner))
                (void)gfx2_head_restore_v1(a, h);
        }
    }
    for (u32 i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->state == GFX2_ST_FREE || s->owner != as->owner || s->map_as == as) continue;
        if (s->state == GFX2_ST_QUAR && (s->flags & GFX2_SF_KEEP)) continue;
        if (!(s->flags & GFX2_SF_KEEP) && !s->scan_ref &&
            (gfx2_surf_quiesce(s, GFX2_RELEASE_DL) == 0 ||
             gfx2_adapter_get(s->adapter)->state == GFX2_AD_LOST) &&
            gfx2_surf_destroy(s) == 0)
            continue;
        if (gfx2_surf_quarantine(s)) held = retain_surface(s, as);
    }
    if (!held) gfx2_vaspace_drop(as);
    return held;
}

void gfx2_quarantine_drain(struct gfx2_adapter *a)
{
    if (!gfx2_sweep_needed()) return;
    bool pending = false;
    gfx2_leak_pages = 0;
    for (u32 i = 0; i < GFX2_MAX_SURFACES; i++) {
        struct gfx2_surf *s = &gfx2_surfs[i];
        if (s->state == GFX2_ST_CLOSING) pending = true;
        if (s->state != GFX2_ST_QUAR) continue;
        pending = true;
        if (s->flags & GFX2_SF_KEEP) {
            gfx2_leak_pages += (s->bytes / MEM_PAGE_SIZE) +
                              (s->bytes % MEM_PAGE_SIZE != 0);
            continue;
        }
        if (s->adapter != a->index || a->state == GFX2_AD_LOST_HELD || s->scan_ref)
            continue;
        if (gfx2_fence_done(a, s->last_write) && gfx2_fence_done(a, s->last_read))
            (void)gfx2_surf_destroy(s);
    }
    if (!pending) gfx2_sweep_empty();
}

void gfx2_ext_owner_exit(u32 owner)
{
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++) {
        struct gfx2_adapter *a = gfx2_adapter_get(i);
        if (!a) continue;
        for (u32 id = 0; id < 32; id++)
            if (a->query_owner[id] == owner) a->query_owner[id] = 0;
    }
    gfx2_prop_owner_exit(owner);
}

void gfx2_prop_owner_exit(u32 owner)
{
    static const u8 order[] = {4, 2, 5, 3, 6, 7};
    for (u32 i = 0; i < GFX2_MAX_ADAPTERS; i++) {
        struct gfx2_adapter *a = gfx2_adapter_get(i);
        if (!a || a->prop_owner != owner) continue;
        if (a->state == GFX2_AD_OK) {
            for (u32 head = 0; head < 2; head++) {
                struct gfx2_prop_record prop = {
                    .p = {.h = {GFX2_EXT_PROP, sizeof(prop.p)}, .set = 1, .head = head},
                    .saved = a->prop_saved[head], .dirty = a->prop_dirty[head], .restoring = true
                };
                struct gfx2_ext x = {&prop.p.h, sizeof(prop.p), NULL, 0};
                struct gfx2_exec ex = {.ext = &x};
                for (u32 j = 0; j < sizeof(order); j++) {
                    u32 item = order[j];
                    if (!(a->prop_dirty[head] & (1u << item))) continue;
                    prop.p.item = item;
                    prop.p.value = prop.saved[item];
                    (void)a->be->emit(a->ctx, &ex, 0);
                }
            }
        }
        a->prop_owner = a->prop_dirty[0] = a->prop_dirty[1] = 0;
    }
}
