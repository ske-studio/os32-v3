#include "userland/lib/snd/chip.c"

static const unsigned char source[] = {1, 0, 0xfe, 0xfd, 0xfe, 0xfd, 1, 0};

int fmv_render_part(FmVoice *v, uint32_t now, unsigned char *out, uint32_t total,
                    uint32_t offset, uint32_t frames)
{
    __builtin_memcpy(out, source, sizeof source);
    return 0;
}

void _start(void)
{
    static struct SndlWindow w = {.frames = 2};
    static int32_t mix[4] = {0};
    int16_t pcm[4];
    slots[0].fm = (FmVoice *)&w;
    int rc = sndl_chip_mix(mix, 2, 44100, &w);
    if (mix[0] != 1 || mix[1] != -514 || mix[2] != -514 || mix[3] != 1) rc = 1;
    sndl_mix_finish(mix, pcm, 2);
    for (unsigned i = 0; i < sizeof source; ++i)
        if (((unsigned char *)pcm)[i] != source[i]) rc = 1;
#ifdef __i386__
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
#else
    register int call __asm__("r0") = 1;
    register int status __asm__("r3") = rc;
    __asm__ volatile("sc" :: "r"(call), "r"(status) : "memory");
#endif
    __builtin_unreachable();
}
