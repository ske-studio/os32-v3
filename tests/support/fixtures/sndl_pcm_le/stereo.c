#include "os32api.h"
#include "sys/hal/sound/snd2_int.h"
#include "kstring.h"

void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; i++) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}

static int staging(u32 bits, u32 channels)
{
    u32 store[4], ring[4];
    const u8 input[] = {0x34,0x12,0xfe,0x80, 1,2,3,4, 5,6,7,8};
    const u8 swapped[] = {0x12,0x34,0x80,0xfe, 2,1,4,3, 6,5,8,7};
    Snd2Stream s = {.stg = (u8 *)store, .stg_frames = 4,
                    .fmt = {.bits = bits, .channels = channels}};
    u32 bytes = 3 * bits / 8 * channels;
    const u8 *expected = input;
    if (__BYTE_ORDER__ == __ORDER_BIG_ENDIAN__ && bytes == 12) expected = swapped;
    for (u32 first = 0; first < 4; first++) {
        for (u32 i = 0; i < sizeof ring; i++) ((u8 *)ring)[i] = 0xaa;
        snd2_stg_write(&s, first, input, 3);
        snd2_stg_read(&s, first, ring, 3);
        for (u32 i = 0; i < sizeof ring; i++)
            if (((u8 *)ring)[i] != (i < bytes ? expected[i] : 0xaa)) return 1;
    }
    return 0;
}

int stereo(void)
{
    return staging(16, 2) || staging(8, 2) || staging(16, 1) || staging(8, 1);
}
