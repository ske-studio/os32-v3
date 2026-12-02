/* Record the guest player's ordered register writes with short sndl accepts. */
#include "os32/sndl.h"
#include "lib/mucom88/mucom.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

int player_main(int, char **, KernelAPI *);
static uint64_t first;
static int polls, escape_after;
static int hw, yields;
static u32 rate = 22050;
static uint64_t elapsed;
static unsigned clock_step = 100;
static int clock_now(u32 *lo, u32 *hi)
{
    // The origin precedes a low-word wrap by 256 microseconds.
    uint64_t now = (uint64_t)UINT32_MAX - 255 + elapsed;
    *hi = now >> 32;
    *lo = (u32)now;
    elapsed += clock_step;
    return 0;
}
static const char *cwd(void) { static char path[512]; return getcwd(path, sizeof(path)); }
static unsigned row_count, stop_rows, stop_sample;
static int key(void) { if (stop_sample && first > stop_sample) return 27; return escape_after && ++polls >= escape_after ? 27 : -1; }
static i32 yield(void)
{
    ++yields;
    return 0;
}
static int device_count(void) { return 1; }
static int device_info(u32 id, SND2_DevInfo *info) {
    *info = (SND2_DevInfo){.kind=SND2_KIND_PCM_OUT, .flags=hw ? SND2_DEV_FM_HW : SND2_DEV_FM_SOFT | SND2_DEV_SOFT_CPU};
    if (getenv("FM_NONE")) info->flags = SND2_DEV_FM_NONE | SND2_DEV_SOFT_CPU;
    return 0;
}
static void result(const SNDL_ChipReq *rq, SNDL_ChipGot *got) {
    *got = (SNDL_ChipGot){sizeof(*got), hw ? SNDL_HW : SNDL_SOFT,
                          rq->chip, rq->fm_ch, rq->ssg_ch, rq->need};
    if (getenv("LOST")) got->lost_flags = SND2_CHF_TIMER;
    if (getenv("WRONG_BACKEND")) got->backend = SNDL_HW;
    if (getenv("NO_TIMER")) got->flags &= ~SND2_CHF_TIMER;
}
int sndl_init(KernelAPI *api) { return 0; }
int sndl_chip_open(const SNDL_ChipReq *rq, u32 *chip, SNDL_ChipGot *got)
{
    if (hw && rq->pol[0] != SNDL_POL_FAIL) abort();
    if (hw ? (rq->need & SND2_CHF_ADPCM) : (rq->need & SND2_CHF_RHYTHM)) return -1;
    got->flags = rq->need;
    *chip = 1;
    result(rq, got);
    return 0;
}
/* Tick zero starts B. Tick one stops it, optionally restarting in the
 * same tick. A request beyond the scripted sequence fails immediately. */
static const char *timer_case;
static unsigned delivered_tick = UINT32_MAX;
int32_t __real_mucom_next(void *, uint32_t, struct mucom_event *, uint32_t);
int32_t __real_mucom_finished(const void *);
int32_t __real_mucom_stop(void *, struct mucom_event *, uint32_t);
int32_t __wrap_mucom_next(void *state, uint32_t tick, struct mucom_event *rows, uint32_t cap)
{
    if (!timer_case) return __real_mucom_next(state, tick, rows, cap);
    if (delivered_tick == tick) return 0;
    if (tick > 1 && (tick != 2 || strcmp(timer_case, "restart"))) {
        puts("unexpected tick");
        return -1;
    }
    delivered_tick = tick;
    if (cap < 2) abort();
    if (tick == 0) {
        rows[0] = (struct mucom_event){.reg=0x26, .value=210};
        rows[1] = (struct mucom_event){.reg=0x27, .value=2};
        return 2;
    }
    rows[0] = (struct mucom_event){.reg=0x27, .value=0};
    if (tick == 1 && !strcmp(timer_case, "restart")) {
        rows[1] = (struct mucom_event){.reg=0x27, .value=2};
        return 2;
    }
    return 1;
}
int32_t __wrap_mucom_finished(const void *state)
{
    if (stop_rows && row_count + 10 >= stop_rows) return 1;
    if (!timer_case) return __real_mucom_finished(state);
    return (delivered_tick == 1 && !strcmp(timer_case, "end")) || delivered_tick == 2;
}
int32_t __wrap_mucom_stop(void *state, struct mucom_event *rows, uint32_t cap)
{
    if (!timer_case) return __real_mucom_stop(state, rows, cap);
    puts("stop");
    return 0;
}
#include "userland/lib/snd/fmvoice.h"
static FmVoice *session;
static void *alloc_wave(uint32_t n) { return malloc(n); }
u32 sndl_frame_owner;
u32 sndl_pcm_rate(void) { return rate; }
FmVoice *sndl_frame_voice(u32 h) { return h == 1 ? session : NULL; }
int sndl_frame_claim(u32 h) { sndl_frame_owner = h; return 0; }
int __real_sndl_clock_begin(u32, u32 *);
int __real_sndl_sync_write(u32, u32, u32);
int __real_sndl_clock_render(u32, unsigned char *, u32, u32 *, u32 *);
static int init_done;
void synth_panic(void) { abort(); }
void rust_eh_personality(void) { abort(); }
int __wrap_sndl_clock_begin(u32 chip, u32 *hz)
{
    if (fmv_new(&session, (FmvMemory){alloc_wave, free}, 0, 0, 0)) abort();
    return __real_sndl_clock_begin(chip, hz);
}
int __wrap_sndl_sync_write(u32 chip, u32 reg, u32 value)
{
    if (reg == 0x27) init_done = 1;
    if (init_done) {
        printf("row %llu %u %u %u\n", (unsigned long long)first, (unsigned)(reg >> 8), (unsigned)(reg & 255), (unsigned)value);
        ++row_count;
    }
    return __real_sndl_sync_write(chip, reg, value);
}
int __wrap_sndl_clock_render(u32 chip, unsigned char *pcm, u32 room, u32 *samples, u32 *frames)
{
    if (getenv("RENDER_IO")) return OS32_ERR_IO;
    int edge = __real_sndl_clock_render(chip, pcm, room, samples, frames);
    first += *samples;
    if (getenv("EOS_ONLY") && edge == 2) return 4;
    return edge;
}
int __wrap_sndl_clock_submit(u32 chip, const unsigned char *pcm, u32 frames)
{
    printf("submit %lu\n", frames);
    if (stop_sample) printf("submitted at %llu\n", (unsigned long long)first);
    if (getenv("COMMIT_IO")) return OS32_ERR_IO;
    if (getenv("FULL")) return 0;
    return frames;
}
int sndl_frame_close(u32 chip, u32 how)
{
    if (how == SND2_CLOSE_ABORT) puts("abort");
    else if (getenv("DRAIN_IO")) { puts("drain io"); return OS32_ERR_IO; }
    else puts("drain");
    return 0;
}
int sndl_chip_close(u32 chip) { puts("hw close"); return 0; }
int sndl_chip_write(u32 chip, const SND2_RegW *w, u32 n, u32 at)
{
    if (!hw) return n;
    for (u32 i = 0; i < n; ++i)
        printf("row %llu %u %u %u\n", (unsigned long long)(elapsed - clock_step),
               w[i].bank, w[i].reg, w[i].val);
    return n;
}

int main(int argc, char **argv)
{
    KernelAPI api = {.snd2_dev_count=device_count, .snd2_dev_info=device_info,.kbd_trygetchar=key, .sys_getcwd=cwd, .sys_chdir=chdir, .sys_yield=yield, .sys_time_now=clock_now};
    if (getenv("FINE_CLOCK")) clock_step = 1;
    escape_after = atoi(argv[2]);
    if (getenv("SAMPLE_LIMIT")) stop_sample = atoi(getenv("SAMPLE_LIMIT"));
    if (getenv("ROW_LIMIT")) stop_rows = atoi(getenv("ROW_LIMIT"));
    timer_case = getenv("TIMER_CASE");
    hw = getenv("HW_CLOCK") != NULL;
    if (argc > 3) rate = atoi(argv[3]);
    int rc = player_main(2, argv, &api);
    if (getenv("FULL")) printf("yields %d\n", yields);
    return rc;
}

int sndl_chip_read(u32 chip, u32 bank, u32 what, u32 reg) { return 0; }
/* Use the shipped RIFF reader; the chip sink records the wave at each OPNA bit. */
#include "userland/lib/snd/fmvoice.h"
int __wrap_opna_rhythm(void *s, unsigned channel, const unsigned char *pcm, unsigned frames, unsigned hz)
{
    printf("sample %u %u\n", channel, frames);
    return 0;
}
int sndl_chip_open_rhythm(const SNDL_ChipReq *rq, u32 *chip, SNDL_ChipGot *got,
                          const SNDL_Sample samples[6], int *bad)
{
    FmvSample files[6];
    for (unsigned i = 0; i < 6; ++i)
        files[i] = (FmvSample){samples[i].file, samples[i].length, samples[i].read_at};
    FmVoice *voice;
    int rc = fmv_new_checked(&voice, (FmvMemory){alloc_wave, free}, 0, 0, files, bad);
    if (rc) return rc;
    fmv_delete(voice);
    *chip = 1;
    if (getenv("EXPECT_PREFER") && !(rq->flags & SNDL_REQ_PREFER_SOFT)) abort();
    result(rq, got);
    return 0;
}

int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...)
{
    const char *dir = getenv("RHYTHM_FIXTURE");
    if (dir && !strncmp(path, "/sys/share/mucom88/rhythm/", 26)) {
        char file[1024];
        snprintf(file, sizeof file, "%s/%s", dir, path+26);
        return __real_open(file, flags);
    }
    return __real_open(path, flags);
}

int __wrap_sndl_adpcm_write(u32 handle, const unsigned char *data, u32 count)
{
    return hw || handle != 1 || !data || !count ? -1 : 0;
}
