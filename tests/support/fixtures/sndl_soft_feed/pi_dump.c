#define SNDL_PUMP_DIAG
#define main guest_main
#include "userland/diag/sndl_test.c"
#include "../fm_control/check.h"

static u32 words;
static int caps(u32 req, SND2_Caps *out, u32 bytes)
{
    u32 slot = (req >> 8) % SND2_PI_RING;
    out->reserved[0] = SND2_PI_RING + 3;
    out->reserved[1] = 411;
    out->reserved[2] = 260;
    out->reserved[3] = 1;
    out->reserved[4] = 2;
    for (u32 j = 0; j < SND2_PI_BATCH; ++j)
        out->reserved[5+j] = (slot+j) % SND2_PI_RING;
    return 0;
}
static int open_pi(const char *path, int flags) { return !strcmp(path, "/host/pi.bin") ? 1 : -1; }
static void close_pi(int fd) {}
static int write_pi(int fd, const void *data, u32 bytes)
{
    static const u32 header[] = {SND2_PI_RING+3, 411, 260, 1, 2, 50000};
    const u32 *p = data;
    check(bytes >= 4, "whole PI word");
    u32 expected = words < 6 ? header[words] : (words-6+3) % SND2_PI_RING;
    check(*p == expected, "diagnostic file header and chronological PI samples");
    ++words;
    return 4;
}
void _start(void)
{
    real_api = &observed_api;
    real_api->snd2_caps = caps;
    real_api->sys_open = open_pi;
    real_api->sys_write = write_pi;
    real_api->sys_close = close_pi;
    armed = 1;
    begin_sample(~0U - 9);
    for (u32 i = 0; i < 8200; ++i) begin_sample(49990+i);
    check(max_pump_us == 50000, "whole-run maximum pump gap");
    captured = !capture_pi();
    check(!dump_pi() && words == 6 + SND2_PI_RING, "complete PI export");
    passed();
}
