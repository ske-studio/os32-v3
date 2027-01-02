/* GFX3D_GEFORCE §4.7. Fixed fragment instructions and VRAM ring. */
#include "gf_v2.h"
#include "gf3d.h"
#include "endian_le.h"
#include "sys/hal/gfx/v2/gfx2_3d.h"

#define BATCH 16U
#define SLOT_WORDS (GF3D_FRAG_BYTES / sizeof(u32))
static u32 staging[BATCH][SLOT_WORDS];

static struct gf3d_frag_cursor replay;

static bool advance(struct gf3d_frag_cursor *c, const struct gfx2_3d_state *st)
{
    u32 key[8] = {0};
    for (u32 u = 0; u < 2; ++u) {
        const GFX2_3dTexture *t = st->tex[u];
        if (!t) continue;
        key[u] = 0x100 | t->env;
        key[3 + u] = t->env_color;
    }
    if (st->raster) {
        key[2] = st->raster->flags & (GFX2_RS_FOG | GFX2_RS_SPECULAR);
        key[5] = st->raster->fog_color;
    }
    if (st->tex[0]) {
        key[2] |= st->tex[0]->flags & GFX2_TX_KEY;
        key[6] = st->tex[0]->key;
    }
    bool same = c->have;
    for (u32 i = 0; i < 8; ++i) {
        if (c->key[i] != key[i]) same = false;
        c->key[i] = key[i];
    }
    if (same) return false;
    c->slot = c->at++;
    c->have = true;
    return true;
}

static u32 *quad(u32 *p, u32 a, u32 b, u32 c, u32 d)
{
    le32_wr(p, a);
    le32_wr(p + 1, b);
    le32_wr(p + 2, c);
    le32_wr(p + 3, d);
    return p + 4;
}

static u32 *color(u32 *p, u32 argb, int sign)
{
    return quad(p, gf3d_f32(sign * (int)((argb >> 16) & 255), 255),
                gf3d_f32(sign * (int)((argb >> 8) & 255), 255),
                gf3d_f32(sign * (int)(argb & 255), 255),
                gf3d_f32(sign * (int)(argb >> 24), 255));
}

static u32 *discard_key(u32 *p, u32 key)
{
    p = quad(p, 0x03000e04, 0x1c9dc804, 0x0001c802, 0x0001c800);
    p = color(p, key & 0xffffff, -1);
    p = quad(p, 0x02000e04, 0x1c9dc808, 0x0001c808, 0x0001c800);
    p = quad(p, 0x0a000e04, 0x1c9dc808, 0x0001c802, 0x0001c800);
    p = quad(p, 0x37800000, 0x37800000, 0x37800000, 0x37800000);
    p = quad(p, 0x02000204, 0x1c9c0008, 0x0000aa08, 0x0001c800);
    p = quad(p, 0x02000304, 0x1c9c0008, 0x00015408, 0x0001c800);
    return quad(p, 0x52000000, 0x0011c800, 0x0001c800, 0x0001c800);
}

static void build_fragment(u32 *p, const u32 key[8])
{
    u32 flags = key[2], fog = key[5] & 0xffffff;
    p = quad(p, 0x01003e00, 0x1c9dc801, 0x0001c800, 0x3fe1c800);
    for (u32 u = 0; u < 2; ++u) {
        if (!key[u]) continue;
        p = quad(p, u ? 0x1702be02 : 0x17009e02, 0x1c9dc801, 0x0001c800, 0x3fe1c800);
        if (!u && (flags & GFX2_TX_KEY)) p = discard_key(p, key[6]);
        switch (key[u] & 255) {
        case 0:
            p = quad(p, 0x02001e00, 0x1c9dc800, 0x0001c804, 0x0001c800);
            break;
        case 1:
            p = quad(p, 0x01001e00, 0x1c9dc804, 0x0001c800, 0x0001c800);
            break;
        case 2:
            p = quad(p, 0x03000e04, 0x1c9fc800, 0x0001c804, 0x0001c800);
            p = quad(p, 0x04000e00, 0x1c9dfe04, 0x0001c808, 0x0001c800);
            break;
        case 3:
            p = quad(p, 0x03000e04, 0x1c9fc800, 0x0001c802, 0x0001c800);
            p = color(p, key[3 + u], 1);
            p = quad(p, 0x04000e00, 0x1c9dc804, 0x0001c808, 0x0001c800);
            p = quad(p, 0x02001000, 0x1c9dc800, 0x0001c804, 0x0001c800);
            break;
        case 4:
            p = quad(p, 0x83000e00, 0x1c9dc800, 0x0001c804, 0x0001c800);
            p = quad(p, 0x02001000, 0x1c9dc800, 0x0001c804, 0x0001c800);
            break;
        }
    }
    if (flags & (GFX2_RS_SPECULAR | GFX2_RS_FOG))
        p = quad(p, 0x01005e02, 0x1c9dc801, 0x0001c800, 0x3fe1c800);
    if (flags & GFX2_RS_SPECULAR)
        p = quad(p, 0x83000e00, 0x1c9dc800, 0x0001c804, 0x0001c800);
    if (flags & GFX2_RS_FOG) {
        p = quad(p, 0x03000e04, 0x1c9dc800, 0x0001c802, 0x0001c800);
        p = color(p, fog, -1);
        p = quad(p, 0x04000e00, 0x1c9dfe04, 0x0001c808, 0x0001c802);
        p = color(p, fog, 1);
    }
    quad(p, 0x01401e81, 0x1c9dc800, 0x0001c800, 0x0001c800);
}

int gf3d_fragment_check(struct gf_v2 *g, const struct gfx2_ext *x,
                        const struct gfx2_3d_state *st, struct gf3d_need *need)
{
    ++need->frags;
    need->words += 6;
    return 0;
}

static int upload(struct gf_v2 *g, u32 first, u32 count, u32 dl)
{
    struct gf3_surface dst = {
        .off = gf3d.base, .bytes = GF3D_FENCE_OFF, .pitch = GF3D_FRAG_BYTES,
        .width = SLOT_WORDS, .height = GF3D_FENCE_OFF / GF3D_FRAG_BYTES,
        .fmt = GF3_ARGB8888, .reservation_id = gf3d.node.value.reservation_id,
        .generation = gf3d.node.value.generation
    };
    struct gf3_rect r = {0, first, SLOT_WORDS, count};
    struct gf3_ram ram = {staging, count * GF3D_FRAG_BYTES, GF3D_FRAG_BYTES};
    struct gf2_fence fence;
    int rc = gf3_ifc_emit(g->g3, &dst, r, &ram, dl);
    /* Order the 2D write before the 3D fetch on this channel. */
    if (!rc) rc = gf2_fence_emit(g->ch, &fence, dl);
    return rc;
}

static int fragment_room(struct gf_v2 *g, u32 count, u32 dl)
{
    if (gf3d.frag.at <= GF3D_FRAG_SLOTS - count) return 0;
    struct gf2_fence fence;
    if (gf2_fence_emit(g->ch, &fence, dl) || gf2_fence_wait(g->ch, fence, dl))
        return OS32_ERR_IO;
    gf3d.frag = (struct gf3d_frag_cursor){0};
    for (u32 i = 0; i < 4; ++i) gf3d.quad[i].have = false;
    gf3d.quad_words = NULL;
    return 0;
}

int gf3d_fragment_upload(struct gf_v2 *g, const struct gfx2_ext *x, u32 dl)
{
    if (fragment_room(g, GF3D_FRAG_LIST_MAX, dl)) return OS32_ERR_IO;
    replay = gf3d.frag;
    struct gf3d_frag_cursor c = replay;
    struct gfx2_3d_state st = {0};
    const GFX2_ExtHeader *p = NULL;
    u32 count = 0;
    while ((p = gfx2_ext_next(x, p))) {
        struct gfx2_rect r;
        gfx2_3d_apply(&st, p);
        if (p->code != GFX2_EXT_3D_DRAW || (st.program[0] && st.program[0]->lang) ||
            !gfx2_3d_rect(x, &st, 0, &r) || !advance(&c, &st)) continue;
        build_fragment(staging[count++], c.key);
        if (count == BATCH) {
            if (upload(g, c.at - count, count, dl)) return OS32_ERR_IO;
            count = 0;
        }
    }
    if (count && upload(g, c.at - count, count, dl)) return OS32_ERR_IO;
    gf3d.frag = c;
    return 0;
}

int gf3d_fragment(struct gf_v2 *g, const struct gfx2_ext *x,
                  const struct gfx2_3d_state *st, u32 dl)
{
    advance(&replay, st);
    u32 addr = gf3d.base + replay.slot * GF3D_FRAG_BYTES;
    GF3D_EMIT(g->ch, dl, 0x08e4, addr | 1);
    GF3D_EMIT(g->ch, dl, 0x1d60, 3U << 24 | (replay.key[2] & GFX2_TX_KEY ? 0x80 : 0));
    GF3D_EMIT(g->ch, dl, 0x0b40, 0);
    return 0;
}

void gf3d_fragment_caps(GFX2_Caps *o)
{
    o->tier3d_now = 1;
    o->max_tex_stages = 2;
}

int gf3d_slot_upload(struct gf_v2 *g, u32 slot, const u32 *words, u32 n, u32 dl)
{
    for (u32 i = 0; i < n; ++i)
        le32_wr(&staging[i / SLOT_WORDS][i % SLOT_WORDS], words[i]);
    return upload(g, slot, (n + SLOT_WORDS - 1) / SLOT_WORDS, dl);
}

int bind_fragment(struct gf_v2 *g, u32 slot, u32 control, u32 dl)
{
    GF3D_EMIT(g->ch, dl, 0x08e4, (gf3d.base + slot * GF3D_FRAG_BYTES) | 1);
    GF3D_EMIT(g->ch, dl, 0x1d60, control);
    GF3D_EMIT(g->ch, dl, 0x0b40, 0);
    return 0;
}

int gf3d_fragment_put(struct gf_v2 *g, const u32 *words, u32 n, u32 control, u32 dl)
{
    if (gf3d.quad_words != words) {
        if (fragment_room(g, 1, dl)) return OS32_ERR_IO;
        int rc = gf3d_slot_upload(g, gf3d.frag.at, words, n, dl);
        if (rc) return rc;
        gf3d.quad_slot = gf3d.frag.at++;
        gf3d.quad_words = words;
    }
    return bind_fragment(g, gf3d.quad_slot, control, dl);
}

int gf3d_fragment_one(struct gf_v2 *g, const struct gfx2_ext *x,
                      const struct gfx2_3d_state *st, u32 dl)
{
    const GFX2_3dTexture *t = st->tex[0];
    u32 kind = !t ? 0 : (t->flags & GFX2_TX_KEY) ? 3 : t->env == 0 ? 1 : 2;
    struct gf3d_frag_cursor c = gf3d.quad[kind];
    if (advance(&c, st)) {
        if (fragment_room(g, 1, dl)) return OS32_ERR_IO;
        c.slot = gf3d.frag.at;
        c.at = c.slot + 1;
        build_fragment(staging[0], c.key);
        if (upload(g, c.slot, 1, dl)) return OS32_ERR_IO;
        gf3d.frag.at = c.at;
        gf3d.quad[kind] = c;
    }
    return bind_fragment(g, c.slot, 3U << 24 | (c.key[2] & GFX2_TX_KEY ? 0x80 : 0), dl);
}
