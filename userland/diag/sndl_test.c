#include "sndl.h"
#include <string.h>

/* Bind the diagnostic's private KAPI table to the shared mixer so we can
 * sample its actual stream immediately before drain close. */
extern KernelAPI *kapi;
static KernelAPI observed_api;
static KernelAPI *real_api;
static SND2_Pos final_pos;
static int have_pos;

#ifdef SNDL_PUMP_DIAG
#include "../../sys/hal/sound/snd2_refill_diag.h"
struct pump_sample {
    u32 sequence, us, played, written, queued, added, underruns;
};
static struct pump_sample samples[8192];
static struct pump_sample *current;
static u32 count;
static int need_position;

static u32 diag_dev, max_pump_us;
static int armed, captured;
static struct {
    u32 total, dma_step, event_stg, refill_tried, underruns, max_pump_us;
    u32 events[SND2_PI_RING];
} pi_dump;

static int observed_open(const SND2_StreamDesc *desc, u32 *stream)
{
    int rc = real_api->snd2_stream_open(desc, stream);
    if (!rc) {
        SND2_Caps caps;
        diag_dev = desc->dev;
        armed = !real_api->snd2_caps(diag_dev | SND2_CAPS_PI_TRACE | SND2_PI_ARM,
                                     &caps, sizeof caps);
    }
    return rc;
}

static int capture_pi(void)
{
    SND2_Caps caps;
    u32 request = diag_dev | SND2_CAPS_PI_TRACE;
    if (!armed || real_api->snd2_caps(request, &caps, sizeof caps)) return -1;
    pi_dump.total = caps.reserved[0];
    pi_dump.dma_step = caps.reserved[1];
    pi_dump.event_stg = caps.reserved[2];
    pi_dump.refill_tried = caps.reserved[3];
    pi_dump.underruns = caps.reserved[4];
    pi_dump.max_pump_us = max_pump_us;
    u32 first = pi_dump.total > SND2_PI_RING ? pi_dump.total - SND2_PI_RING : 0;
    for (u32 i = first; i < pi_dump.total;) {
        u32 slot = i % SND2_PI_RING;
        if (real_api->snd2_caps(request | (slot << 8), &caps, sizeof caps)) return -1;
        for (u32 j = 0; j < SND2_PI_BATCH && i < pi_dump.total; ++j, ++i)
            pi_dump.events[i-first] = caps.reserved[5+j];
    }
    return 0;
}

static void begin_sample(u32 now)
{
    u32 capacity = sizeof samples / sizeof samples[0];
    if (count) {
        u32 elapsed = now - samples[(count-1) % capacity].us;
        if (elapsed > max_pump_us) max_pump_us = elapsed;
    }
    current = &samples[count % capacity];
    *current = (struct pump_sample){.sequence=count++, .us=now};
    need_position = 1;
}

static int write_all(int fd, const void *data, u32 bytes)
{
    const char *p = data;
    while (bytes) {
        int written = real_api->sys_write(fd, p, bytes);
        if (written <= 0) return -1;
        bytes -= written;
        p += written;
    }
    return 0;
}

static int dump_pi(void)
{
    if (!captured) return -1;
    int fd = real_api->sys_open("/host/pi.bin", KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC);
    if (fd < 0) return fd;
    u32 n = pi_dump.total < SND2_PI_RING ? pi_dump.total : SND2_PI_RING;
    int rc = write_all(fd, &pi_dump, sizeof pi_dump - sizeof pi_dump.events + n * sizeof(u32));
    real_api->sys_close(fd);
    return rc;
}

static int observed_pos(u32 stream, SND2_Pos *pos)
{
    int rc = real_api->snd2_stream_pos(stream, pos);
    if (!rc && current && need_position) {
        current->played = pos->played;
        current->written = pos->written;
        current->queued = pos->written - pos->played;
        current->underruns = pos->underruns;
        need_position = 0;
    }
    return rc;
}

static int observed_write(u32 stream, const void *buf, u32 bytes)
{
    int rc = real_api->snd2_stream_write(stream, buf, bytes);
    if (current && rc > 0) current->added += (u32)rc / 4;
    return rc;
}

static int dump_samples(void)
{
    int fd = real_api->sys_open("/host/pump.bin", KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC);
    if (fd < 0) return fd;
    u32 n = sizeof samples / sizeof samples[0];
    u32 i = count > n ? count - n : 0;
    while (i < count) {
        u32 len = n - i % n;
        if (len > count - i) len = count - i;
        if (write_all(fd, &samples[i % n], len * sizeof *current)) {
            real_api->sys_close(fd);
            return -1;
        }
        i += len;
    }
    real_api->sys_close(fd);
    return 0;
}
#endif

static int observed_close(u32 stream, u32 how)
{
#ifdef SNDL_PUMP_DIAG
    captured = capture_pi() == 0;
#endif
    have_pos = real_api->snd2_stream_pos(stream, &final_pos) == 0;
    return real_api->snd2_stream_close(stream, how);
}

/* Algorithm 7, carrier 1 only, left output. The right channel marks each
 * 256-frame boundary so a capture can be aligned without a guest clock. */
static int soft_tone(KernelAPI *api)
{
    static const SND2_RegW tone[] = {
        {0,0x30,1,0}, {0,0x40,12,0}, {0,0x50,31,0}, {0,0x80,15,0},
        {0,0xb0,7,0}, {0,0xb4,0x80,0}, {0,0xa4,0x22,0}, {0,0xa0,0x69,0},
        {0,0x28,0x10,0}
    };
    static short marker[512] = {0, 12345};
    SND2_Fmt fmt = {44100, 16, 2, SND2_ENC_S16LE, 0};
    SNDL_ChipReq req = {.size=sizeof req, .chip=SND2_CHIP_OPNA,
                        .flags=SNDL_REQ_PREFER_SOFT, .pol={SNDL_POL_SOFT,SNDL_POL_FAIL}};
    SNDL_ChipGot got;
    u32 chip, voice, buf, start, now, hi;
    if (sndl_init(api) || sndl_chip_open(&req, &chip, &got)) return 2;
    if (got.backend != SNDL_SOFT || sndl_voice_new(&fmt, &voice) ||
        sndl_voice_submit(voice, marker, sizeof marker, SNDL_LOOP, &buf) ||
        sndl_voice_play(voice) || api->sys_time_now(&start, &hi) ||
        sndl_chip_write(chip, tone, sizeof tone / sizeof tone[0], start) != sizeof tone / sizeof tone[0])
        return 3;
#ifdef SNDL_PUMP_DIAG
    if (api->sys_time_now(&now, &hi)) return 4;
#endif
    do {
#ifdef SNDL_PUMP_DIAG
        begin_sample(now);
#endif
        if (sndl_pump() || api->sys_time_now(&now, &hi)) return 4;
#ifdef SNDL_PUMP_DIAG
        current = 0;
#endif
    } while (now-start < 2000000);
    if (sndl_voice_delete(voice) || sndl_chip_close(chip)) return 5;
    api->kprintf(7, "sndl soft OPNA left=fnum0269 block4 right=12345 period=256\n");
    return 0;
}

int main(int argc, char **argv, KernelAPI *api)
{
    SND2_Fmt fmt = {22050, 16, 1, SND2_ENC_S16LE, 0};
    short tone[] = {4096, -4096}, out[4] = {0};
    unsigned long voice, buffer, done, how;
    if (argc == 2 && !strcmp(argv[1], "soft")) {
        real_api = api;
        observed_api = *api;
        observed_api.snd2_stream_close = observed_close;
#ifdef SNDL_PUMP_DIAG
        observed_api.snd2_stream_open = observed_open;
        observed_api.snd2_stream_pos = observed_pos;
        observed_api.snd2_stream_write = observed_write;
#endif
        kapi = &observed_api;
        int rc = soft_tone(kapi);
#ifdef SNDL_PUMP_DIAG
        current = 0;
        if (dump_samples() || dump_pi()) rc = 7;
#endif
        kapi = api;
        sndl_init(api);
        if (have_pos) api->kprintf(7, "sndl soft underruns=%u\n", final_pos.underruns);
        if (!rc && (!have_pos || final_pos.underruns)) rc = 6;
        if (rc) api->kprintf(7, "sndl_test soft FAIL rc=%d\n", rc);
        else api->kprintf(7, "sndl_test soft PASS rc=0\n");
        return rc;
    }
    if (sndl_init(api) || sndl_voice_new(&fmt, &voice) ||
        sndl_voice_submit(voice, tone, sizeof(tone), 0, &buffer) ||
        sndl_voice_set(voice, fmt.rate, 0, 0) || sndl_voice_play(voice) || sndl_render(out, 2, fmt.rate) ||
        out[0] != tone[0] || out[1] != tone[0] ||
        out[2] != tone[1] || out[3] != tone[1] ||
        sndl_voice_done(voice, &done, &how) || done != buffer || how != SNDL_PLAYED ||
        sndl_voice_stop(voice) || sndl_voice_reset(voice) || sndl_voice_delete(voice)) return 1;
    api->kprintf(7, "sndl_test PASS\n");
    return 0;
}
