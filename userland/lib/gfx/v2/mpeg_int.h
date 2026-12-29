#ifndef OS32_MPEG_INT_H
#define OS32_MPEG_INT_H
#include "gx_internal.h"
#include "os32_gfx2_mpeg.h"

static inline u32 mpeg_parts(const GFX2_MpegMacroblock *mb)
{
    if (!mb->pred) return 0;
    if (mb->pred == GFX2_MPEG_PRED_SPLIT16X8) return 2;
    return mb->picture || mb->pred == GFX2_MPEG_PRED_FRAME ? 1 : 2;
}

int mpeg_planes(GX *g, const GFX2_MpegMacroblock *const *mb, u32 n);
int mpeg_picture(const GFX2_MpegMacroblock *mb);
int mpeg_shape(const GFX2_MpegMacroblock *mb, const GFX2_MpegMacroblock *first);

struct mpeg_view {
    u8 *base;
    u32 pitch;   /* bytes per physical row */
    u32 w, h;    /* component samples in frame coordinates */
    u32 step, byte;  /* bytes per cell and component offset */
};

struct mpeg_tap {
    struct mpeg_view src;
    u32 parity;
    int dx, dy;  /* half samples in the reference grid */
};

struct mpeg_part {
    u32 count;
    struct mpeg_tap tap[2];
};

struct mpeg_plan {
    const GFX2_MpegMacroblock *cmd;
    struct mpeg_view dst;
    struct mpeg_part part[2];
    u32 rows;    /* component macroblock height */
};

u8 mpeg_predict(const struct mpeg_plan *plan, u32 x, u32 y);
void mpeg_residual(const GFX2_MpegMacroblock *c, u32 b, const short *coeff, short residual[64]);
extern const short mpeg_basis[8][8];
int mpeg_idct_dc(const short in[64], short out[64]);
void mpeg_idct(const short in[64], short out[64]);
void mpeg_iq(const GFX2_MpegMacroblock *cmd, unsigned b, const short *level, short out[64]);
/* CPU ごとの速い版 (x86/・ppc/)。使えない CPU では 0 を返す。 */
int mpeg_idct_fast(const short in[64], short out[64]);
int mpeg_iq_fast(const GFX2_MpegMacroblock *cmd, unsigned b, const short *level, short out[64]);
#endif
