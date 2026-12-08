#include "gfx2_int.h"
#include "gfx_internal.h"
#include "kstring.h"

int gfx2_binding_get(struct gfx2_adapter *a, u32 head, struct gfx2_binding **out)
{
    struct gfx2_binding *b = &a->head[head].binding;
    if (!b->alias || b->generation != a->gen) return OS32_ERR_STALE;
    *out = b;
    return 0;
}

int gfx2_planar_bound(void)
{
    struct gfx2_adapter *a = gfx2_active();
    return a && a->head[0].binding.alias && !a->head[0].binding.screen.display_fmt;
}

void gfx2_binding_invalidate(struct gfx2_binding *b)
{
    if (!b->alias) return;
    gfx2_surf_alias_discard(b->alias);
    b->alias = NULL;
    gfx2_dirty_free(b);
}

void gfx2_binding_release(struct gfx2_adapter *a, struct gfx2_binding *b)
{
    if (!b->ops || a->state == GFX2_AD_LOST_HELD) return;
    a->v1->native_release(b->screen.ctx);
    *b = (struct gfx2_binding){0};
}

int gfx2_restore_palette16(struct gfx2_adapter *a, const u8 *rgb)
{
    u32 colors[16];
    for (u32 i = 0; i < 16; ++i)
        colors[i] = ((u32)rgb[3*i] * 17 << 16) | ((u32)rgb[3*i+1] * 17 << 8) |
                    ((u32)rgb[3*i+2] * 17);
    int rc = a->be->palette(a->ctx, 0, 16, colors);
    if (!rc) gfx2_pal_set_v1(0, 16, rgb);
    return rc;
}

int gfx2_raw_ready(struct gfx2_adapter *a, u32 head)
{
    for (u32 i = 0; i < GFX2_MAX_SURFACES; ++i) {
        const struct gfx2_surf *s = &gfx2_surfs[i];
        if (!(s->flags & GFX2_SF_ALIAS) || s->adapter != a->index ||
            s->head != head || s->role == GFX2_ROLE_DRAW) continue;
        if (s->flags & GFX2_SF_KEEP) return OS32_ERR_IO;
        if (s->map_as || s->state == GFX2_ST_LOCKED_RO || s->state == GFX2_ST_LOCKED_RW)
            return OS32_ERR_BUSY;
    }
    return 0;
}

static int bind_ready(struct gfx2_adapter *a, u32 head)
{
    for (u32 i = 0; i < LEDGER_MAX_SURFACES; ++i) {
        const struct ledger_surface *s = &ledger_surfaces[i];
        if (s->backend == a->kind && s->role == LEDGER_ROLE_DISPLAY && s->lease_count)
            return OS32_ERR_BUSY;
    }
    int rc = gfx2_raw_ready(a, head);
    if (rc) return rc;
    gfx2_flip_poll(a);
    if (a->head[head].pend_sid || (!a->head[head].binding.alias &&
        (vram_scroll_y || (gfx_flip_enabled && gfx_scroll_page)))) return OS32_ERR_BUSY;
    return 0;
}

int gfx2_bind_prepare(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *m,
                      struct gfx2_binding *next)
{
    struct gfx2_alias_desc desc = {.adapter = a->index, .head = head, .role = GFX2_ROLE_DRAW,
                                   .pool = GFX2_POOL_SYSMEM, .w = m->w, .h = m->h};
    int rc = gfx2_raw_ready(a, head);
    if (rc) return rc;
    gfx2_flip_poll(a);
    if (a->head[head].pend_sid) return OS32_ERR_BUSY;
    *next = (struct gfx2_binding){.ops = a->v1->native_ops, .generation = a->gen, .mode_id = m->id};
    rc = gfx2_dirty_alloc(next, m);
    if (rc) return rc;
    rc = gfx2_surf_alias(a, &desc, &next->alias);
    if (rc) {
        gfx2_dirty_free(next);
        return rc == OS32_ERR_FULL ? OS32_ERR_NOSPC : rc;
    }
    next->alias->usage &= ~(GFX2_USE_SCANOUT | GFX2_USE_V1);
    rc = next->ops->bind_screen(a->v1->native_provider, head, m, &next->screen);
    if (rc) gfx2_binding_invalidate(next);
    return rc;
}

void gfx2_bind_abort(struct gfx2_adapter *a, struct gfx2_binding *next)
{
    gfx2_binding_invalidate(next);
    a->v1->native_release(next->screen.ctx);
}

void gfx2_bind_commit(struct gfx2_adapter *a, u32 head, struct gfx2_binding *next)
{
    struct gfx2_binding *old = &a->head[head].binding;
    gfx2_binding_invalidate(old);
    gfx2_binding_release(a, old);
    next->screen.draw.adapter = a->index;
    next->screen.draw.head = head;
    next->screen.draw.role = GFX2_ROLE_DRAW;
    gfx2_draw_publish(next->alias, &next->screen.draw);
    *old = *next;
}

int gfx2_bind_draw(struct gfx2_adapter *a, u32 head, const GFX2_ModeInfo *m)
{
    if (m->fmt) {
        struct gfx2_binding next;
        int rc = gfx2_bind_prepare(a, head, m, &next);
        if (!rc) gfx2_bind_commit(a, head, &next);
        return rc;
    }
    struct gfx2_binding *old = &a->head[head].binding;
    struct gfx2_binding next = {.ops = a->v1->native_ops, .generation = a->gen, .mode_id = m->id};
    struct gfx2_alias_desc desc = {.adapter = a->index, .head = head, .role = GFX2_ROLE_DRAW,
                                  .pool = GFX2_POOL_SYSMEM, .w = m->w, .h = m->h};
    PaletteEntry colors[16];
    int changing = a->head[head].mode_id != m->id;
    int rc = bind_ready(a, head);
    if (rc) return rc;
    rc = gfx2_dirty_alloc(&next, m);
    if (rc) return rc;
    rc = gfx2_surf_alias(a, &desc, &next.alias);
    if (rc) {
        gfx2_dirty_free(&next);
        return rc == OS32_ERR_FULL ? OS32_ERR_NOSPC : rc;
    }
    if (changing) {
        if (gfx_reinit_surface_roles(0, 0)) {
            rc = OS32_ERR_IO;
            goto unchanged;
        }
        kmemcpy(colors, palette_get_all(), sizeof(colors));
    }
    rc = next.ops->bind_screen(a->v1->native_provider, head, m, &next.screen);
    if (rc) goto unchanged;
    if (changing) rc = gfx2_restore_palette16(a, (const u8 *)colors);
    gfx2_binding_invalidate(old);
    gfx2_binding_release(a, old);
    if (changing && (gfx_reinit_surface_roles(1, 0) || rc)) {
        gfx2_adapter_lost(a, 0);
        gfx2_binding_invalidate(&next);
        if (a->state == GFX2_AD_LOST_HELD) *old = next;
        else gfx2_binding_release(a, &next);
        return OS32_ERR_IO;
    }
    next.screen.draw.adapter = a->index;
    next.screen.draw.head = head;
    next.screen.draw.role = GFX2_ROLE_DRAW;
    gfx2_draw_publish(next.alias, &next.screen.draw);
    *old = next;
    return 0;

unchanged:
    gfx2_binding_invalidate(&next);
    if (changing) (void)gfx_reinit_surface_roles(1, 0);
    return rc;
}
