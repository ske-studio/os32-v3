/* GFX3D_RECORDS §5.1, RAGE128_HW2 §7.3. */
#include "r128_send.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

static const u8 primitive[] = {0, 1, 2, 0, 3, 4, 6, 5};

int r128_3d_draw_check(const struct gfx2_ext *x, const struct gfx2_3d_state *st,
                       const GFX2_3dDraw *d)
{
    if (d->prim >= sizeof(primitive) || !primitive[d->prim] || d->restart ||
        (d->index_bits && d->index_bits != 16)) return OS32_ERR_NOSYS;
    /* index つきは 16 bit なので最大の番号は必ず 65535 以下。 */
    if (!d->index_bits && (u64)d->first + d->count > 65536) return OS32_ERR_NOSYS;
    const GFX2_3dAttr *a = st->vertex->a;
    if (!a->sid && d->index_bits) return OS32_ERR_NOSYS;
    if (a->sid && (gfx2_ext_surf(x, a->sid)->pool != GFX2_POOL_GART ||
                   r128_send_kind() != 3)) return OS32_ERR_NOSYS;
    return 0;
}

int r128_3d_draw(const struct gfx2_ext *x, const struct gfx2_3d_state *st,
                 const GFX2_3dDraw *d)
{
    const GFX2_3dVertex *v = st->vertex;
    const GFX2_3dAttr *a = v->a;
    const struct gfx2_surf *s = gfx2_ext_surf(x, a->sid);
    const struct gfx2_ext_ref *indices = d->index_bits ? &x->ref[d->index_sid - 1] : NULL;
    u32 words = a->stride / 4, format = words == 8 ? 0xc9 : 0x1c9;
    u32 limit = 8184;
    u32 repeat = d->prim == GFX2_PRIM_LINE_STRIP ? 1 :
                 d->prim == GFX2_PRIM_TRISTRIP || d->prim == GFX2_PRIM_TRIFAN ? 2 : 0;
    for (u32 start = 0; start < d->count; ) {
        u32 n = d->count - start;
        if (indices && n > limit) n = limit;
        u32 control = primitive[d->prim] | (n << 16);
        u32 *p = r128_words;
        if (s) {
            r128_pkt3(p++, 0x2300, 4 + (indices ? (n + 1) / 2 : 0));
            *p++ = s->gpu_off + a->offset + d->first * a->stride;
            *p++ = indices ? 0xffff : n;
            *p++ = format;
            *p++ = control | (indices ? 0x10 : 0x20);
        } else {
            r128_pkt3(p++, 0x2500, 2 + n * words);
            *p++ = format;
            *p++ = control | 0x30;
        }
        if (!s) {
            const u32 *vertices = (const u32 *)(a + v->n) + d->first * words;
            for (u32 i = 0; i < n * words; i++) *p++ = vertices[i];
        }
        for (u32 i = 0; indices && i < n; i += 2) {
            /* 扇の続きの先頭だけ、直前の 2 個目を中心に置き換える。 */
            u32 pos = d->prim == GFX2_PRIM_TRIFAN && !i ? 0 : start + i;
            u32 idx = gfx2_ext_index(indices, d->index_off + pos * 2, 16);
            if (i + 1 < n)
                idx |= gfx2_ext_index(indices, d->index_off + (start + i + 1) * 2, 16) << 16;
            *p++ = idx;
        }
        int rc = r128_send(r128_words, p - r128_words);
        if (rc || start + n == d->count) return rc;
        start += n - repeat;
    }
    return 0;
}
