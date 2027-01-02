#ifndef OS32_GFX2_MPEG_H
#define OS32_GFX2_MPEG_H

#include "os32_gfx2.h"
#include "os32_gfx2_draw.h"
#include "os32_gfx2_video.h"

typedef struct {
    unsigned char ref, parity;  /* ref: 0 unused, 1/2 select src[0/1] */
    short dx, dy;
} GFX2_MpegTap;

/* H.262 §7.4 の入口。逆走査後の QF[v][u] を位置 v*8+u で符号の順に積む。
 * INTRA は予測を足し戻した QF[0][0] を先頭に置く (0 も含む、倍率は未適用)。
 * scale = quantiser_scale、dct = dct_type、pred = 動きの型。
 * tap.parity = motion_vertical_field_select、dx/dy = 輝度の vector' (半画素)。 */
#define GFX2_MPEG_WORD(i, v) (((unsigned long)(unsigned short)(v) << 16) | ((unsigned long)(i) << 1))
typedef struct {                        /* 絵の頭。248 B */
    GFX2_VideoFrame dst, src[2];
    unsigned long picture;              /* GFX2_MPEG_PICTURE_* */
    unsigned char matrix[2][64];        /* [0] = INTRA、[1] = ほか。W[v][u] の行の順。4:2:0 だけ (色差用は無い) */
    unsigned long dc_precision;         /* intra_dc_precision (0..3) */
    unsigned long flags;
} GFX2_MpegHead;
#define GFX2_MPEG_HEAD_MPEG1 1u
#define GFX2_MPEG_HEAD_LENT 2u   /* 項目と語は gfx2_mpeg_begin の面にある (level は見ない) */
typedef struct {                        /* 項目 = マクロブロック 1 個。36 B */
    unsigned char mbx, mby, dct, pred, scale, cbp;
    unsigned char n[6];                 /* n[b] = block b (cbp の bit 5 が b = 0) のレベルの語の数 */
    GFX2_MpegTap tap[2][2];             /* 6 B × 4 */
} GFX2_MpegItem;
typedef struct {                        /* 束の中の記録 6。136 B。束にはこの 1 件だけ */
    GFX2_ExtHeader h;                   /* GFX2_EXT_MPEG_BLOCK, 136 */
    GFX2_VideoFrame dst, src[2];
    unsigned long picture, count;       /* count = 項目の数。0 は「この絵を受けるか」の問い */
    GFX2_VideoRef data;                 /* BUFFER の面 (主記憶)。頭から係数の語、終わりに項目 count 個 */
    unsigned long words;                /* 係数の語数。LE、bit 0 は block 末尾、INTRA 直流は −1024 */
} GFX2_MpegRun;

/* One frame or field, alone in an extension list. */
typedef struct {
    GFX2_ExtHeader h;
    GFX2_VideoFrame dst, src[2];  /* Sources in prediction slot order. */
    unsigned long picture, refs;  /* GFX2_MPEG_PICTURE_*, 0..2 sources */
    GFX2_VideoRef res_y, res_c, map;
} GFX2_MpegPicture;

#define GFX2_MPEG_PICTURE_FRAME 0u
#define GFX2_MPEG_PICTURE_TOP 1u
#define GFX2_MPEG_PICTURE_BOTTOM 2u
#define GFX2_MPEG_DCT_FRAME 0u
#define GFX2_MPEG_DCT_FIELD 1u
#define GFX2_MPEG_PRED_INTRA 0u
#define GFX2_MPEG_PRED_FRAME 1u
#define GFX2_MPEG_PRED_FIELD 2u
#define GFX2_MPEG_PRED_SPLIT16X8 3u
#define GFX2_MPEG_PRED_DUAL_PRIME 4u

typedef char gfx2_chk_MpegPicture[sizeof(unsigned long) != 4 || sizeof(GFX2_MpegPicture) == 148 ? 1 : -1];

typedef char gfx2_chk_MpegHead[sizeof(unsigned long) != 4 || sizeof(GFX2_MpegHead) == 248 ? 1 : -1];
typedef char gfx2_chk_MpegItem[sizeof(unsigned long) != 4 || sizeof(GFX2_MpegItem) == 36 ? 1 : -1];
typedef char gfx2_chk_MpegRun[sizeof(unsigned long) != 4 || sizeof(GFX2_MpegRun) == 136 ? 1 : -1];

/* こまの絵 1 枚を提出の面へ直に作る。begin は項目 count 個の置き場を返し、0 なら借りられない (bytes = 圧縮の大きさ)。
   add は項目順に続けて呼ぶ。その後 flags に LENT を立てて gfx2_mpeg_items を 1 回。begin の呼び直しは頭から。end は面を返す。 */
GFX2_MpegItem *gfx2_mpeg_begin(GX *g, unsigned long count, unsigned long bytes);
void gfx2_mpeg_add(const GFX2_MpegHead *head, GFX2_MpegItem *item, unsigned long count, const unsigned long *level);
void gfx2_mpeg_end(void);

/* item は count 個の配列。level は項目順、各項目内は block 順に n[b] 語ずつ並べる。 */
int gfx2_mpeg_items(GX *g, const GFX2_MpegHead *head, const GFX2_MpegItem *item,
                    unsigned long count, const unsigned long *level);
void gfx2_mpeg_route(unsigned long allow);

/* CPU での復元。begin が 0 の時だけ run を項目順に呼び (返り値 = 次の level)、end で閉じる。row_fast は 1 行の写しで、0 なら写していない。 */
int mpeg_cpu_begin(GX *g, const GFX2_MpegHead *head);
const unsigned long *mpeg_cpu_run(const GFX2_MpegHead *head, const GFX2_MpegItem *mb, unsigned long n, const unsigned long *level);
void mpeg_cpu_end(void);
int mpeg_row_fast(unsigned char *dst, const unsigned char *src, unsigned long n);

#endif
