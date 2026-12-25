#include "msg/os32_msg.h"
/* Record the guest player's ordered register writes with short sndl accepts. */
#include "os32/sndl.h"
#include "lib/mucom88/mucom.h"
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>

int mucom_play_main(int, char **, KernelAPI *);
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
    *info = (SND2_DevInfo){.dev=7, .kind=SND2_KIND_FM,
        .flags=hw ? SND2_DEV_FM_HW : SND2_DEV_FM_SOFT | SND2_DEV_SOFT_CPU};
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
static int device_caps(u32 dev, SND2_ChipCaps *caps, u32 size)
{
    if (dev != 7 || size != sizeof *caps) abort();
    *caps = (SND2_ChipCaps){.chip=SND2_CHIP_OPNA, .fm_ch=6, .ssg_ch=3, .banks=2,
        .flags=SND2_CHF_RHYTHM | SND2_CHF_TIMER};
    if (!hw) { caps->adpcm_bytes = 0x40000; caps->flags |= SND2_CHF_ADPCM; }
    if (getenv("NO_TIMER")) caps->flags &= ~SND2_CHF_TIMER;
    return 0;
}
static int opened, reset;
static int device_open(u32 dev, u32 *handle)
{
    if (hw || dev != 7 || opened) abort();
    *handle = 13;
    opened = 1;
    return 0;
}
static int device_write(u32 handle, const SND2_RegW *rows, u32 n)
{
    static int started;
    if (!opened || handle != 13 || !n || n > 256) abort();
    if (n > 5) n = 5;
    for (u32 i = 0; i < n; ++i) {
        if (!rows[i].bank && rows[i].reg == 0x27) started = 1;
        if (started) {
            printf("row %llu %u %u %u\n", (unsigned long long)first,
                   rows[i].bank, rows[i].reg, rows[i].val);
            ++row_count;
        }
    }
    return n;
}
static int device_read(u32 handle, u32 bank, u32 what, u32 reg)
{
    if (!opened || handle != 13 || bank != 1 || what != 1) abort();
    return 0;
}
typedef int (*writer)(void *, uint8_t, uint8_t, uint8_t);
int __real_mucom_play_step(void *, uint32_t, writer, void *);
int __wrap_mucom_play_step(void *state, uint32_t action, writer write, void *ctx)
{
    if (action == MUCOM_START && getenv("START_IO")) return -4;
    return __real_mucom_play_step(state, action, write, ctx);
}

static int device_run(u32 handle)
{
    if (!opened || handle != 13) abort();
    ++first;
    if (getenv("RUN_IO")) return -4;
    if (getenv("FULL")) return 0;
    return getenv("EOS_ONLY") ? 4 : 2;
}
static int device_reset(u32 handle)
{
    if (!opened || handle != 13) abort();
    reset = 1;
    return 0;
}
static int device_close(u32 handle)
{
    if (!opened || handle != 13) abort();
    opened = 0;
    if (getenv("DRAIN_IO")) { puts("drain io"); return OS32_ERR_IO; }
    puts(reset ? "abort" : "drain");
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
    KernelAPI api = {.sys_isatty = redirected,
                     .snd2_dev_count=device_count, .snd2_dev_info=device_info,.snd2_chip_open=device_open, .snd2_chip_caps=device_caps, .snd2_chip_write=device_write,
        .snd2_chip_read=device_read, .snd2_chip_run=device_run, .snd2_chip_reset=device_reset,
        .snd2_chip_close=device_close, .kbd_trygetchar=key, .sys_getcwd=cwd, .sys_chdir=chdir, .sys_yield=yield, .sys_time_now=clock_now};
    if (getenv("FINE_CLOCK")) clock_step = 1;
    escape_after = atoi(argv[2]);
    if (getenv("SAMPLE_LIMIT")) stop_sample = atoi(getenv("SAMPLE_LIMIT"));
    if (getenv("ROW_LIMIT")) stop_rows = atoi(getenv("ROW_LIMIT"));
    timer_case = getenv("TIMER_CASE");
    hw = getenv("HW_CLOCK") != NULL;
    if (argc > 3) rate = atoi(argv[3]);
    int rc = mucom_play_main(2, argv, &api);
    if (getenv("FULL")) printf("yields %d\n", yields);
    return rc;
}

int sndl_chip_read(u32 chip, u32 bank, u32 what, u32 reg) { return 0; }

void rust_eh_personality(void) { abort(); }
