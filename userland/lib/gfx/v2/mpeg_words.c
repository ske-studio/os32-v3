#include "mpeg_int.h"

u32 mpeg_iq_words(const u8 matrix[64], u32 scale, int intra, int odd, const u32 *level, u32 n, u32 *out)
{
    u32 count = 0;
    u32 *tail = NULL;
    int sum = 0;
    int sign_mask = intra ? 0 : -1;
    if (intra) {
        sum = ((int)*level++ >> 16) * intra;
        if (sum != 1024) out[count++] = GFX2_MPEG_WORD(0, sum - 1024);
        --n;
    }
    while (n--) {
        u32 word = *level++;
        u32 i = (word >> 1) & 63;
        int q = (int)word >> 16;
        int sign = (q > 0) - (q < 0);
        int v = (2*q + (sign & sign_mask)) * matrix[i] * (int)scale;
        // 負の積だけ 31 を足して 0 の向きに切り捨てる。
        v = (v + ((v >> 31) & 31)) >> 5;
        if (!v) continue;
        v -= sign & -(~v & odd);
        // 範囲外なら符号で 2047 またはそのビット反転 (-2048) を選ぶ。
        if ((u32)(v + 2048) >= 4096) v = (v >> 31) ^ 2047;
        sum += v;
        if (i == 63) tail = out + count;
        out[count++] = GFX2_MPEG_WORD(i, v);
    }
    if (odd) {
        if (!count) out[count++] = GFX2_MPEG_WORD(0, 0);
    } else if (!(sum & 1)) {
        if (!tail) out[count++] = GFX2_MPEG_WORD(63, 1);
        else if (*tail == GFX2_MPEG_WORD(63, 1)) *tail = out[--count];
        else *tail ^= 1u << 16;
    }
    out[count - 1] |= 1;
    return count;
}

u32 mpeg_iq_picture(const GFX2_MpegHead *head, const GFX2_MpegItem *item, u32 count,
                    const u32 *level, u32 *out, u32 room)
{
    u32 words = 0;
    for (u32 i = 0; i < count; ++i, ++item) {
        if (!item->cbp) continue;
        if (room - words < 6 * 65) return ~0UL;
        int intra = item->pred ? 0 : 8 >> head->dc_precision;
        for (int b = 0; b < 6; ++b) {
            if (!item->n[b]) continue;
            words += mpeg_iq_words(head->matrix[!intra], item->scale, intra,
                                   head->flags & GFX2_MPEG_HEAD_MPEG1, level, item->n[b], out + words);
            level += item->n[b];
        }
    }
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    for (u32 i = 0; i < words; ++i) out[i] = __builtin_bswap32(out[i]);
#endif
    return words;
}
