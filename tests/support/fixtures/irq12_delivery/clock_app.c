#define main v86_command_main
#include "userland/cmds/v86.c"
#undef main
#include "userland/lib/snd/fmvoice.c"
#include "check.h"

extern int v86s_begin(const V86_Begin *, u32 *);
extern int v86s_run(u32, const V86_RunIn *, V86_Exit *);
extern int v86s_end(u32);
extern int clock_demand;
static FmVoice chip_voice;
static unsigned output_rate, accepted;
u32 sndl_frame_owner;
void synth_panic(void) { check(0, "synth panic"); __builtin_unreachable(); }
FmVoice *sndl_frame_voice(u32 handle) { return handle == 1 ? &chip_voice : 0; }
int sndl_frame_claim(u32 handle) { sndl_frame_owner = handle; return 0; }
u32 sndl_pcm_rate(void) { return output_rate; }
int sndl_init(KernelAPI *k) { return 0; }
int sndl_chip_open(const SNDL_ChipReq *req, u32 *handle, SNDL_ChipGot *got)
{
    memset(&chip_voice, 0, sizeof chip_voice);
    *handle = 1;
    got->backend = SNDL_SOFT;
    return opna_init(chip_voice.state, sizeof chip_voice.state, chip_voice.ram, sizeof chip_voice.ram);
}
int sndl_clock_room(u32 h) { return clock_demand ? 256 - accepted : 0; }
int sndl_pcm_submit(const unsigned char *pcm, u32 frames)
{
    check(frames == 256 - accepted, "complete PCM before submission");
    unsigned n = frames < 37 ? frames : 37;
    accepted += n;
    return n;
}
int sndl_chip_close(u32 h) { return 0; }
int sndl_frame_close(u32 h, u32 how)
{
    check(how == SND2_CLOSE_DRAIN && accepted == 256, "clock guest DRAIN");
    sndl_frame_owner = 0;
    return 0;
}
int clock_boot(unsigned rate)
{
    static KernelAPI table = {.v86s_begin = v86s_begin, .v86s_run = v86s_run, .v86s_end = v86s_end};
    output_rate = rate;
    accepted = 0;
    api = &table;
    int reason;
    return run_guest("clock.img", 0, &reason);
}
