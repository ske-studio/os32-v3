#ifndef MPV_VLC_H
#define MPV_VLC_H
#include "media_int.h"

enum { MPV_ADDR, MPV_I, MPV_P, MPV_B, MPV_PATTERN, MPV_MOVE, MPV_COEFF,
       MPV_INTRA, MPV_SCAN, MPV_MATRIX, MPV_TREES = MPV_INTRA + 1 };
typedef struct __attribute__((may_alias)) { i16 index, value; } MpvNode;
const MpvNode *mpv_plm_tree(int id);
typedef struct {
    const MpvNode *second;
    MpvNode first[256];   /* index = length, negative shift for second, 255 for invalid */
} MpvTable;
typedef struct { const u8 *p; u32 pos, end; int bad; } MpvBits;

static inline u32 mpv_window(const u8 *p, u32 pos)
{
    uint32_t word;
    __builtin_memcpy(&word, p + (pos >> 3), 4);
#if __BYTE_ORDER__ == __ORDER_LITTLE_ENDIAN__
    word = __builtin_bswap32(word);
#endif
    return word << (pos & 7);
}

static inline u32 mpv_peek(const MpvBits *b, unsigned n)
{
    return mpv_window(b->p, b->pos) >> (32 - n);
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

typedef struct {
    MpvTable table[MPV_TREES];
    MpvNode second[612]; /* ADDR 28, PATTERN 6, MOVE 20, B-14 280, B-15 278 */
} MpvVlc;
void mpv_expand(MpvVlc *vlc);
/* Keep index in the low half and value in the high half on both CPUs. */
static inline uint32_t mpv_node(const MpvNode *node)
{
    uint32_t pair;
    __builtin_memcpy(&pair, node, sizeof(pair));
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    pair = (pair << 16) | (pair >> 16);
#endif
    return pair;
}

static inline __attribute__((always_inline)) int mpv_lookup(const MpvTable *t, uint32_t bits, int *length)
{
    uint32_t node = mpv_node(&t->first[bits >> 24]);
    int len = (i16)node;
    if (len < 0) {
        unsigned offset = node >> 16;
        node = mpv_node(&t->second[offset + ((bits << 8) >> -len)]);
        len = node & 0xffff;
    }
    *length = len;
    return (int)node >> 16;
}

static inline __attribute__((always_inline)) int mpv_symbol(MpvBits *b, const MpvTable *t)
{
    int len;
    int value = mpv_lookup(t, mpv_window(b->p, b->pos), &len);
    if (len == 255 || b->pos + len > b->end) {
        b->bad = 1;
        return 0;
    }
    b->pos += len;
    return value;
}

int mpv_dc(MpvBits *b, int chroma);
int mpv_block(MpvBits *b, const MpvTable *coeff, const u8 *scan,
              int mpeg1, int *dc, u32 *words);
int mpv_motion(MpvBits *b, const MpvTable *t, int fcode, int prev);
#endif
