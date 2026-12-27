/* HAL v2 mode transition, HAL_V2_DESIGN §9-3. */
#include "gfx2_int.h"
#include "layer_private.h"
#include "display_provider.h"
#include "../gfx_policy.h"
#include "../gfx_internal.h"

static int connectors_ok(struct gfx2_adapter *a, u32 head, u32 mask)
{
    GFX2_ConnectorInfo c[32];
    u32 count = a->caps.connectors;
    if (count > 32) count = 32;
    for (u32 i = 0; i < 32; i++) {
        if (!(mask & (1u << i))) continue;
        if (i >= count || a->be->enum_conn(a->ctx, i, &c[i]) ||
            !(c[i].possible_heads & (1u << head))) return OS32_ERR_INVAL;
        if ((mask & (mask - 1)) && (c[i].clone_mask & (mask & ~(1u << i))) != (mask & ~(1u << i)))
            return OS32_ERR_NOSYS;
    }
    return 0;
}

int gfx2_mode_set(u32 index, u32 head, u32 conn_mask, u32 mode_id, u32 sid)
{
    if (display_busy(0)) return OS32_ERR_BUSY;
    struct gfx2_adapter *a = gfx2_adapter_get(index);
    struct gfx2_caller caller;
    struct gfx2_surf *s;
    GFX2_ModeInfo mode;
    int rc;
    if (!a || gfx2_caller_get(&caller)) return OS32_ERR_INVAL;
    if (!(a->flags & GFX2_AF_ACTIVE)) return OS32_ERR_NOSYS;
    if (caller.app_id != gfx_screen_owner()) return OS32_ERR_BUSY;
    if (!DISPLAY_V1_PRESENT_OK()) return OS32_ERR_BUSY;
    if (head >= a->heads || !conn_mask) return OS32_ERR_INVAL;
    rc = connectors_ok(a, head, conn_mask);
    if (rc) return rc;
    if (gfx2_mode_find(a, head, mode_id, &mode)) return OS32_ERR_INVAL;
    if (mode.conn_mask && !(mode.conn_mask & conn_mask)) return OS32_ERR_INVAL;
    s = gfx2_surf_get(sid, caller.owner, &rc);
    if (!s) return rc;
    if (s->raw) return OS32_ERR_NOSYS;
    gfx2_scroll_end(&a->head[head].binding);
    if (mode.fmt == GFX2_FMT_PLANAR4 && a->state == GFX2_AD_OK) {
        struct gfx2_head *h = &a->head[head];
        if (s != gfx2_find_alias(index, head, GFX2_ROLE_DISPLAY)) return OS32_ERR_INVAL;
        if (h->mode_id == mode_id && h->conn_mask == conn_mask) return 0;
        if (h->binding.alias) {
            rc = gfx2_surf_quiesce(s, GFX2_MODESET_DL);
            if (!rc) rc = gfx2_bind_draw(a, head, &mode);
            if (rc) return rc;
            h->mode_id = mode_id;
            h->conn_mask = conn_mask;
            return 0;
        }
    }
    bool fixed = mode.fmt && !mode.reserved;
    if (fixed) {
        if (s != gfx2_find_alias(index, head, GFX2_ROLE_DISPLAY)) return OS32_ERR_INVAL;
        if (a->state == GFX2_AD_OK && a->head[head].mode_id == mode_id &&
            a->head[head].conn_mask == conn_mask) return 0;
    } else if (s->adapter != index || !(s->usage & GFX2_USE_SCANOUT) ||
        s->fmt != mode.fmt || s->w != mode.w || s->h != mode.h ||
        (a->caps.scanout_align && s->gpu_off % a->caps.scanout_align) ||
        (a->caps.pitch_align && s->pitch % a->caps.pitch_align)) return OS32_ERR_INVAL;
    u32 sibling;
    if (!fixed && layer_scan_head(a, s, head, &sibling)) return OS32_ERR_BUSY;
    struct gfx2_binding next;
    bool bound = mode.fmt && a->head[head].binding.alias;
    if (bound) rc = gfx2_bind_prepare(a, head, &mode, &next);
    else if (fixed) rc = gfx2_raw_ready(a, head);
    else rc = 0;
    if (rc) return rc;
    struct gfx2_binding *b = &a->head[head].binding;
    if (bound && a->state == GFX2_AD_OK && b->layers)
        rc = layer_head_stop(b->layers, GFX2_MODESET_DL);
    if (!rc) rc = gfx2_mode_apply(a, head, conn_mask, &mode, s);
    if (!bound) return rc;
    if (rc) {
        gfx2_bind_abort(a, &next);
        if (a->state == GFX2_AD_OK && b->layers)
            (void)layer_reeval(b->layers, GFX2_MODESET_DL);
        return rc;
    }
    gfx2_bind_commit(a, head, &next);
    return layer_reeval(b->layers, GFX2_MODESET_DL);
}

int gfx2_mode_apply(struct gfx2_adapter *a, u32 head, u32 conn_mask,
                    const GFX2_ModeInfo *mode, struct gfx2_surf *s)
{
    int rc = gfx2_surf_quiesce(s, GFX2_MODESET_DL);
    if (rc) return rc;
    if (a->state == GFX2_AD_LOST_HELD && a->be->stop(a->ctx)) return OS32_ERR_STALE;
    rc = a->be->mode_set(a->ctx, head, conn_mask, mode, s);
    if (rc) {
        if (rc != OS32_ERR_INVAL && rc != OS32_ERR_NOSYS &&
            rc != OS32_ERR_BUSY && rc != OS32_ERR_NOSPC) {
            if (a->state == GFX2_AD_OK) gfx2_adapter_lost(a, 0);
            else a->state = a->be->stop(a->ctx) ? GFX2_AD_LOST_HELD : GFX2_AD_LOST;
        }
        return rc;
    }
    if (a->state != GFX2_AD_OK) gfx2_adapter_recovered(a);
    gfx2_head_detach(a, head);
    gfx2_scan_ref_swap(a, head, s);
    a->head[head].mode_id = mode->id;
    a->head[head].conn_mask = conn_mask;
    gfx_policy_scan_changed();
    if (gfx_fullscreen_owner()) a->restore_on_leave = 1;
    if (a->be == &gfx2_v1_shim) (void)gfx_reinit_surface_roles(1, 0);
    return 0;
}
