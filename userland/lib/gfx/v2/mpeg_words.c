#include "mpeg_int.h"

static u32 iq_block(const u8 matrix[64], u32 scale, int intra, int odd,
                    const u32 *level, u32 n, u32 *out, const i16 *weight, int flat)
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
#ifdef __i386__
    if (weight && n >= 4) {
        count += mpeg_iq_fast(weight, intra, odd, level, n, out + count, &sum, &tail, flat);
        level += n & ~3u;
        n &= 3;
    }
#endif
    while (n--) {
        u32 word = *level++;
        u32 i = (word >> 1) & 63;
        int q = (int)word >> 16;
        int sign = (q > 0) - (q < 0);
        int factor = weight ? weight[i] : matrix[i] * (int)scale;
        int v = (2*q + (sign & sign_mask)) * factor;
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

u32 mpeg_iq_words(const u8 matrix[64], u32 scale, int intra, int odd, const u32 *level, u32 n, u32 *out)
{
    return iq_block(matrix, scale, intra, odd, level, n, out, NULL, 0);
}

#ifdef __i386__
static int uniform_matrix(const u8 matrix[64])
{
    u32 repeated = matrix[0] * 0x01010101u;
    for (int i = 0; i < 64; i += 4) {
        u32 group;
        __builtin_memcpy(&group, matrix + i, sizeof(group));
        if (group != repeated) return 0;
    }
    return 1;
}
#endif

u32 mpeg_iq_picture(const GFX2_MpegHead *head, GFX2_MpegItem *item, u32 count,
                    const u32 *level, u32 *out, u32 room)
{
    u32 words = 0;
    const i16 *weight = NULL;
    int flat = 0;
#ifdef __i386__
    int fast = mpeg_fast_have();
    int flat_inter = fast && uniform_matrix(head->matrix[1]);
    i16 scaled[2][64];
    int scale[2] = {-1, -1}; /* 絵の中では INTRA とそれ以外の行列は固定。 */
#endif
    for (u32 i = 0; i < count; ++i, ++item) {
        if (!item->cbp) continue;
        if (room - words < 6 * 65) {
            words = ~0UL;
            break;
        }
        int intra = item->pred ? 0 : 8 >> head->dc_precision;
        const u8 *matrix = head->matrix[!intra];
#ifdef __i386__
        if (fast) {
            if (scale[!intra] != item->scale) {
                mpeg_iq_matrix(matrix, item->scale, scaled[!intra]);
                scale[!intra] = item->scale;
            }
            weight = scaled[!intra];
            flat = !intra && flat_inter;
        }
#endif
        for (int b = 0; b < 6; ++b) {
            if (!item->n[b]) continue;
            u32 k = iq_block(matrix, item->scale, intra,
                              head->flags & GFX2_MPEG_HEAD_MPEG1, level, item->n[b], out + words, weight, flat);
            level += item->n[b];
            item->n[b] = k;
            words += k;
        }
    }
#ifdef __i386__
    if (fast) mpeg_iq_end();
#endif
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    if (words == ~0UL) return words;
    for (u32 i = 0; i < words; ++i) out[i] = __builtin_bswap32(out[i]);
#endif
    return words;
}
