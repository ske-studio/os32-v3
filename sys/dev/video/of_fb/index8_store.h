/* Aligned VRAM words preserve the source byte order on both CPUs. */
#include "kstring.h"

static inline void index8_store(volatile u32 *dest, const u8 *source, u32 words)
{
    if (!((uptr)source & 3)) {
        const u32 *aligned = (const u32 *)source;
        for (u32 i = 0; i < words; i++) dest[i] = aligned[i];
    } else {
        for (u32 i = 0; i < words; i++) {
            u32 word;
            __builtin_memcpy(&word, source + i * sizeof(word), sizeof(word));
            dest[i] = word;
        }
    }
}
