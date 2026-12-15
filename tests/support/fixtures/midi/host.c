#include "sndl.h"

static u32 ticks, requests, live, status = 200, length, offset, waits;
static int probe, fail, bad, split, delay;
static const char *expect;
static u32 now(void) { return ticks; }
static i32 yield(void) { ++ticks; return 0; }

static i32 start(const char *s, u32 n)
{
    if (waits) return --waits ? OS32_ERR_FULL : OS32_ERR_AGAIN;
    ++requests;
    if (expect) {
        u32 i = 0;
        while (i < n && expect[i] && s[i] == expect[i]) ++i;
        if (i != n || expect[i]) bad = 1;
        expect = 0;
    }
    probe = s[10] == 'P';
    offset = 0;
    int h = live & 1;
    if (live & (1u << h)) bad = 1;
    live |= 1u << h;
    return h;
}

static i32 poll(i32 h, u32 *st, u32 *len)
{
    if (!(live & (1u << h))) bad = 1;
    if (delay && ticks < 100) return OS32_ERR_AGAIN;
    if (fail) return fail;
    *st = status;
    *len = probe && status == 200 ? 4 : length;
    return 0;
}

static i32 read_token(i32 h, void *p, u32 n)
{
    static const u8 data[] = {0x78, 0x56, 0x34, 0x92};
    if (h || n != 4 - offset) bad = 1;
    if (split && !offset) {
        split = 0;
        return OS32_ERR_AGAIN;
    }
    *(u8 *)p = data[offset++];
    return 1;
}

static i32 release(i32 h)
{
    if (!(live & (1u << h))) bad = 1;
    live &= ~(1u << h);
    return 0;
}

static KernelAPI api = {.get_tick = now, .sys_yield = yield, .host_open = start,
                        .host_status = poll, .host_read = read_token, .host_close = release};
KernelAPI *sound_api = &api;
#define CHECK(x) do { if (!(x) || bad) return 1; } while (0)

#ifndef MIDI_API_TEST
static int test(void)
{
    u32 h = 42;
    SNDL_MidiInfo info = {sizeof info};
    waits = 2;
    split = 1;
    expect = "os32.midi PROBE";
    CHECK(sndl_midi_count() == 1 && !live && ticks == 3 && offset == 4);
    status = 404;
    CHECK(sndl_midi_info(0, &info) == OS32_ERR_NOSYS && !live);
    length = 1;
    CHECK(sndl_midi_info(0, &info) == OS32_ERR_IO && !live);
    length = 0;
    status = 503;
    CHECK(sndl_midi_open(0, &h) == OS32_ERR_NOSYS && h == 42 && !live);
    status = 200;
    length = 1;
    CHECK(sndl_midi_open(0, &h) == OS32_ERR_IO && h == 42 && !live);
    length = 0;
    fail = OS32_ERR_AGAIN;
    CHECK(sndl_midi_open(0, &h) == OS32_ERR_TIMEOUT && ticks == 103 && !live);
    fail = 0;
    CHECK(!sndl_midi_open(0, &h) && h && live == 1);
    u32 before = requests;
    CHECK(sndl_midi_short(h, 0x503c90, 1) == OS32_ERR_NOSYS && requests == before);
    expect = "os32.midi SEND 92345678 903c50";
    CHECK(!sndl_midi_short(h, 0x503c90, 0) && !expect && live == 1);
    expect = "os32.midi CLOSE 92345678";
    CHECK(!sndl_midi_close(h) && !expect && !live);
    return 0;
}
#endif

void _start(void)
{
    int rc = test();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}
