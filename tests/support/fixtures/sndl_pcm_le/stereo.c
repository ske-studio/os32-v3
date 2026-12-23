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


static u32 hz, side, frames;
static int start(u32 rate) { return rate == hz ? 0 : -1; }
static int stop(void) { return 0; }
static void log_msg(u8 attr, const char *fmt, ...) {}
static int status(u32 *room, u32 *counts) { *room = *counts = 0; return 0; }

static int capture(const void *buf, u32 bytes)
{
    const u8 *p = buf;
    for (u32 i = 0; i < bytes; i += 4, frames++) {
        if (p[i + (side ^ 2)] || p[i + (side ^ 2) + 1]) return -1;
        /* First nonzero sample of the integer 1 kHz parabola. */
        if (frames == 1) {
            u16 sample = hz == 44100 ? -3432 : -6541;
            if (p[i + side] != (u8)sample || p[i + side + 1] != sample >> 8) return -1;
        }
    }
    return bytes;
}

extern int main(int, char **, KernelAPI *);
int stereo(void)
{
    static KernelAPI api = {.version = KAPI_VERSION, .pcm_open = start, .pcm_close = stop,
        .pcm_write = capture, .pcm_status = status, .kprintf = log_msg};
    if (staging(16, 2) || staging(8, 2) || staging(16, 1) || staging(8, 1)) return 1;
    for (hz = 22050; hz <= 44100; hz *= 2)
        for (side = 0; side <= 2; side += 2) {
            char *args[] = {"pcm_test", "tone", hz == 44100 ? "44100" : "22050",
                            side ? "right" : "left", 0};
            frames = 0;
            if (main(4, args, &api) || frames != hz * 5) return 1;
        }
    return 0;
}
