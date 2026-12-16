#include "sndl.h"
#include <string.h>

void sndl_raise_fault(void);
static int midi_test(int argc, char **argv, KernelAPI *api);

int main(int argc, char **argv, KernelAPI *api)
{
    SND2_Fmt fmt = {22050, 16, 1, SND2_ENC_S16LE, 0};
    unsigned char tone[] = {0, 0x10, 0, 0xf0};
    short out[4] = {0};
    static const unsigned char expected[] = {0, 0x10, 0, 0x10, 0, 0xf0, 0, 0xf0};
    unsigned long voice, buffer, done, how;
    if (argc != 1) return midi_test(argc, argv, api);
    if (sndl_init(api) || sndl_voice_new(&fmt, &voice) ||
        sndl_voice_submit(voice, tone, sizeof(tone), 0, &buffer) ||
        sndl_voice_set(voice, fmt.rate, 0, 0) || sndl_voice_play(voice) || sndl_render(out, 2, fmt.rate) ||
        memcmp(out, expected, sizeof(out)) ||
        sndl_voice_done(voice, &done, &how) || done != buffer || how != SNDL_PLAYED ||
        sndl_voice_stop(voice) || sndl_voice_reset(voice) || sndl_voice_delete(voice)) return 1;
    api->kprintf(7, "sndl_test PASS\n");
    return 0;
}

#include "sndl_midi.inc"
