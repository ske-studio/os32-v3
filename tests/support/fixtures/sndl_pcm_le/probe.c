#include "userland/lib/snd/mix.h"

static const unsigned char source[] = {1, 0, 0xfe, 0xfd, 0xfe, 0xfd, 1, 0};

void _start(void)
{
    int32_t mix[] = {1, -514, -514, 1};
    int16_t pcm[4];
    extern int stereo(void);
    int rc = stereo();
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
