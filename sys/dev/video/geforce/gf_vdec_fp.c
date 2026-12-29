/* DVD_SHADER_DESIGN §3-2。語の並びは g3d_asm_fp.c の emit と同じ。 */
#include "gf_v2.h"
#include "gf_vdec.h"

enum { MOV = 1, MUL = 2, ADD = 3, MAD = 4, MINIMUM = 8, MAXIMUM = 9, TEX = 23 };
enum { XYZW = 0xe4, ZYXW = 0xc6, XXXX = 0, YYYY = 0x55, ZZZZ = 0xaa };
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
    u32 id = comp * 3 + refs, slot = GF3D_FRAG_SLOTS + 2 * id;
    if (!(gf3d.vdec_fp & (1u << id))) {
        static u32 words[512];  /* 前景 1 本。2 枠ぶんをスタックに置かない。 */
        u32 *end = fp_out(fp_resid(words, comp, refs));
        if (gf3d_slot_upload(g, slot, words, end - words, dl)) return OS32_ERR_IO;
        gf3d.vdec_fp |= 1u << id;
    }
    return bind_fragment(g, slot, 5U << 24, dl);
}
