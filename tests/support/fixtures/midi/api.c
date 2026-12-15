#define MIDI_API_TEST
static int test(void);
#include "host.c"

static int test(void)
{
    u32 h, old;
    SNDL_MidiInfo info = {0};
    u8 maximum[513] = {0xc0};
    CHECK(sndl_midi_info(0, &info) == OS32_ERR_INVAL);
    CHECK(sndl_midi_open(1, &h) == OS32_ERR_INVAL && !requests);
    CHECK(!sndl_midi_open(0, &h) && h);
    CHECK(sndl_midi_open(0, &old) == OS32_ERR_BUSY);
    CHECK(sndl_midi_long(h, maximum, 513) == OS32_ERR_INVAL);
    CHECK(!sndl_midi_long(h, maximum, 512));
    CHECK(!sndl_midi_short(h, 0x643c90, 0));
    CHECK(!sndl_midi_long(h, "\x40\x50", 2));
    CHECK(sndl_midi_short(h, 0xffff00d0, 0) == OS32_ERR_NOSYS);
    CHECK(sndl_midi_short(h, 0x100c0, 0) == OS32_ERR_INVAL);
    CHECK(sndl_midi_short(h, 0x808090, 0) == OS32_ERR_INVAL);
    CHECK(sndl_midi_short(h, 0xf83c90, 0) == OS32_ERR_INVAL);
    CHECK(sndl_midi_short(h, 0x4030, 0) == OS32_ERR_INVAL);
    CHECK(sndl_midi_long(h, "\x01\x02\xf8", 3) == OS32_ERR_NOSYS);
    for (int i = 0; i < 2; i++) {
        u8 msg[] = {0xc0, 1, 0x90, 2, i ? 0xd0 : 0xa0};
        u32 before = requests;
        CHECK(sndl_midi_long(h, msg, 5) == OS32_ERR_INVAL);
        CHECK(sndl_midi_long(h, msg + 4, 1) == OS32_ERR_NOSYS);
        CHECK(sndl_midi_long(h, msg, 3) == OS32_ERR_INVAL);
        CHECK(sndl_midi_long(h, msg + 1, 1) == OS32_ERR_INVAL);
        CHECK(requests == before);
        status = i ? 400 : 501;
        CHECK(sndl_midi_long(h, msg, 2) == (i ? OS32_ERR_INVAL : OS32_ERR_NOSYS));
        status = 200;
        CHECK(sndl_midi_long(h, msg + 1, 1) == OS32_ERR_INVAL);
        CHECK(!sndl_midi_long(h, "\x40\x50", 2));
    }
    CHECK(!sndl_midi_reset(h));
    CHECK(sndl_midi_long(h, "\x40\x50", 2) == OS32_ERR_INVAL);
    status = 410;
    info.size = sizeof info;
    u32 before = requests;
    CHECK(sndl_midi_count() == 1 && !sndl_midi_info(0, &info) && requests == before);
    CHECK(info.kind == 1 && info.name[0] == 'H' && !info.name[31]);
    CHECK(sndl_midi_reset(h) == OS32_ERR_STALE && !live);
    for (int i = 0; i < 4; ++i) {
        old = h;
        status = 200;
        CHECK(!sndl_midi_open(0, &h) && old != h);
        CHECK(sndl_midi_close(old) == OS32_ERR_INVAL);
        if (i < 2) {
            status = 500;
            CHECK((i ? sndl_midi_close(h) : sndl_midi_reset(h)) == OS32_ERR_IO);
        } else {
            ticks = 0;
            delay = 1;
            fail = i == 2 ? OS32_ERR_HOSTDOWN : OS32_ERR_AGAIN;
            CHECK(sndl_midi_reset(h) == (i == 2 ? OS32_ERR_HOSTDOWN : OS32_ERR_TIMEOUT));
            CHECK(ticks == 100);
            fail = delay = 0;
        }
        CHECK(!live && sndl_midi_reset(h) == OS32_ERR_INVAL);
    }
    return 0;
}
