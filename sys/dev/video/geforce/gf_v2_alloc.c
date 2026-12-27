/* HAL v2 GeForce VRAM reservation ownership. */
#include "gf_v2.h"
#include "feature5.h"
#include "geforce_module.h"

int gf_v2_alloc(struct gf_v2 *g, struct gfx2_surf *s)
{
    u32 i;
    int rc;

    if (!g || !s) return OS32_ERR_INVAL;
    if (s->pool == GFX2_POOL_GART) return 0;
    if (s->pool != GFX2_POOL_VRAM) return OS32_ERR_INVAL;
    for (i = 0; i < GFX2_MAX_SURFACES; ++i)
        if (!g->node[i].value.owner) break;
    if (i == GFX2_MAX_SURFACES) return OS32_ERR_NOSPC;
    rc = gf_vram_reserve(g->ch, s, s->gpu_off, s->bytes, &g->node[i]);
    if (rc) return rc;
    s->priv[0] = g->node[i].value.reservation_id;
    s->priv[1] = g->node[i].value.generation;
    s->priv[2] = i;
    if (s->tiling) {
        u32 slot;
        const struct gf5_test_ops *ops = gf_v2_features();
        rc = ops ? ops->tile_find(ops->ctx, &slot) : GF5_EBUSY;
        if (rc == GF5_EBUSY) rc = OS32_ERR_NOSPC;
        if (!rc) rc = ops->tile_set(ops->ctx, slot, &(struct gf5_tile){
            s->gpu_off, s->bytes, s->pitch, s->priv[0], s->priv[1]});
        if (rc) {
            if (!gf_vram_release(g->ch, &g->node[i].value)) {
                g->node[i] = (struct gf_vram_reservation_node){0};
                s->priv[0] = s->priv[1] = s->priv[2] = s->priv[3] = 0;
            }
            return rc;
        }
        s->priv[3] = slot + 1;
    }
    return 0;
}

int gf_v2_release(struct gf_v2 *g, struct gfx2_surf *s)
{
    struct gf_vram_reservation_node *n;
    int rc;

    if (!g || !s) return OS32_ERR_INVAL;
    if (s->pool == GFX2_POOL_GART) return 0;
    if (s->pool != GFX2_POOL_VRAM || s->priv[2] >= GFX2_MAX_SURFACES)
        return OS32_ERR_INVAL;
    n = &g->node[s->priv[2]];
    if (n->value.owner != s || n->value.reservation_id != s->priv[0] ||
        n->value.generation != s->priv[1] || !n->value.owner)
        return OS32_ERR_INVAL;
    int first = 0;
    if (s->priv[3]) {
        const struct gf5_test_ops *ops = gf_v2_features();
        first = ops ? ops->tile_clear(ops->ctx, s->priv[3] - 1) : GF5_EBUSY;
    }
    rc = gf_vram_release(g->ch, &n->value);
    if (!rc) {
        *n = (struct gf_vram_reservation_node){0};
        s->priv[0] = s->priv[1] = s->priv[2] = s->priv[3] = 0;
    }
    if (first) return first;
    if (rc == GF3_ESTATE) return OS32_ERR_INVAL;
    return rc;
}
