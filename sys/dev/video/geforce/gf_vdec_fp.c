/* DVD_SHADER_DESIGN §3-2。語の並びは g3d_asm_fp.c の emit と同じ。 */
#include "gf_v2.h"
#include "gf_vdec.h"

enum { MOV = 1, MUL = 2, ADD = 3, MAD = 4, MINIMUM = 8, MAXIMUM = 9, FLR = 17, TEX = 23 };
enum { XYZW = 0xe4, ZYXW = 0xc6, XXXX = 0, YYYY = 0x55, ZZZZ = 0xaa, WWWW = 0xff };
#define REG(r, swz) ((r) << 2 | (swz) << 9)
#define IMM(swz) (2 | (swz) << 9)
#define UNUSED_SRC 0x1c801U

static u32 *insn(u32 *w, u32 op, u32 dst, u32 mask, u32 a, u32 b, u32 c)
{
    w[0] = op << 24 | dst << 1 | mask << 9;
    w[1] = a | (7 << 18) | (XYZW << 21);
    w[2] = b;
    w[3] = c;
    return w + 4;
}

static u32 *constant(u32 *w, u32 x, u32 y)
{
    w[0] = x;
    w[1] = y;
    w[2] = w[3] = 0;
    return w + 4;
}

/* r2 = (X,Y,X+hx,Y+D)、r3・r4 = 4 点の和と次の点、口 0・1 の予測は r5・r7、語 b は r6・r8。 */
static u32 *fp_slot(u32 *w, u32 comp, u32 u)
{
    u32 pred = 5 + 2*u, word_b = pred + 1;
    int n = comp ? 2 : 4;
    for (u32 i = 0; i < 2; ++i) {
        u32 dst = i ? word_b : 3;
        u32 *tex = w;
        w = insn(w, TEX, dst, 15, 1 | (XYZW << 9), UNUSED_SRC, UNUSED_SRC);
        tex[0] |= (5 << 13) | ((3 + 2*u + i) << 17);  /* tex1 */
        w = insn(w, MAD, dst, 15, REG(dst, XYZW), IMM(XXXX), IMM(YYYY));
        w = constant(w, gf3d_f32(255, 1), gf3d_f32(1, 2));
        w = insn(w, FLR, dst, 15, REG(dst, XYZW), UNUSED_SRC, UNUSED_SRC);
    }

    /* 語 a の yw が上位、zx が下位。tex0 の t は場の行。 */
    w = insn(w, MAD, 2, 3, REG(3, 0xdd), IMM(XXXX), REG(3, 0x22));
    w = constant(w, gf3d_f32(256, 1), 0);
    w = insn(w, ADD, 2, 3, REG(2, XYZW), IMM(XYZW), UNUSED_SRC);
    w = constant(w, gf3d_f32(-8192 - n + 1, 2), gf3d_f32(-8193, 2));
    u32 *mad = w;
    w = insn(w, MAD, 2, 3, 1 | (XYZW << 9), IMM(XYZW), REG(2, XYZW));
    mad[0] |= 4 << 13;
    w = constant(w, gf3d_f32(1, 1), gf3d_f32(2, 1));
    w = insn(w, ADD, 2, 12, REG(2, 0x44), REG(word_b, 0x66), UNUSED_SRC);

    for (int j = 0; j < n; ++j) {
        static const u32 coord[] = {XYZW, 0xe6, 0xec, 0xee};  /* xy, zy, xw, zw */
        if (j) {
            w = insn(w, ADD, 2, 5, REG(2, XYZW), IMM(XXXX), UNUSED_SRC);
            w = constant(w, gf3d_f32(1, 1), 0);
        }
        for (int k = 0; k < 4; ++k) {
            u32 *tex = w;
            w = insn(w, TEX, k ? 4 : 3, 15, REG(2, coord[k]), UNUSED_SRC, UNUSED_SRC);
            tex[0] |= u << 17;
            if (k) w = insn(w, ADD, 3, 15, REG(3, XYZW), REG(4, XYZW), UNUSED_SRC);
        }
        /* Y は x、CbCr は yz を 1 組ずつ並べる。 */
        u32 mask = (comp ? 3 : 1) << (j << comp);
        w = insn(w, MAD, pred, mask, REG(3, comp ? 0x99 : XXXX), IMM(XXXX), IMM(YYYY));
        w = constant(w, gf3d_f32(255, 4), gf3d_f32(9, 16));
    }
    w = insn(w, FLR, pred, 15, REG(pred, XYZW), UNUSED_SRC, UNUSED_SRC);
    w = insn(w, MUL, pred, 15, REG(pred, XYZW), REG(word_b, XXXX), UNUSED_SRC);
    w = insn(w, MUL, pred, 15, REG(pred, XYZW), IMM(XXXX), UNUSED_SRC);
    return constant(w, gf3d_f32(1, 2), 0);
}

static u32 *fp_mix(u32 *w)
{
    w = insn(w, ADD, 5, 15, REG(5, XYZW), REG(7, XYZW), UNUSED_SRC);
    w = insn(w, ADD, 5, 15, REG(5, XYZW), IMM(XXXX), UNUSED_SRC);
    w = constant(w, gf3d_f32(9, 16), 0);
    return insn(w, FLR, 5, 15, REG(5, XYZW), UNUSED_SRC, UNUSED_SRC);
}

/* r2 = 座標、r3 = 残差の texel、r4 = Y 4 個または CbCr 2 組。 */
static u32 *fp_resid(u32 *w, u32 comp, u32 refs)
{
    int n = comp ? 2 : 4;
    for (int j = 0; j < n; ++j) {
        u32 mask = (comp ? 3 : 1) << (j << comp);
        /* tex0 (入力 4) + (j - e, 0)、残差は unit 2 */
        u32 *add = w;
        w = insn(w, ADD, 2, 3, 1 | (XYZW << 9), IMM(XYZW), UNUSED_SRC);
        add[0] |= 4 << 13;
        w = constant(w, gf3d_f32(2*j - n + 1, 2), 0);
        u32 *tex = w;
        w = insn(w, TEX, 3, 15, REG(2, XYZW), UNUSED_SRC, UNUSED_SRC);
        tex[0] |= 2 << 17;

        /* Cb・Cr の下位は zxzx、上位は ywyw。intra は rf = 1。 */
        u32 lo = comp ? 0x22 : YYYY, hi = comp ? 0xdd : ZZZZ;
        w = insn(w, MAD, 4, mask, REG(3, lo), IMM(XXXX), IMM(YYYY));
        w = constant(w, gf3d_f32(255, 1), gf3d_f32(-256, 1));
        w = insn(w, MAD, 4, mask, REG(3, hi), IMM(XXXX), REG(4, XYZW));
        w = constant(w, gf3d_f32(65280, 1), 0);
    }
    if (refs) w = insn(w, MAD, 4, 15, REG(4, XYZW), REG(6, WWWW), REG(5, XYZW));
    return w;
}

static u32 *fp_out(u32 *w)
{
    w = insn(w, MAXIMUM, 4, 15, REG(4, XYZW), IMM(XXXX), UNUSED_SRC);
    w = constant(w, 0, 0);
    w = insn(w, MINIMUM, 4, 15, REG(4, XYZW), IMM(XXXX), UNUSED_SRC);
    w = constant(w, gf3d_f32(255, 1), 0);
    w = insn(w, ADD, 4, 15, REG(4, XYZW), IMM(XXXX), UNUSED_SRC);
    w = constant(w, gf3d_f32(1, 4), 0);
    w = insn(w, MUL, 4, 15, REG(4, XYZW), IMM(XXXX), UNUSED_SRC);
    w = constant(w, gf3d_f32(1, 255), 0);
    u32 *out = w;
    w = insn(w, MOV, 0, 15, REG(4, ZYXW), UNUSED_SRC, UNUSED_SRC);
    out[0] |= 128 | 1;  /* o.color、終端 */
    return w;
}

int gf_vdec_program(struct gf_v2 *g, u32 comp, u32 refs, u32 dl)
{
    u32 id = comp * 3 + refs, slot = GF3D_FRAG_SLOTS + 3 * id;
    if (!(gf3d.vdec_fp & (1u << id))) {
        static u32 words[768];  /* 前景 1 本。3 枠ぶんをスタックに置かない。 */
        u32 *w = refs ? fp_slot(words, comp, 0) : words;
        if (refs == 2) w = fp_mix(fp_slot(w, comp, 1));
        u32 *end = fp_out(fp_resid(w, comp, refs));
        if (gf3d_slot_upload(g, slot, words, end - words, dl)) return OS32_ERR_IO;
        gf3d.vdec_fp |= 1u << id;
    }
    return bind_fragment(g, slot, (5U + 2 * refs) << 24, dl);
}
