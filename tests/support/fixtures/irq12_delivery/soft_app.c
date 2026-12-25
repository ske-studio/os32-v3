/* Exercise boot2 path forwarding, return codes and the command hardware reset. */
#define main v86_command_main
#include "userland/cmds/pc98/v86.c"
#undef main
#include "check.h"

static const char *expected_path, *expected_second;
static int resets, fallback_reason = 1;
static int device_count = 1, pcm_first, pcm_stops, pcm_open_rc;
static u32 pcm_flags = SND2_DEV_READY;
static int count(void) { return device_count; }
static int info(u32 i, SND2_DevInfo *out)
{
    int pcm = pcm_first && i == 0;
    *out = (SND2_DevInfo){.kind = pcm ? SND2_KIND_PCM_OUT : SND2_KIND_FM,
                          .flags = pcm ? pcm_flags : SND2_DEV_READY, .dev = pcm ? 1 : 16};
    return 0;
}
static int pcm_caps(u32 dev, SND2_Caps *out, u32 size)
{
    out->fmt[0] = (SND2_Fmt){44100, 16, 2, SND2_ENC_S16LE, 0};
    return 0;
}
static int pcm_open_stream(const SND2_StreamDesc *desc, u32 *id)
{
    check(desc->dev == 1 && desc->fmt.rate == 44100, "PCM reset format");
    if (pcm_open_rc) return pcm_open_rc;
    *id = 42;
    return 0;
}
static int pcm_close_stream(u32 id, u32 how)
{
    check(id == 42 && how == SND2_CLOSE_ABORT, "PCM abort");
    ++pcm_stops;
    return 0;
}
static int hw_open(u32 dev, u32 *h)
{
    check(dev == 16, "reset after stream release");
    *h = 123;
    return 0;
}
static int hw_reset(u32 h) { check(h == 123, "reset ownership"); ++resets; return 0; }
static int hw_close(u32 h) { check(h == 123, "close ownership"); return 0; }
static int boot2(const char *path, const char *second) {
    if (expected_path)
        check(path == expected_path && second == expected_second, "fallback path pair");
    return fallback_reason;
}

void _start(void)
{
    static KernelAPI table = {.version = KAPI_VERSION, .snd2_dev_count = count, .snd2_dev_info = info,
                              .snd2_chip_open = hw_open, .snd2_chip_reset = hw_reset,
                              .snd2_chip_close = hw_close, .v86_boot2 = boot2};
    api = &table;
    expected_path = "01234567890123456789012345678901234567890123456789012345678901234";
    expected_second = "drive2.fdi";
    check(boot_sound(expected_path, expected_second) == 1 && !resets, "HLT reset count");
    fallback_reason = 5;
    check(boot_sound(expected_path, expected_second) == 5 && resets == 1, "CTRL+STOP reset count");
    fallback_reason = 4;
    check(boot_sound(expected_path, expected_second) == 4 && resets == 2, "timeout reset count");
    fallback_reason = OS32_ERR_BUSY;
    check(boot_sound(expected_path, expected_second) == OS32_ERR_BUSY && resets == 2, "boot failure");
    table.snd2_caps = pcm_caps;
    table.snd2_stream_open = pcm_open_stream;
    table.snd2_stream_close = pcm_close_stream;
    pcm_first = 1;
    check(!sndreset_hardware(&table) && pcm_stops == 1, "PCM-only reset");
    pcm_open_rc = OS32_ERR_IO;
    device_count = 2;
    check(sndreset_hardware(&table) == OS32_ERR_IO && resets == 3 && pcm_stops == 1,
          "FM reset after PCM open error");
    device_count = 1;
    pcm_flags = SND2_DEV_READY | SND2_DEV_FAULTED;
    check(sndreset_hardware(&table) == OS32_ERR_NOTFOUND, "skip faulted PCM");
    pcm_flags = 0;
    check(sndreset_hardware(&table) == OS32_ERR_NOTFOUND, "skip unready PCM");
    device_count = 0;
    check(sndreset_hardware(&table) == OS32_ERR_NOTFOUND, "empty sound registry");
    passed();
}
