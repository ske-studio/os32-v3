#include "layer_private.h"
#include "gfx2_sw.h"
#include "display_provider.h"
#include "gfx_internal.h"
#include "kstring.h"
#ifdef KDEBUG_MEASURE
#include "kprintf.h"
#endif

#define DRAW_WAIT_US 1000000u

int gfx2_draw_wait(struct gfx2_binding *b)
{
    struct gfx2_surf *v = b->backing;
    if (!v || (!v->last_write && !v->last_read)) return 0;
    /* Wait for both dependencies and retire them before the next run. */
    return gfx2_cpu_begin(v, GFX2_CPU_W, DRAW_WAIT_US);
}

void gfx2_mirror_drop(struct gfx2_surf *v)
{
    if (v && gfx2_surf_destroy(v)) gfx2_surf_quarantine(v);
}

static int check_backing(struct gfx2_adapter *a, struct gfx2_surf *v,
                         struct gfx2_exec *ex, GFX2_Op *op, u32 code, u32 w, u32 h)
{
    struct gfx2_fmt_info fmt;
    if (gfx2_fmt_info(v->fmt, &fmt)) return OS32_ERR_NOSYS;
    struct gfx2_view view = {.w=v->w, .h=v->h, .pitch=v->pitch, .fmt=v->fmt, .base=v->kva};
    *op = (GFX2_Op){.op=code};
    *ex = (struct gfx2_exec){.op=op, .clip={0, 0, w, h},
                             .planemask=~0u >> (32 - 8 * fmt.cpp)};
    if (code == GFX2_OP_FILL) op->rop = GFX2_ROP_PATCOPY;
    else ex->cpu_pitch = op->pitch = w * fmt.cpp;
    if (code == GFX2_OP_READBACK) {
        op->src = v->sid; op->sw = w; op->sh = h;
        ex->src = v; ex->sv = view;
    } else {
        op->dst = v->sid; op->dw = w; op->dh = h;
        ex->dst = v; ex->dv = view;
    }
    int rc = gfx2_check_exec(a, ex, &ex->how);
    if (rc) return rc;
    return ex->how == GFX2_HOW_HW ? 0 : OS32_ERR_NOSYS;
}

static int prepare_backing(struct gfx2_adapter *a, const GFX2_ModeInfo *m,
                           struct gfx2_surf **out)
{
    if (a->state != GFX2_AD_OK || !a->provider || a->provider->scan_pool != GFX2_POOL_VRAM ||
        !a->heap.size) return 0;
    struct gfx2_surf *v;
    if (gfx2_surf_new(a, m->w, m->h, m->fmt, GFX2_POOL_VRAM, GFX2_USE_RENDER2D,
                      LEDGER_OWNER_KERNEL, &v)) return 0;

    GFX2_Op op;
    struct gfx2_exec ex;
    int rc = 0;
    for (unsigned i = 0; i < 2 && !rc; ++i) {
        u32 w = i ? 1 : v->w;
        rc = check_backing(a, v, &ex, &op, GFX2_OP_HOSTDATA, w, 1);
        if (!rc) rc = check_backing(a, v, &ex, &op, GFX2_OP_READBACK, w, 1);
    }
    if (!rc) rc = check_backing(a, v, &ex, &op, GFX2_OP_FILL, v->w, v->h);
    if (rc) {
        gfx2_mirror_drop(v);
        return rc == OS32_ERR_IO ? rc : 0;
    }
    rc = gfx2_emit_hw(a, &ex, true);
    if (a->state == GFX2_AD_OK && (rc == OS32_ERR_NOSYS || rc == OS32_ERR_INVAL)) {
        gfx2_mirror_drop(v);
        return 0;
    }
    if (!rc) {
        u32 f = a->fence.issued;
        rc = a->be->kick(a->ctx);
        if (rc) gfx2_fence_commit_fail(a, f, NULL, NULL, rc);
        else rc = gfx2_fence_wait_k(a, f, DRAW_WAIT_US);
    }
    if (rc) {
        gfx2_mirror_drop(v);
        return OS32_ERR_IO;
    }
    *out = v;
    return 0;
}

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

void gfx2_scroll_end(struct gfx2_binding *b)
{
    if (!b->top_how) return;
    if (!b->top_copy && gfx2_adapters[b->alias->adapter].state == GFX2_AD_OK)
        b->ops->origin(b->screen.ctx, -1);
    if (b->top_copy)
        gfx2_dirty_mark(b, &(struct gfx2_rect){0, 0, b->screen.draw.w, b->screen.draw.h});
    b->top = b->top_how = b->top_copy = 0;
}

void gfx2_binding_invalidate(struct gfx2_binding *b)
{
    if (!b->alias) return;
    gfx2_scroll_end(b);
    layer_head_free(b);
    gfx2_surf_alias_discard(b->alias);
    b->alias = NULL;
    gfx2_dirty_free(b);
}

void gfx2_binding_release(struct gfx2_adapter *a, struct gfx2_binding *b)
{
    if (!b->ops || a->state == GFX2_AD_LOST_HELD) return;
    a->v1->native_release(b->screen.ctx);
    gfx2_mirror_drop(b->backing);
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
                                   .pool = GFX2_POOL_SYSMEM, .w = m->w, .h = m->h, .fmt = m->fmt};
    int rc = gfx2_raw_ready(a, head);
    if (rc) return rc;
    gfx2_flip_poll(a);
    if (a->head[head].pend_sid) return OS32_ERR_BUSY;
    struct gfx2_binding *old = &a->head[head].binding;
    if (a->state == GFX2_AD_OK && old->generation == a->gen) {
        rc = gfx2_draw_wait(old);
        if (rc) return rc;
    }
    *next = (struct gfx2_binding){.ops = a->v1->native_ops, .generation = a->gen, .mode_id = m->id};
    rc = gfx2_dirty_alloc(next, m);
    if (rc) return rc;
    rc = gfx2_surf_alias(a, &desc, &next->alias);
    if (rc) {
        gfx2_dirty_free(next);
        return rc == OS32_ERR_FULL ? OS32_ERR_NOSPC : rc;
    }
    next->alias->usage &= ~(GFX2_USE_SCANOUT | GFX2_USE_V1);
    struct gfx2_surf *v = NULL;
    rc = layer_head_new(a, head, next);
    if (!rc) rc = prepare_backing(a, m, &v);
    if (!rc) {
        next->screen.backing = v;
        rc = next->ops->bind_screen(a->v1->native_provider, head, m, &next->screen);
        if (!rc && next->screen.draw.pool == GFX2_POOL_VRAM) next->backing = v;
        else {
            gfx2_mirror_drop(v);
            next->screen.backing = NULL;
        }
    }
    if (rc) gfx2_binding_invalidate(next);
#ifdef KDEBUG_MEASURE
    else kprintf(KLOG_ATTR, "[gfx2] head=%u DRAW pool=%u\n", head, next->screen.draw.pool);
#endif
    return rc;
}

void gfx2_bind_abort(struct gfx2_adapter *a, struct gfx2_binding *next)
{
    gfx2_binding_invalidate(next);
    a->v1->native_release(next->screen.ctx);
    gfx2_mirror_drop(next->backing);
}

static void bind_layers(struct gfx2_adapter *a, struct gfx2_binding *b)
{
    struct layer_head *h = b->layers;
    h->io = a->v1->layers;
    if (h->io) h->io->bind(a->v1->native_provider, h->head, h->bind_ctx, h);
}

void gfx2_bind_commit(struct gfx2_adapter *a, u32 head, struct gfx2_binding *next)
{
    struct gfx2_binding *old = &a->head[head].binding;
    layer_head_adopt(old, next);
    gfx2_binding_invalidate(old);
    gfx2_binding_release(a, old);
    next->screen.draw.adapter = a->index;
    next->screen.draw.head = head;
    next->screen.draw.role = GFX2_ROLE_DRAW;
    gfx2_draw_publish(next->alias, &next->screen.draw);
    *old = *next;
    bind_layers(a, old);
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
                                  .pool = GFX2_POOL_SYSMEM, .w = m->w, .h = m->h, .fmt = m->fmt};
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
    rc = layer_head_new(a, head, &next);
    if (rc) {
        gfx2_binding_invalidate(&next);
        return rc;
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
    layer_head_adopt(old, &next);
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
    bind_layers(a, old);
    return layer_reeval(old->layers, GFX2_MODESET_DL);

unchanged:
    gfx2_binding_invalidate(&next);
    if (changing) (void)gfx_reinit_surface_roles(1, 0);
    return rc;
}

int gfx2_mirror_new(u32 w, u32 h, u32 fmt, struct gfx2_surf **out)
{
    int rc = gfx2_surf_new(gfx2_active(), w, 2*h, fmt, GFX2_POOL_VRAM,
                           GFX2_USE_SCANOUT | GFX2_USE_RENDER2D, LEDGER_OWNER_KERNEL, out);
    return rc == OS32_ERR_INVAL || rc == OS32_ERR_FULL ? OS32_ERR_NOSPC : rc;
}
