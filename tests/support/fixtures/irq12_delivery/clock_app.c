#include "reference_live.h"
#define main v86_command_main
#include "userland/cmds/pc98/v86.c"
#undef main
#include "sndl.h"
#include "batch_client.inc"
#define sndl_clock_render voice_render
#include "fmvoice.c"
#undef sndl_clock_render
#include "check.h"

extern int v86s_begin(const V86_Begin *, u32 *);
extern int v86s_run_batch(u32, const void *, void *);
extern int v86s_end(u32);
unsigned clock_samples, clock_dual_missed, clock_dual_edges, clock_dual_blocked;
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
int sndl_clock_render(u32 h, u8 *pcm, u32 room, u32 *samples, u32 *frames)
{
    int edge = voice_render(h, pcm, room, samples, frames);
    if (edge >= 0) {
        clock_samples += *samples;
        /* diag2 measured 23,889,648 us to synthesize 1,624,568 samples. */
        foreground_time(*samples * 14705u);
    }
    return edge;
}
extern int clock_demand;
static FmVoice chip_voice;
static u8 reference_pcm[4 * 1024 * 1024];
static unsigned reference_frames, kernel_run;
static unsigned output_rate, accepted, played, fraction;
unsigned clock_underruns;
extern unsigned clock_ms;
extern int clock_dual_mode(void);
static unsigned retry_ms;
static unsigned late_entries;
static int waiting_turn, observed_late;
extern int clock_level(void);
static unsigned clock_capacity(void) { return clock_dual_mode() ? 2048 : 1024; }
void clock_guest_turn(void)
{
    if (waiting_turn) foreground_time(796000);
    waiting_turn = 1;
}

static int retry_checked;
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
int sndl_clock_room(u32 h) { return clock_demand ? clock_capacity() - (accepted - played) : 0; }
extern int clock_partial_output(void);
int sndl_pcm_submit(const unsigned char *pcm, u32 frames)
{
    check(frames == 256 - accepted % 256, "complete PCM before submission");
    /* Return FULL once with a whole period of demand still outstanding.
     * Pick an intermediate PIT so waiting for the next 10 ms slice is visible. */
    if (kernel_run && !retry_checked && accepted >= 4096) {
        if (retry_ms) {
            check(clock_ms - retry_ms <= 2, "PCM refill missed intermediate PIT");
            retry_checked = 1;
        } else if (clock_ms % 10 <= 4 && sndl_clock_room(1) >= 256) {
            retry_ms = clock_ms;
            return 0;
        }
    }
    if (clock_partial_output() && frames == 256) frames = 93;
    check((accepted + frames) * 4 <= sizeof reference_pcm, "reference capacity");
    if (!kernel_run) memcpy(reference_pcm + accepted * 4, pcm, frames * 4);
    else if (!clock_dual_mode())
        check(!memcmp(reference_pcm + accepted * 4, pcm, frames * 4), "kernel PCM bytes differ from batch client");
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
void clock_dual_report(unsigned ms, unsigned samples, unsigned irq0, unsigned irq12,
                       unsigned edges, unsigned missed, unsigned blocked, unsigned underruns)
{
    metric("dual_ms=", ms);
    metric("dual_samples=", samples);
    metric("dual_irq0=", irq0);
    metric("dual_irq12=", irq12);
    metric("dual_edges=", edges);
    metric("dual_missed=", missed);
    metric("dual_missed_pending_IF0=", blocked);
    metric("dual_underruns=", underruns);
    metric("late_entries=", late_entries);
}
void clock_no_ack_report(unsigned ms, unsigned samples, unsigned underruns)
{
    metric("no_ack_ms=", ms);
    metric("no_ack_samples=", samples);
    metric("no_ack_underruns=", underruns);
    metric("late_entries=", late_entries);
}
static unsigned io_exits, full_exits, start_io, start_full;
void clock_measure_start(void)
{
    start_io = io_exits;
    start_full = full_exits;
}
void clock_report(unsigned ms, unsigned samples, unsigned timers, unsigned underruns)
{
    u32 pitch;
    if (!kernel_run) check(sndl_sync_read(1, 0, 0, &pitch) == 0 && pitch == 37, "OPNA pitch replay");
    if (kernel_run) check(retry_checked, "refill retry was not exercised");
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
    sndl_frame_owner = 0;
    return 0;
}
/* NP21/W diag2 measured 58,894,913 us across 74,023 FM exits.
 * Advance the independent PCM sink during those foreground round trips. */


static int timed_run(u32 sid, const void *in, void *buffer)
{
    V86_Batch *batch = buffer;
    int rc = v86s_run_batch(sid, in, batch);
    if (!rc) {
        if (batch->exit.reason == V86S_IO) ++io_exits;
        if (batch->exit.reason == V86S_BATCH_FULL) ++full_exits;
        foreground_time(796000);
    }
    return rc;
}

extern int kernel_clock_boot(void), clock_abort_expected(void);
extern int clock_device_failure;
extern int clock_command_mode(void), clock_command_boot2(const char *, const char *);
int clock_boot(unsigned rate, int kernel)
{
    static KernelAPI table = {.v86_boot2 = clock_command_boot2, .v86s_begin = v86s_begin, .v86s_run_batch = timed_run, .v86s_end = v86s_end};
    foreground_ns = io_exits = full_exits = 0;
    retry_ms = retry_checked = 0;
    late_entries = waiting_turn = observed_late = 0;
    output_rate = rate;
    accepted = played = fraction = clock_samples = clock_underruns = 0;
    clock_dual_missed = clock_dual_edges = clock_dual_blocked = 0;
    api = &table;
    kernel_run = kernel;
    int reason;
    int rc;
    if (!kernel) rc = run_guest("clock.img", 0, &reason);
    else if (clock_command_mode()) rc = boot_sound("clock.img", "second.img");
    else rc = kernel_clock_boot();
    if (clock_device_failure) return rc;
    if (clock_abort_expected()) check(!accepted, "STOP without PCM");
    else if (!kernel) reference_frames = accepted;
    else if (!clock_dual_mode()) check(accepted == reference_frames, "kernel PCM frame count");
    return rc;
}

int snd2_dev_count(void) { return 1; }
int snd2_dev_info(u32 index, SND2_DevInfo *out)
{
    if (index) return -1;
    out->kind = SND2_KIND_PCM_OUT;
    out->flags = SND2_DEV_READY | SND2_DEV_DEFAULT;
    out->dev = 0;
    return 0;
}
int snd2_caps(u32 dev, SND2_Caps *caps, u32 size) {
    caps->fmt_count = 1;
    caps->fmt[0] = (SND2_Fmt){output_rate, 16, 2, SND2_ENC_S16LE, 0};
    return 0;
}
int clock_stream_live;
extern int clock_close_stop(void), clock_is_mapped(void);
extern void clock_foreground_fault(void), clock_check_level(void);
int snd2_stream_open(const SND2_StreamDesc *desc, u32 *id)
{
    check(!clock_stream_live && clock_is_mapped(), "open with the guest map kept");
    clock_check_level();
    if (clock_device_failure == 1) return OS32_ERR_IO;
    clock_stream_live = 1;
    *id = 1;
    return 0;
}
int snd2_stream_write(u32 id, const void *pcm, u32 bytes)
{
    if (clock_device_failure == 2) return OS32_ERR_BUSY;
    if (clock_device_failure == 3) return 3;
    return 4 * sndl_pcm_submit(pcm, bytes / 4);
}
int snd2_stream_start(u32 id) { return clock_device_failure == 4 ? OS32_ERR_IO : 0; }
int snd2_stream_pos(u32 id, SND2_Pos *pos)
{
    *pos = (SND2_Pos){.cap = clock_demand ? clock_capacity() : 0, .written = accepted, .played = played,
                      .state = SND2_ST_RUN};
    return 0;
}
int snd2_stream_close_interruptible(u32 id, u32 how, const volatile int *stop, int *owned)
{
    clock_close_stop();
    clock_stream_live = 0;
    *owned = 0;
    if (clock_device_failure || clock_abort_expected()) {
        check(how == SND2_CLOSE_ABORT, "guest STOP or device fault must abort");
        return clock_device_failure == 2 ? OS32_ERR_IO : 0;
    }
    return sndl_frame_close(1, how);
}
int snd2_stream_close(u32 id, u32 how)
{
    check(clock_stream_live && !clock_is_mapped() && how == SND2_CLOSE_ABORT, "exception stream abort");
    clock_stream_live = 0;
    return 0;
}
int exec_sys_yield(void) { return 0; }
u32 tick_clock_ms(void) { return 0; }
struct kernel_fm;
extern int clock_dual_pending_if0(void);
int __real_soft_opna_render(struct kernel_fm *, u8 *, u32, u32 *, u32 *);
int __wrap_soft_opna_render(struct kernel_fm *fm, u8 *pcm, u32 room, u32 *samples, u32 *frames) {
    clock_foreground_fault();
    int edge = __real_soft_opna_render(fm, pcm, room, samples, frames);
    clock_check_level();
    if (clock_dual_mode()) {
        /* Timer B is loaded before the first sample. It keeps counting while
         * the flag is set, so each crossed period without an edge is lost. */
        const unsigned long long period = 35ull * 2304 * 22050;
        unsigned expired = (clock_samples + *samples) * 7987200ull / period -
                           clock_samples * 7987200ull / period;
        if (edge > 0) ++clock_dual_edges;
        if (expired > (unsigned)(edge > 0)) {
            unsigned missed = expired - (edge > 0);
            clock_dual_missed += missed;
            if (clock_dual_pending_if0()) clock_dual_blocked += missed;
        }
    }
    clock_samples += *samples;
    foreground_time(*samples * 14705u);
    return edge;
}
int __real_soft_opna_supply(struct kernel_fm *);
int __wrap_soft_opna_supply(struct kernel_fm *fm) {
    waiting_turn = 0;
    if (clock_dual_mode()) {
        if (!clock_level()) observed_late = 0;
        else if (!observed_late && sndl_clock_room(1) >= 768) {
            ++late_entries;
            observed_late = 1;
        }
    }
    foreground_time(796000);
    return __real_soft_opna_supply(fm);
}
