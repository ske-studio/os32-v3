#include <stdlib.h>
#include "os32api.h"
#include "sndl.h"

/* Observe two retired periods together. While the device still has audio,
 * the producer can publish, then render its scratch reserve on a later turn. */
void rust_eh_personality(void) { abort(); }

static u32 written, played, polls;
static int running;
static int devices(void) { return 1; }
static int info(u32 id, SND2_DevInfo *out)
{
    *out = (SND2_DevInfo){.kind=SND2_KIND_PCM_OUT, .flags=SND2_DEV_SOFT_CPU | SND2_DEV_FM_SOFT};
    return 0;
}
static int caps(u32 id, SND2_Caps *out, u32 size)
{
    *out = (SND2_Caps){.fmt_count=1, .fmt={{44100,16,2,SND2_ENC_S16LE,0}}};
    return 0;
}
static int open_stream(const SND2_StreamDesc *d, u32 *id)
{
    *id = 1;
    return d->period_frames != 256 || d->lead_periods != 3;
}
static int start(u32 id) { running = 1; return 0; }
static int position(u32 id, SND2_Pos *p)
{
    if (running) {
        /* 512 frames take about 11.6 ms at 44.1 kHz. */
        played = 512 * (1 + polls / 12);
        ++polls;
    }
    *p = (SND2_Pos){.state=running ? SND2_ST_RUN : SND2_ST_IDLE,
                    .cap=1024, .played=played, .written=written, .time_ms=polls};
    return 0;
}
static int publish(u32 id, const void *pcm, u32 bytes)
{
    u32 room = 1024 - (written - played);
    u32 n = bytes / 4 < room ? bytes / 4 : room;
    written += n;
    return n * 4;
}
static int now(u32 *lo, u32 *hi) { *lo = polls * 1000; *hi = 0; return 0; }

int main(void)
{
    KernelAPI api = {.snd2_dev_count=devices, .snd2_dev_info=info, .snd2_caps=caps,
        .snd2_stream_open=open_stream, .snd2_stream_start=start, .snd2_stream_pos=position,
        .snd2_stream_write=publish, .sys_time_now=now, .mem_alloc=malloc, .mem_free=free};
    SNDL_ChipReq req = {.size=sizeof req, .chip=SND2_CHIP_OPNA,
        .flags=SNDL_REQ_PREFER_SOFT, .pol={SNDL_POL_SOFT,SNDL_POL_FAIL}};
    SNDL_ChipGot got;
    u32 chip;
    if (sndl_init(&api) || sndl_chip_open(&req,&chip,&got) || got.backend != SNDL_SOFT ||
        sndl_pump()) return 1;
    int rc;
    do {
        rc = sndl_prime_slice();
    } while (rc == OS32_ERR_AGAIN && polls < 50);
    return rc || polls >= 50 || written - played < 768;
}
