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
    u32 step;  /* bytes per cell */
};

int mpeg_cpu_begin(GX *g, const GFX2_MpegHead *head);
const u32 *mpeg_cpu_run(const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level);
void mpeg_cpu_end(void);
const u32 *mpeg_cpu(const GFX2_MpegHead *head, const GFX2_MpegItem *mb, u32 n, const u32 *level,
              struct mpeg_view views[3][3]);
int mpeg_fast_have(void);
/* w は 8 の倍数。mode の bit 0,1 の方向だけ右に step、下に 1 行余分に読める。
   bit 2 は dst との平均。速い版が 0 を返したら C で処理する。
   dst は控え (16 B 整列) か面。面の時は幅 8N で、整列の約束は無い。src も整列の約束は無い。
   mpeg_add_fast の dst は控えの中の 8 画素の block で、8 B 整列。res は 16 B 整列。
   PowerPC の呼び手のスタックでは 8 B までしか揃わない事がある。ppc の版は 8 B 整列で受ける。 */
int mpeg_mc_fast(u8 *dst, u32 dstride, const u8 *src, u32 sstride, u32 w, u32 h, u32 mode, u32 step);
int mpeg_add_fast(u8 *dst, u32 dstride, const short res[64], u32 pred);
/* 動画の層の面へ 1 行写す。キャッシュの効かない面なので、1 回の書きを大きくする。dst は 16 B 整列。 */
int mpeg_row_fast(u8 *dst, const u8 *src, u32 n);
void mpeg_residual(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b, const u32 *level, short residual[64]);
extern const short mpeg_basis[8][8];
void mpeg_idct_flat(int dc, int tail, short out[64]);
void mpeg_idct(const short in[64], short out[64]);
/* x86: mpeg_fast_have() を絵の入口で確認。4 個の組だけ処理し、sum は偶奇を渡す。
   行列作成を含め、最後に mpeg_iq_end() を 1 回呼ぶ。 */
void mpeg_iq_matrix(const u8 matrix[64], u32 scale, i16 weight[64]);
u32 mpeg_iq_fast(const i16 weight[64], int intra, int odd, const u32 *level,
                 u32 n, u32 *out, int *sum, u32 **tail);
void mpeg_iq_end(void);
u32 mpeg_iq_words(const u8 matrix[64], u32 scale, int intra, int odd, const u32 *level, u32 n, u32 *out);
u32 mpeg_iq_picture(const GFX2_MpegHead *head, const GFX2_MpegItem *item, u32 count,
                    const u32 *level, u32 *out, u32 room);
int mpeg_run(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *item,
             u32 count, const u32 *level);
/* CPU ごとの速い版 (x86/・ppc/)。使えない CPU では 0 を返す。 */
int mpeg_flat_fast(int dc, int tail, short out[64]);
int mpeg_residual_fast(const GFX2_MpegHead *head, const GFX2_MpegItem *c, u32 b,
                       const u32 *level, short residual[64]);
int mpeg_idct_fast(const short in[64], short out[64]);
#endif
