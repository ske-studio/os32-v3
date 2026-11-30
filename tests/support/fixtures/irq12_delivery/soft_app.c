/* Exercise the command with a timed guest and a PCM sink that keeps its handle. */
#define main v86_command_main
#include "userland/cmds/v86.c"
#undef main
#include "check.h"

static const char *expected_path, *expected_second;
static int rendered, submitted, offers, partial_end;
static i32 yield(void) { return 0; }
static int begin_rc, open_rc, exit_code, running, stream, ends, fallback, turns;
static int close_rc;
static unsigned room_calls;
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
    check(!running && !stream && dev == 16, "reset after stream release");
    *h = 123;
    return 0;
}
static int hw_reset(u32 h) { check(h == 123, "reset ownership"); ++resets; return 0; }
static int hw_close(u32 h) { check(h == 123, "close ownership"); return 0; }
static int begin(const V86_Begin *b, u32 *sid)
{
    check(b->flags == 1 && b->size == sizeof *b && b->path[0], "begin request");
    if (begin_rc) return begin_rc;
    check(!running && !stream, "command restart");
    running = 1;
    room_calls = 0;
    turns = 0;
    rendered = submitted = offers = 0;
    *sid = 11;
    return 0;
}
static int run(u32 sid, const void *input, void *buffer)
{
    const V86_RunIn *in = &((const V86_BatchIn *)input)->run;
    V86_Batch *batch = buffer;
    batch->count = 0;
    V86_Exit *ex = &batch->exit;
    *ex = (V86_Exit){0};
    check(sid == 11 && stream, "guest session");
    ++turns;
    if (turns == 1) {
        ex->reason = V86S_SLICE;
    } else if (turns == 2) {
        check(!in->reply_valid && in->irq_edge == 2 && !submitted, "interior expiry");
        if (partial_end) {
            *ex = (V86_Exit){.reason=V86S_END, .code=1};
            return 0;
        }
        *ex = (V86_Exit){.reason=V86S_IO, .port=0x188, .write=1, .value=0x27};
    } else if (turns == 3) {
        *ex = (V86_Exit){.reason=V86S_IO, .port=0x18a, .write=1, .value=0xaf};
    } else if (turns == 4) {
        ex->reason = V86S_SLICE;
    } else if (turns == 5) {
        check(!room_calls, "room queried inside PCM buffer");
        check(!in->reply_valid && in->irq_edge == 2 && !submitted, "buffer end expiry");
        *ex = (V86_Exit){.reason=V86S_IO, .port=0x188};
    } else if (turns == 6) {
        check(in->reply_valid && (in->value & 255) == 2 && !offers, "status reply");
        ex->reason = V86S_SLICE;
    } else if (turns == 7) {
        check(offers == 1 && !submitted, "zero acceptance");
        ex->reason = V86S_SLICE;
    } else if (turns == 8 && exit_code == 1) {
        check(!in->reply_valid && submitted == 37, "partial publication");
        ex->reason = V86S_SLICE;
    } else {
        check(!in->reply_valid && submitted == (exit_code == 1 ? 256 : 37), "complete suffix");
        ex->reason = exit_code == 6 || exit_code == 4 ? V86S_FAULT : V86S_END;
        ex->code = exit_code;
    }
    return 0;
}
static int end(u32 sid)
{
    check(running, "end guest once");
    running = 0;
    ++ends;
    return 0;
}
static int boot2(const char *path, const char *second) {
    if (expected_path)
        check(path == expected_path && second == expected_second, "fallback path pair");
    ++fallback;
    return fallback_reason;
}

int sndl_init(KernelAPI *kapi) { return 0; }
int sndl_chip_open(const SNDL_ChipReq *r, u32 *id, SNDL_ChipGot *got)
{
    if (open_rc) return open_rc;
    check(running && !stream && r->chip == SND2_CHIP_OPNA, "soft open");
    stream = *id = 1;
    got->backend = SNDL_SOFT;
    return 0;
}
int sndl_clock_begin(u32 chip, u32 *rate) { *rate = 44100; return 0; }
int sndl_clock_room(u32 chip) { ++room_calls; return submitted ? 0 : 256; }
int sndl_sync_write(u32 chip, u32 reg, u32 value)
{
    check(reg == 0x27 && value == 0xaf, "all mode bits");
    return 0;
}
int sndl_clock_snapshot(u32 chip, OS32_OpnaSnapshot *out)
{
    *out = (OS32_OpnaSnapshot){0};
    return 0;
}
int sndl_sync_read(u32 chip, u32 reg, u32 status, u32 *value)
{
    check(status && (reg == 0x27 || reg == 0), "status port");
    *value = 2;
    return 0;
}
int sndl_clock_render_guest(u32 chip, u8 *pcm, u32 room, u32 *samples, u32 *frames, u32 *changed)
{
    *changed = 1;
    check(room == 256u - rendered, "PCM append position");
    *samples = *frames = rendered ? room : 73;
    for (u32 i = 0; i < *frames; ++i) pcm[4*i] = rendered++;
    return 2;
}
int sndl_clock_submit(u32 chip, const u8 *pcm, u32 frames)
{
    check(frames == 256u - submitted && (rendered == 256 || (partial_end && !running)), "whole buffer before submit");
    for (u32 i = 0; i < frames; ++i)
        check(pcm[4*i] == (submitted+i < (u32)rendered ? (u8)(submitted+i) : 0), "PCM continuity");
    if (!offers++) return 0;
    int accepted = submitted ? frames : 37;
    submitted += accepted;
    return accepted;
}
int sndl_frame_close(u32 chip, u32 how)
{
    check(how == (exit_code == 1 ? SND2_CLOSE_DRAIN : SND2_CLOSE_ABORT), "close reason");
    check(room_calls == (unsigned)(rendered == 256 && submitted == 256), "one room query per completed handoff");
    check(submitted == (how == SND2_CLOSE_DRAIN ? 256 : 37), "retained suffix on close");
    stream = 0;
    return close_rc;
}
int sndl_chip_close(u32 chip) { stream = 0; return 0; }
void _start(void)
{
    static KernelAPI table = {.version = KAPI_VERSION, .snd2_dev_count = count, .snd2_dev_info = info,
                              .snd2_chip_open = hw_open, .snd2_chip_reset = hw_reset,
                              .snd2_chip_close = hw_close, .sys_yield = yield, .v86s_begin = begin, .v86s_run_batch = run,
                              .v86s_end = end, .v86_boot2 = boot2};
    api = &table;
    exit_code = 1;
    check(boot_sound("fmtone.fdi", 0) == 1 && !resets, "HLT reset count");
    check(!stream, "sound release after HLT");
    begin_rc = OS32_ERR_NOSYS;
    check(boot_sound("fmtone.fdi", 0) == 1 && fallback == 1, "legacy fallback");
    begin_rc = OS32_ERR_BUSY;
    check(boot_sound("fmtone.fdi", 0) == OS32_ERR_BUSY && fallback == 1, "busy fallback");
    begin_rc = 0;
    open_rc = OS32_ERR_IO;
    check(boot_sound("fmtone.fdi", 0) == open_rc && ends == 2 && fallback == 1, "open failure");
    check(!strcmp(boot_stage, "sndl_chip_open"), "sound failure stage");
    open_rc = 0;
    for (exit_code = 5; exit_code <= 6; ++exit_code)
        check(boot_sound("fmtone.fdi", 0) == exit_code, "command exit");
    check(resets == 1, "CTRL+STOP reset count");
    check(ends == 4 && !running && !stream, "command cleanup");
    char path[65];
    for (unsigned i = 0; i < 64; ++i) path[i] = 'a';
    path[64] = 0;
    expected_path = path;
    expected_second = "drive2.fdi";
    check(boot_sound(expected_path, expected_second) == 1 && fallback == 2, "long primary");
    expected_path = "drive1.fdi";
    expected_second = path;
    check(boot_sound(expected_path, expected_second) == 1 && fallback == 3, "long secondary");
    exit_code = 1;
    path[63] = 0;
    check(boot_sound(path, path) == 1 && fallback == 3, "63 byte paths");
    partial_end = 1;
    check(boot_sound(path, path) == 1 && rendered == 73, "partial final buffer");
    partial_end = 0;
    exit_code = 4;
    check(boot_sound(path, path) == 4 && resets == 2, "poll timeout result");
    exit_code = 5;
    close_rc = OS32_ERR_IO;
    check(boot_sound(path, path) == close_rc && resets == 3, "reset after close error");
    begin_rc = OS32_ERR_NOSYS;
    expected_path = 0;
    fallback_reason = 4;
    check(boot_sound("fmtone.fdi", 0) == 4 && resets == 4, "timeout reset count");
    table.snd2_caps = pcm_caps;
    table.snd2_stream_open = pcm_open_stream;
    table.snd2_stream_close = pcm_close_stream;
    pcm_first = 1;
    check(!sndreset_hardware(&table) && pcm_stops == 1, "PCM-only reset");
    pcm_open_rc = OS32_ERR_IO;
    device_count = 2;
    check(sndreset_hardware(&table) == OS32_ERR_IO && resets == 5 && pcm_stops == 1,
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
