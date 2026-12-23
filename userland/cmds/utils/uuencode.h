// uuencode -m packs four output bytes into each word in little-endian order
// and writes the words as bytes. This is its only fwrite call.
#include <stdio.h>

static inline size_t fwrite_le_words(unsigned int *words, size_t size, size_t count, FILE *fp)
{
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    for (size_t i = 0; i < (size * count + 3) / 4; i++)
        words[i] = __builtin_bswap32(words[i]);
#endif
    return fwrite(words, size, count, fp);
}
#define fwrite fwrite_le_words
