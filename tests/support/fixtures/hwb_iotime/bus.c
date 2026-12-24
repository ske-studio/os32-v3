#include "hwb_contract.h"
#include "../fail.h"
#include "io.h"
#include "hwb_time_hw.h"

u32 platform_hwb_iotime(struct hw_time_req *);
enum scenario { NO_TSC, IN, REP, PENDING, BUSY, ERROR, TIMEOUT, RESIDUAL, OVERFLOW };
static enum scenario test;
static int step, masked;

int arch_cpu_has_tsc(void) { return test != NO_TSC; }
u32 model_tick(void)
{
    static u32 ticks;
    if (masked) FAIL("wait_masked");
    ticks += 500;
    return ticks;
}
void outp(unsigned port, unsigned value)
{
    if (masked) FAIL("out_masked");
    switch (step++) {
    case 0: if (port != 0x432 || value) FAIL("bank"); break;
    case 1: if (port != 0x64c || value != (test == REP ? 0xb0 : 0xa0)) FAIL("drive"); break;
    case 8: if (port != 0x64e || value != 0xec) FAIL("identify"); break;
    default: FAIL("extra_out");
    }
}
unsigned inp(unsigned port)
{
    if (masked) FAIL("in_masked");
    int n = step++;
    if (n == 17 || (n == 15 && (test == ERROR || test == TIMEOUT))) {
        if (port != 0x64e) FAIL("status");
        return 0;
    }
    if (port != 0x74c) FAIL("alt");
    if (n == 6 || n == 13 || n == 18) return 0x80;
    if (n == 7) return test == PENDING ? 8 : test == BUSY ? 0x80 : 0;
    if (n == 14) return test == ERROR ? 1 : test == TIMEOUT ? 0 : 8;
    if (n == 19) return test == RESIDUAL ? 8 : 0;
    return 1;
}
unsigned irq_save(void)
{
    if (masked || step != 15) FAIL("mask");
    masked = 1;
    return 0x202;
}
void irq_restore(unsigned flags)
{
    if (!masked || flags != 0x202 || step != 17) FAIL("restore");
    masked = 0;
}
unsigned long long hwb_interval(void *p, u16 port, u32 width, u32 count, int rep, int empty)
{
    if (!masked || port != 0x640 || width != 2 || count != 256 ||
        rep != (test == REP) || empty != (step++ == 15)) FAIL("interval");
    if (empty) return 10;
    for (u32 i = 0; i < count; i++) ((u16 *)p)[i] = i;
    return test == OVERFLOW ? 1ULL << 32 : 100;
}
void _start(void)
{
    for (test = NO_TSC; test <= OVERFLOW; test++) {
        struct hw_time_req t = {.req={.width=2, .addr=test == REP},
                                .kind=test == REP ? HW_TIME_REP : HW_TIME_IDENT, .arg=47};
        step = 0;
        u32 rc = platform_hwb_iotime(&t);
        int end = test == NO_TSC ? 0 : test == PENDING || test == BUSY ? 8 :
                  test == ERROR || test == TIMEOUT ? 16 : 20;
        if (step != end || masked) FAIL("ident_finish");
        if (rc != (test == NO_TSC ? HW_NOSYS : test <= REP ? HW_OK : HW_IO_ERROR)) FAIL("status_code");
        if (!rc && (t.req.value != 47 || t.sum != 32640 || t.base != 10 || t.cycles != 100))
            FAIL("samples");
    }
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
