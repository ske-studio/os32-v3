#ifndef OS32_MPEG_INT_H
#define OS32_MPEG_INT_H
#include "gx_internal.h"
#include "os32_gfx2_mpeg.h"

static inline u32 mpeg_parts(const GFX2_MpegHead *head, const GFX2_MpegItem *mb)
{
    if (!mb->pred) return 0;
    if (mb->pred == GFX2_MPEG_PRED_SPLIT16X8) return 2;
    return head->picture || mb->pred == GFX2_MPEG_PRED_FRAME ? 1 : 2;
}

int mpeg_planes(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level);
int mpeg_picture(const GFX2_MpegHead *c);
int mpeg_shape(const GFX2_MpegHead *head, const GFX2_MpegItem *c);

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
    const GFX2_MpegHead *head;
    const GFX2_MpegItem *item;
    struct mpeg_view dst;
    struct mpeg_part part[2];
    u32 rows;    /* component macroblock height */
};

u8 mpeg_predict(const struct mpeg_plan *plan, u32 x, u32 y);
void mpeg_residual(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b, const u32 *level, short residual[64]);
extern const short mpeg_basis[8][8];
int mpeg_idct_dc(const short in[64], short out[64]);
void mpeg_idct(const short in[64], short out[64]);
u32 mpeg_iq_words(const u8 matrix[64], u32 scale, int intra, const u32 *level, u32 n, u32 *out);
u32 mpeg_iq_picture(const GFX2_MpegHead *head, const GFX2_MpegItem *item, u32 count,
                    const u32 *level, u32 *out, u32 room);
int mpeg_run(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *item,
             u32 count, const u32 *level);
/* CPU ごとの速い版 (x86/・ppc/)。使えない CPU では 0 を返す。 */
int mpeg_idct_fast(const short in[64], short out[64]);
#endif
