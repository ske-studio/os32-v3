#ifndef MPV_VLC_H
#define MPV_VLC_H
#include "media_int.h"

enum { MPV_ADDR, MPV_I, MPV_P, MPV_B, MPV_PATTERN, MPV_MOVE, MPV_COEFF,
       MPV_INTRA, MPV_SCAN, MPV_MATRIX, MPV_TREES = MPV_INTRA + 1 };
typedef struct __attribute__((may_alias)) { s16 index, value; } MpvNode;
const MpvNode *mpv_plm_tree(int id);
typedef struct {
    const MpvNode *tree;
    MpvNode first[256];   /* index = length, 0 for subtree, 255 for invalid */
} MpvTable;
typedef struct { const u8 *p; u32 pos, end; int bad; } MpvBits;

static inline u32 mpv_peek(const MpvBits *b, unsigned n)
{
    uint32_t word;
    __builtin_memcpy(&word, b->p + (b->pos >> 3), 4);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    word = __builtin_bswap32(word);
#endif
    return (word << (b->pos & 7)) >> (32 - n);
}

static inline u32 mpv_read(MpvBits *b, unsigned n)
{
    if (b->pos + n > b->end) {
        b->bad = 1;
        return 0;
    }
    u32 v = mpv_peek(b, n);
    b->pos += n;
    return v;
}

void mpv_expand(MpvTable *tables, MpvNode *intra);
static inline __attribute__((always_inline)) int mpv_symbol(MpvBits *b, const MpvTable *t)
{
    MpvNode node = t->first[mpv_peek(b, 8)];
    int len = node.index;
    if (!len) {
        len = 8;
        node.index = node.value;
        do {
            node = t->tree[node.index + (mpv_peek(b, ++len) & 1)];
        } while (node.index > 0);
        if (node.index < 0) len = 255;
    }
    if (len == 255 || b->pos + len > b->end) {
        b->bad = 1;
        return 0;
    }
    b->pos += len;
    return node.value;
}

int mpv_dc(MpvBits *b, int chroma);
int mpv_block(MpvBits *b, const MpvTable *coeff, const u8 *scan,
              int mpeg1, int *dc, u32 *words);
int mpv_motion(MpvBits *b, const MpvTable *t, int fcode, int prev);
#endif
