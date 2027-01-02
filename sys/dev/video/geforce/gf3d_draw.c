/* GFX3D_GEFORCE §4.5 */
#include "gf_v2.h"
#include "gf3d.h"
#include "endian_le.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

#define DRAW_MAX_INDEX 0xffffffU

static const u32 *inline_data(const GFX2_3dVertex *v)
{
    return (const u32 *)(v->a + v->n);
}

int gf3d_vertex_check(struct gf_v2 *g, const struct gfx2_ext *x,
                      const struct gfx2_3d_state *st, struct gf3d_need *need)
{
    const GFX2_3dVertex *v = st->vertex;
    u32 words = 19;
    (void)g;
    for (u32 i = 0; i < v->n; ++i) {
        const GFX2_3dAttr *a = &v->a[i];
        if (a->sid) {
            if (gfx2_ext_surf(x, a->sid)->pool == GFX2_POOL_SYSMEM ||
                ((a->offset | a->stride) & 3)) return OS32_ERR_NOSYS;
            words += 2;
        } else if (!a->stride) words += 5;
    }
    need->words += words;
    return 0;
}

int gf3d_vertex(struct gf_v2 *g, const struct gfx2_ext *x,
                const struct gfx2_3d_state *st, u32 dl)
{
    const GFX2_3dVertex *v = st->vertex;
    u32 fmt[16], mask = 0;
    for (u32 i = 0; i < 16; ++i) fmt[i] = 2;
    for (u32 i = 0; i < v->n; ++i) {
        const GFX2_3dAttr *a = &v->a[i];
        mask |= 1u << a->slot;
        if (a->stride) fmt[a->slot] = a->stride << 8 | a->count << 4 | a->type;
    }
    int rc = gf2_emit(g->ch, GF3D_SUBC, 0x1740, false, fmt, 16, dl);
    if (rc) return rc;
    for (u32 i = 0; i < v->n; ++i) {
        const GFX2_3dAttr *a = &v->a[i];
        if (a->sid) {
            const struct gfx2_surf *s = gfx2_ext_surf(x, a->sid);
            u32 addr = s->gpu_off + a->offset;
            if (s->pool == GFX2_POOL_GART) addr |= 0x80000000u;
            GF3D_EMIT(g->ch, dl, 0x1680 + 4 * a->slot, addr);
        } else if (!a->stride) {
            rc = gf2_emit(g->ch, GF3D_SUBC, 0x1c00 + 16 * a->slot, false,
                          inline_data(v) + a->offset / 4, 4, dl);
            if (rc) return rc;
        }
    }
    if (!st->program[1] || !st->program[1]->lang)
        GF3D_EMIT(g->ch, dl, 0x1ff0, mask);
    return 0;
}

int gf3d_vertex_fixed(struct gf_v2 *g, u32 dl)
{
    /* 0x103 は x・y・z を画面の座標のまま使い、模様の補正に w を読む。頂点は rhw なので逆数にする。 */
    static const u32 code[][4] = {
        {0x401f9c6c, 0x0040000d, 0x8106c083, 0x6041df80},
        {0x001f9c6c, 0x1000000d, 0x8106c09f, 0xe0421f80},
        {0x401f9c6c, 0x0040030d, 0x8106c083, 0x6041ff84},
        {0x401f9c6c, 0x0040040d, 0x8106c083, 0x6041ff88},
        {0x401f9c6c, 0x0040080d, 0x8106c083, 0x6041ff9c},
        {0x401f9c6c, 0x0040090d, 0x8106c083, 0x6041ffa1}
    };
    if (!gf3d.vp_fixed) {
        GF3D_EMIT(g->ch, dl, 0x1e9c, GF3D_VP_FIXED);
        for (u32 i = 0; i < sizeof(code) / sizeof(code[0]); ++i) {
            int rc = gf2_emit(g->ch, GF3D_SUBC, 0x0b80, false, code[i], 4, dl);
            if (rc) return rc;
        }
        gf3d.vp_fixed = 1;
    }
    GF3D_BATCH(g->ch, dl,
        GF3D_PACKET(0x1ea0, GF3D_VP_FIXED),
        GF3D_PACKET(0x1ff4, 0x0000c003),
        GF3D_PACKET(0x1e94, 0x103));
    return 0;
}

static u32 inline_stride(const GFX2_3dVertex *v)
{
    return v->a[0].sid ? 0 : v->a[0].stride / 4;
}

static u32 draw_words(const GFX2_3dDraw *d, u32 stride)
{
    if (d->index_bits == 16) return d->count / 2;
    if (d->index_bits) return d->count;
    return stride ? d->count * stride : (d->count + 255) / 256;
}

int gf3d_draw_check(struct gf_v2 *g, const struct gfx2_ext *x,
                    const struct gfx2_3d_state *st, const GFX2_3dDraw *d, struct gf3d_need *need)
{
    u32 stride = inline_stride(st->vertex);
    (void)g;
    (void)x;
    if (d->index_bits ? stride != 0 : (unsigned long long)d->first + d->count - 1 > DRAW_MAX_INDEX)
        return OS32_ERR_NOSYS;
    u32 words = draw_words(d, stride);
    if (d->index_bits == 16) words += 1 + (d->count & 1); /* 奇数の先頭と包みの余裕 */
    need->words += 8 + words + (words + GF2_METHOD_COUNT_MAX - 1) / GF2_METHOD_COUNT_MAX;
    return 0;
}

int gf3d_draw(struct gf_v2 *g, const struct gfx2_ext *x,
              const struct gfx2_3d_state *st, const GFX2_3dDraw *d, u32 dl)
{
    /* 前景 1 本。最大 1 包みの変換先をカーネルスタックに置かない。 */
    static u32 packet[GF2_METHOD_COUNT_MAX];
    struct gf2_chan *ch = g->ch;
    u32 stride = inline_stride(st->vertex), bits = d->index_bits;
    u32 restart = bits && d->restart;
    u32 limit = GF2_METHOD_COUNT_MAX;
    if (stride) limit -= limit % stride;
    u32 words = draw_words(d, stride);
    bool odd = bits == 16 && (d->count & 1);
    u32 left = words + (words + limit - 1) / limit + (odd ? 2 : 0) + 2;
    int rc = gf3d_room(ch, 6 + restart, left + 6 + restart, dl);
    if (rc) return rc;
    /* 先頭の再開指定だけが 1 語伸びる。続けて頂点の控えを捨て、描画を始める。 */
    if (restart) {
        const u32 begin[] = {GF3D_PACKET(0x1dac, 1, d->restart_index),
                             GF3D_PACKET(0x1710, 0), GF3D_PACKET(0x1808, d->prim)};
        gf2_push_reserved(ch, begin, sizeof(begin) / sizeof(begin[0]));
    } else {
        const u32 begin[] = {GF3D_PACKET(0x1dac, 0),
                             GF3D_PACKET(0x1710, 0), GF3D_PACKET(0x1808, d->prim)};
        gf2_push_reserved(ch, begin, sizeof(begin) / sizeof(begin[0]));
    }

    const struct gfx2_ext_ref *ref = bits ? &x->ref[d->index_sid - 1] : NULL;
    u32 off = d->index_off;
    if (odd) {
        rc = gf3d_room(ch, 2, left, dl);
        if (rc) return rc;
        packet[0] = gfx2_ext_index(ref, off, 16);
        rc = gf2_emit(ch, GF3D_SUBC, 0x1810, true, packet, 1, dl);
        if (rc) return rc;
        off += 2;
        left -= 2;
    }
    for (u32 pos = 0; pos < words;) {
        u32 n = words - pos > limit ? limit : words - pos;
        const u32 *data = packet;
        u32 method;
        rc = gf3d_room(ch, n + 1, left, dl);
        if (rc) return rc;
        if (bits) {
            method = bits == 16 ? 0x180c : 0x1810;
            if (bits == 16 && !(off & 3)) {
                for (u32 i = 0; i < n;) {
                    u32 bytes = (n - i) * 4;
                    const u8 *p = gfx2_ext_run(ref, off, &bytes);
                    for (u32 j = 0; j < bytes; j += 4) packet[i++] = le32_rd(p + j);
                    off += bytes;
                }
            } else for (u32 i = 0; i < n; ++i, off += 4) {
                packet[i] = gfx2_ext_index(ref, off, bits);
                if (bits == 16) packet[i] |= gfx2_ext_index(ref, off + 2, 16) << 16;
            }
        } else if (stride) {
            method = 0x1818;
            data = inline_data(st->vertex) + d->first * stride + pos;
        } else {
            method = 0x1814;
            for (u32 i = 0; i < n; ++i) {
                u32 start = (pos + i) * 256, count = d->count - start;
                if (count > 256) count = 256;
                packet[i] = (count - 1) << 24 | (d->first + start);
            }
        }
        rc = gf2_emit(ch, GF3D_SUBC, method, true, data, n, dl);
        if (rc) return rc;
        left -= n + 1;
        pos += n;
    }
    rc = gf3d_room(ch, 2, left, dl);
    if (rc) return rc;
    GF3D_EMIT(ch, dl, 0x1808, 0);
    return 0;
}

void gf3d_draw_caps(GFX2_Caps *o)
{
    o->max_streams = 16;
    o->max_prim = 65535;
    o->max_index = DRAW_MAX_INDEX;
    o->max_inline_words = 16000;
}
