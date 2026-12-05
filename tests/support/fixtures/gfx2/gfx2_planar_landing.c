#include "mode_endpoint.h"

struct banks { u8 visible, write, saved, draw, dirty, color; };
static const struct banks old={1,0,3,7,1,0x63};
static struct banks hw;
static u32 tick, last_stop, sid;
static int outs, held;

static int sleep_until(u32 duration, u32 deadline)
{
    if (duration >= deadline-tick) { tick=deadline; return OS32_ERR_TIMEOUT; }
    tick+=duration;
    return 0;
}
enum fault { FENCE, STOP, PRE_DP, POST_DP, RESTORE_ALIAS, RESTORE };
static int present(enum fault fail)
{
    const u32 land=tick+100000, end=tick+200000;
    struct banks snapshot=hw;
    if (fail==FENCE) {
        if (sleep_until(100000,land)) return OS32_ERR_IO;
    }
    if (fail==STOP) {
        sleep_until(90000,land);
        last_stop=end;
        sleep_until(110000,last_stop);
        held=1; sid=0;
        return OS32_ERR_IO;
    }
    if (fail==PRE_DP) return sleep_until(100000,land);
    hw.visible=0;
    hw.write=1;
    outs++;
    sleep_until(100000,land);
    sid=0;
    if (fail==RESTORE || sleep_until(95000,end)) { held=1; return OS32_ERR_IO; }
    if (gfx2_mode_set(0,0,1,1,11)) return OS32_ERR_IO;
    hw=snapshot;
    if (fail==RESTORE_ALIAS && sleep_until(7000,end)) {
        held=1;
        return OS32_ERR_IO;
    }
    sid=24;
    return OS32_ERR_TIMEOUT;
}
static int trial(void)
{
    for (enum fault f=FENCE;f<=RESTORE;f++) {
        hw=old; tick=250; sid=13; outs=held=last_stop=0;
        int rc=present(f);
        if (f==FENCE && (rc!=OS32_ERR_IO || outs || tick!=100250)) return 1;
        if (f==STOP && (rc!=OS32_ERR_IO || outs || last_stop!=200250 ||
            tick!=200250 || !held || sid)) return 2;
        if (f==PRE_DP && (rc!=OS32_ERR_TIMEOUT || outs || sid!=13 || hw.visible!=1 ||
            hw.write || hw.saved!=3 || hw.dirty!=1)) return 3;
        if (f==POST_DP && (rc!=OS32_ERR_TIMEOUT || outs!=1 || sid!=24 || held ||
            hw.visible!=1 || hw.write || hw.saved!=3 || hw.draw!=7 ||
            hw.dirty!=1 || hw.color!=0x63)) return 4;
        if (f==RESTORE_ALIAS && (tick!=200250 || rc!=OS32_ERR_IO || !held || sid)) return 5;
        if (f==RESTORE && (rc!=OS32_ERR_IO || !held || sid)) return 6;
    }
    return 0;
}
void _start(void)
{
    int rc=trial();
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
