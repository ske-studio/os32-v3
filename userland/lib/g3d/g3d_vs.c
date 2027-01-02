#include "g3d_int.h"
#include <stddef.h>
#include <string.h>

/* GFX3D_VS_DESIGN §3 */
static const u32 vs_code[41][4] = {
    /* H */
    {0x401f9c6c, 0x01c0000d, 0x8106c0c3, 0x60411f80}, /*  0 DP4 o.pos.x, in.pos, c[0] */
    {0x401f9c6c, 0x01c0100d, 0x8106c0c3, 0x60409f80}, /*  1 DP4 o.pos.y, in.pos, c[1] */
    {0x401f9c6c, 0x01c0200d, 0x8106c0c3, 0x60405f80}, /*  2 DP4 o.pos.z, in.pos, c[2] */
    {0x401f9c6c, 0x01c0300d, 0x8106c0c3, 0x60403f80}, /*  3 DP4 o.pos.w, in.pos, c[3] */
    {0x401f9c6c, 0x0040080d, 0x8106c083, 0x6041ff9c}, /*  4 MOV o.tex0, in.tex0 */
    {0x401f9c6c, 0x0040090d, 0x8106c083, 0x6041ffa0}, /*  5 MOV o.tex1, in.tex1 */
    {0x00041c6c, 0x0040800d, 0x8186c083, 0x6041effc}, /*  6 MOV r8, c[8] */
    {0x00039c6c, 0x00400000, 0x9086c083, 0x6041effc}, /*  7 MOV r7, r8.xxxy         鏡面の和 (0,0,0,1) */
    {0x00031c6c, 0x0040700d, 0x8186c083, 0x6041effc}, /*  8 MOV r6, c[7]            色の和の初め */
    /* E: 視点の空間の位置 r0 と法線 r1 */
    {0x00001c6c, 0x01c0400d, 0x8106c0c3, 0x60410ffc}, /*  9 DP4 r0.x, in.pos, c[4] */
    {0x00001c6c, 0x01c0500d, 0x8106c0c3, 0x60408ffc}, /* 10 DP4 r0.y, in.pos, c[5] */
    {0x00001c6c, 0x01c0600d, 0x8106c0c3, 0x60404ffc}, /* 11 DP4 r0.z, in.pos, c[6] */
    {0x00009c6c, 0x0140420d, 0x8106c0c3, 0x60410ffc}, /* 12 DP3 r1.x, in.normal, c[4] */
    {0x00009c6c, 0x0140520d, 0x8106c0c3, 0x60408ffc}, /* 13 DP3 r1.y, in.normal, c[5] */
    {0x00009c6c, 0x0140620d, 0x8106c0c3, 0x60404ffc}, /* 14 DP3 r1.z, in.normal, c[6] */
    {0x00009c6c, 0x0140000d, 0x8286c143, 0x60402ffc}, /* 15 DP3 r1.w, r1, r1 */
    {0x00009c6c, 0x0280007f, 0x82aa8843, 0x60402ffc}, /* 16 MAX r1.w, r1.w, r8.z */
    {0x001f9c6c, 0x2000000d, 0x8106c09f, 0xe0a200fc}, /* 17 RSQ r1.w, r1.w */
    {0x00009c6c, 0x0080000d, 0x82bfc143, 0x6041cffc}, /* 18 MUL r1.xyz, r1, r1.w */
    {0x00021c6c, 0x0040007f, 0x9086c083, 0x60402ffc}, /* 19 MOV r4.w, r8.w          LIT の指数 */
    /* L: 光 1 個 */
    {0x00011c6c, 0x0100908d, 0x80bfc0c3, 0x6061cffc}, /* 20 MAD r2.xyz, -r0, c[9].w, c[9]   pos − kind × 位置 */
    {0x00011c6c, 0x0140000d, 0x8486c243, 0x60402ffc}, /* 21 DP3 r2.w, r2, r2 */
    {0x00019c6c, 0x0280007f, 0x84aa8843, 0x60402ffc}, /* 22 MAX r3.w, r2.w, r8.z */
    {0x001f9c6c, 0x2000000d, 0x8106c09f, 0xe1a201fc}, /* 23 RSQ r3.w, r3.w */
    {0x00011c6c, 0x0080000d, 0x84bfc343, 0x6041cffc}, /* 24 MUL r2.xyz, r2, r3.w    L */
    {0x00011c6c, 0x0080007f, 0x84bfc343, 0x60402ffc}, /* 25 MUL r2.w, r2.w, r3.w    距離 */
    {0x00011c6c, 0x0100a07f, 0x84bfc0ca, 0xa4202ffc}, /* 26 MAD r2.w, r2.w, c[10].w, r8.y   1 − 距離 / range */
    {0x00011c6c, 0x0280007f, 0x84800843, 0x60402ffc}, /* 27 MAX r2.w, r2.w, r8.x    減衰 */
    {0x00021c6c, 0x0140000d, 0x8286c243, 0x60410ffc}, /* 28 DP3 r4.x, r1, r2        N·L */
    {0x00019c6c, 0x00c0000d, 0x8486c080, 0xa421cffc}, /* 29 ADD r3.xyz, r2, r8.xxyy L + (0,0,1) */
    {0x00019c6c, 0x0140000d, 0x8686c343, 0x60402ffc}, /* 30 DP3 r3.w, r3, r3 */
    {0x00019c6c, 0x0280007f, 0x86aa8843, 0x60402ffc}, /* 31 MAX r3.w, r3.w, r8.z */
    {0x001f9c6c, 0x2000000d, 0x8106c09f, 0xe1a201fc}, /* 32 RSQ r3.w, r3.w */
    {0x00019c6c, 0x0080000d, 0x86bfc343, 0x6041cffc}, /* 33 MUL r3.xyz, r3, r3.w    H */
    {0x00021c6c, 0x0140000d, 0x8286c343, 0x60408ffc}, /* 34 DP3 r4.y, r1, r3        N·H */
    {0x001f9c6c, 0x3800000d, 0x8106c083, 0x622c02fc}, /* 35 LIT r5.yz, r4 */
    {0x00029c6c, 0x0080000d, 0x8abfc243, 0x6040cffc}, /* 36 MUL r5.yz, r5, r2.w */
    {0x00031c6c, 0x0100a02a, 0x8a86c0c3, 0x6321cffc}, /* 37 MAD r6.xyz, r5.y, c[10], r6 */
    {0x00039c6c, 0x0100b055, 0x0a86c0c3, 0x63a1cffc}, /* 38 MAD r7.xyz, r5.z, c[11], r7 */
    /* T */
    {0x441f9c6c, 0x0080030d, 0x8106c643, 0x6041ff84}, /* 39 MUL.sat o.col0, in.col0, r6 */
    {0x441f9c6c, 0x0040000d, 0x8e86c083, 0x6041ff89}, /* 40 MOV.sat o.col1, r7      終わり */
};

void g3d_vs_raster(const G3D *d, GFX2_3dRaster *r)
{
    float v[4];
    g3d_viewport(d, v);
    float w = v[2] / 2, h = v[3] / 2;
    float scale[] = {w, -h, 0.5f, 0}, translate[] = {v[0] + w, v[1] + h, 0.5f, 0};
    memcpy(r->scale, scale, sizeof(scale));
    memcpy(r->translate, translate, sizeof(translate));
    r->znear = 0;
    r->zfar = 0x3f800000;
}

static u32 constants(void *dst, u32 first, u32 count)
{
    u32 bytes = offsetof(GFX2_3dConstant, v) + 16 * count;
    GFX2_3dConstant c = {.h={GFX2_EXT_3D_CONSTANT, bytes}, .first=first, .count=count};
    memcpy(dst, &c, offsetof(GFX2_3dConstant, v));
    return bytes;
}

u32 g3d_vs_emit(G3D *d, void *dst)
{
    unsigned char *p = dst;
    u32 n = d->nlight;
    if (d->tl_on != 1 + n) {
        u32 words = n ? 88 + 76 * n : 44;
        u32 head = offsetof(GFX2_3dProgram, code);
        GFX2_3dProgram prog = {.h={GFX2_EXT_3D_PROGRAM, head + 4 * words}, .stage=1,
            .lang=1, .words=words, .in_mask=n ? 0x30d : 0x309, .out_mask=0xc003};
        memcpy(p, &prog, head);
        p += head;
        u32 prefix = n ? 320 : 144;
        memcpy(p, vs_code, prefix);
        p += prefix;
        for (u32 j = 0; j < n; ++j) {
            memcpy(p, vs_code[20], 304);
            u32 *code = (void *)p;
            u32 shift = (3 * j) << 12;
            code[1] += shift;
            code[25] += shift;
            code[69] += shift;
            code[73] += shift;
            p += 304;
        }
        memcpy(p, vs_code[39], 32);
        p += 32;
        d->tl_on = 1 + n;
    }
    if (d->tl_dirty & 1) {
        float (*c)[4] = (void *)(p + offsetof(GFX2_3dConstant, v));
        p += constants(p, 0, 7);
        memcpy(c, d->mvp.m, 64);
        for (int i = 0; i < 4; ++i) c[2][i] = 2 * c[2][i] - c[3][i];
        memcpy(c + 4, d->mv.m, 48);
    }
    if (d->tl_dirty & 2) {
        float (*c)[4] = (void *)(p + offsetof(GFX2_3dConstant, v));
        p += constants(p, 7, 2 + 3 * n);
        const G3D_Material *m = &d->mat;
        float ambient[3] = {0};
        for (u32 j = 0; j < n; ++j) {
            const G3D_Light *l = &d->light[j];
            float (*a)[4] = c + 2 + 3 * j;
            memcpy(a, l->pos, 12);
            a[0][3] = l->kind ? 1 : 0;
            for (int i = 0; i < 3; ++i) {
                ambient[i] += l->ambient[i];
                a[1][i] = m->diffuse[i] * l->color[i];
                a[2][i] = m->specular[i] * l->color[i];
            }
            a[1][3] = l->kind && l->range > 0 ? -1.0f / l->range : 0;
            a[2][3] = 0;
        }
        for (int i = 0; i < 3; ++i) c[0][i] = n ? m->ambient[i] * ambient[i] : 1;
        c[0][3] = n ? m->diffuse[3] : 1;
        c[1][0] = 0;
        c[1][1] = 1;
        c[1][2] = 1e-20f;
        c[1][3] = m->power <= 0 ? 0 : m->power >= 128 ? 128 : (int)(m->power + 0.5f);
    }
    d->tl_dirty = 0;
    return p - (unsigned char *)dst;
}
