#ifndef OS32_KKC_H
#define OS32_KKC_H

#include "types.h"

#define KKC_MAX_CHARS 127     /* kana_buf[128] (ime.h:82) に入る字の最大。位置は字の番号 */
#define KKC_MAX_SEG 24
#define KKC_MAX_CAND 32       /* = IME_MAX_RESULTS (ime.h:33) */
#define KKC_E_FORMAT (-1)     /* magic・format・id_hash が合わない */
#define KKC_E_ARG (-2)        /* 引数が範囲の外 */
#define KKC_E_FULL (-3)       /* 格子・表記の置き場・文節の数・出力の cap のどれかが足りない */
#define KKC_E_IO (-4)         /* block() が NULL を返した */
typedef struct Kkc Kkc;       /* work の先頭に Rust が置く。C は中を見ない */
typedef struct {
    const u8 *head; u32 head_bytes;   /* 辞書の頭 (ヘッダ + 索引) */
    const u8 *conn; u32 conn_bytes;   /* 連接の表。NULL・0 = 表なし (kkc_exact だけ使える) */
    const u8 *(*block)(void *io, u32 index); void *io;   /* 1 KiB の塊 */
} KkcSetup;
typedef struct { u8 start, end, cands, flags; } KkcSeg;  /* 4 B。位置は字。cands・flags が 0 */
Kkc *ime_kkc_active(void);
Kkc *ime_kkc_dictionary(void);
u32 kkc_work_bytes(void);
int kkc_open(Kkc *k, u32 work_bytes, const KkcSetup *s);            /* 0 / 負 */
int kkc_feed(Kkc *k, const u8 *kana, u32 bytes);                    /* かな全体。前と同じ頭は残し差分だけ引く。戻り = 字数。負なら convert を呼ばない (頭の字だけが残る) */
int kkc_add_word(Kkc *k, const u8 *yomi, u32 yb, const u8 *surf, u32 sb); /* 新しい順。次の feed まで有効。追加数。FULL なら追加をやめて convert してよい */
int kkc_convert(Kkc *k, const u8 *cut, KkcSeg *out, u32 max);       /* cut[128]: 0 自由、1 切る、2 切らない。戻り = 文節の数。
                                                                     * 伸縮の時は前の全文節も境目 1・内部 2 にする (次の語で前の区切りが動くため)。前の表記は C の写しが正 */
int kkc_cands(Kkc *k, u32 seg); /* 候補数。末尾はひらがな・カタカナ */
int kkc_exact(Kkc *k, const u8 *kana, u32 bytes);                   /* 単文節: 読みが全部合う語の一覧を作る。戻り = 数 */
int kkc_text(const Kkc *k, u32 cand, char *out, u32 cap);           /* 今の一覧の候補の表記 (NUL つき)。戻り = byte 数 */
int kkc_head(const Kkc *k, u32 cand, char *yomi, u32 ycap, char *surf, u32 scap); /* cands 後、成功 0。選んだ語そのもの。末尾 2 件は両方空 = 学習しない */
STATIC_ASSERT(sizeof(KkcSetup) == 24, kkc_setup_size);
STATIC_ASSERT(sizeof(KkcSeg) == 4, kkc_seg_size);
__attribute__((noreturn)) void kkc_panic(void);

#endif
