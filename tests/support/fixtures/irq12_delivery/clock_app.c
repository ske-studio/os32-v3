#define main v86_command_main
#include "userland/cmds/v86.c"
#undef main
#define sndl_clock_snapshot voice_snapshot
#define sndl_clock_render_guest voice_render_guest
#include "userland/lib/snd/fmvoice.c"
#undef sndl_clock_render_guest
#undef sndl_clock_snapshot
#include "check.h"

extern int v86s_begin(const V86_Begin *, u32 *);
extern int v86s_run_batch(u32, const void *, void *);
extern int v86s_end(u32);
unsigned clock_samples;
static unsigned foreground_ns;
extern void clock_foreground_ms(void);
static void foreground_time(unsigned ns)
{
    foreground_ns += ns;
    while (foreground_ns >= 1000000) {
        foreground_ns -= 1000000;
        clock_foreground_ms();
    }
}
int sndl_clock_render_guest(u32 h, u8 *pcm, u32 room, u32 *samples, u32 *frames, u32 *changed)
{
    int edge = voice_render_guest(h, pcm, room, samples, frames, changed);
    if (edge >= 0) {
        clock_samples += *samples;
        /* diag2 measured 23,889,648 us to synthesize 1,624,568 samples. */
        foreground_time(*samples * 14705u);
    }
    return edge;
}
extern int clock_demand;
static FmVoice chip_voice;
static unsigned output_rate, accepted, played, fraction;
unsigned clock_underruns;
static unsigned slices, positions, writes, snapshots, pcm_hash;
static unsigned start_slices, start_positions, start_writes, start_snapshots;
int sndl_clock_snapshot(u32 h, OS32_OpnaSnapshot *out)
{
    ++snapshots;
    return voice_snapshot(h, out);
}
void clock_millisecond(void)
{
    fraction += output_rate;
    unsigned due = fraction / 1000;
    fraction %= 1000;
    if (due > accepted - played) {
        due = accepted - played;
        ++clock_underruns;
    }
    played += due;
}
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
static unsigned device_room(void) { return clock_demand ? 1024 - (accepted - played) : 0; }
int sndl_clock_room(u32 h)
{
    ++positions;
    return device_room();
}
int sndl_pcm_submit(const unsigned char *pcm, u32 frames)
{
    check(frames == 256 - accepted % 256, "complete PCM before submission");
    ++writes;
    unsigned room = device_room();
    if (frames > room) frames = room;
    for (unsigned i = 0; i < frames * 4; ++i)
        pcm_hash = (pcm_hash ^ pcm[i]) * 16777619u;
    accepted += frames;
    return frames;
}
static void metric(const char *name, unsigned value)
{
    char digits[12];
    unsigned i = sizeof digits;
    digits[--i] = '\n';
    do {
        digits[--i] = '0' + value % 10;
        value /= 10;
    } while (value);
    int result;
    __asm__ volatile("int $0x80" : "=a"(result) : "0"(4), "b"(1), "c"(name), "d"(strlen(name)) : "memory");
    __asm__ volatile("int $0x80" : "=a"(result) : "0"(4), "b"(1), "c"(digits+i), "d"(sizeof digits-i) : "memory");
}
static unsigned io_exits, full_exits, start_io, start_full;
void clock_measure_start(void)
{
    start_slices = slices;
    start_positions = positions;
    start_writes = writes;
    start_snapshots = snapshots;
    start_io = io_exits;
    start_full = full_exits;
}
void clock_report(unsigned ms, unsigned samples, unsigned timers, unsigned underruns)
{
    u32 pitch;
    check(sndl_sync_read(1, 0, 0, &pitch) == 0 && pitch == 37, "OPNA pitch replay");
    metric("slices=", slices - start_slices);
    metric("position_calls=", positions - start_positions);
    metric("PCM_writes=", writes - start_writes);
    metric("snapshots=", snapshots - start_snapshots);
    check(io_exits == start_io, "individual OPN exits");
    check(snapshots - start_snapshots == timers, "snapshot only on changed guest state");
    metric("io_exit=", io_exits - start_io);
    metric("batch_full=", full_exits - start_full);
    metric("output_Hz=", output_rate);
    metric("elapsed_us=", ms * 1000);
    metric("internal_samples=", samples);
    metric("timer_B=", timers);
    metric("HAL_underruns=", underruns);
}
int sndl_chip_close(u32 h) { return 0; }
int sndl_frame_close(u32 h, u32 how)
{
    check(how == SND2_CLOSE_DRAIN && accepted && accepted % 256 == 0, "clock guest DRAIN");
    metric("PCM_frames=", accepted);
    metric("PCM_hash=", pcm_hash);
    sndl_frame_owner = 0;
    return 0;
}
/* NP21/W diag2 measured 58,894,913 us across 74,023 FM exits.
 * Advance the independent PCM sink during those foreground round trips. */


static int timed_run(u32 sid, const void *in, void *buffer)
{
    V86_Batch *batch = buffer;
    const V86_BatchIn *input = in;
    extern const OS32_OpnaSnapshot *clock_bus_state(void);
    const OS32_OpnaSnapshot *visible = input->refill & V86S_KEEP_CHIP ? clock_bus_state() : &input->chip;
    OS32_OpnaSnapshot expected;
    check(!voice_snapshot(1, &expected) &&
          !memcmp(&expected, visible, sizeof expected),
          "guest-visible snapshot");
    int rc = v86s_run_batch(sid, in, batch);
    if (!rc) {
        if (batch->exit.reason == V86S_SLICE) ++slices;
        if (batch->exit.reason == V86S_IO) ++io_exits;
        if (batch->exit.reason == V86S_BATCH_FULL) ++full_exits;
        foreground_time(796000);
    }
    return rc;
}

int clock_boot(unsigned rate)
{
    static KernelAPI table = {.v86s_begin = v86s_begin, .v86s_run_batch = timed_run, .v86s_end = v86s_end};
    foreground_ns = io_exits = full_exits = 0;
    slices = positions = writes = snapshots = 0;
    pcm_hash = 2166136261u;
    output_rate = rate;
    accepted = played = fraction = clock_samples = clock_underruns = 0;
    api = &table;
    int reason;
    return run_guest("clock.img", 0, &reason);
}
