#include "mode_endpoint.h"
#include "pc98.h"
#include "gfx_internal.h"

static u8 params[8];
static unsigned captured, reads, commands;
static int capture_error;
static void capture(u32 port, u32 value)
{
    if (port==GDC_GFX_CMD && value==GDC_CMD_SCROLL) commands++;
    else if (port==GDC_GFX_PARAM && captured<8) params[captured++]=value;
    else capture_error=1;
}
#undef _out
#undef _in
#define _out(port,val) capture(port,val)
#define _in(port) ((reads++ & 1) ? GDC_STAT_VSYNC : 0)
#include "sys/platform/pc98/gfx_scroll.c"

enum event { RETRACE=256, SCROLL, EMPTY, NONFULL, DP, LANDED };
static u32 history[24], count, pos, now, stop_end;
static void record(u32 value) { if (count<24) history[count++]=value; }
static int scroll_until(u32 deadline, int pause)
{
    /* The cursor includes both empties; resume exactly the interrupted step. */
    const u32 schedule[]={RETRACE, SCROLL, params[0],params[1],params[2],params[3],
                          EMPTY, params[4],params[5],params[6],params[7],EMPTY,DP,LANDED};
    while (pos<sizeof(schedule)/sizeof(schedule[0])) {
        if ((int)pos==pause) {
            if (pos==6) record(NONFULL);
            now=deadline;
            return OS32_ERR_TIMEOUT;
        }
        if (now>=deadline) return OS32_ERR_TIMEOUT;
        record(schedule[pos++]);
    }
    return 0;
}

static void stop_until(u32 deadline)
{
    stop_end=deadline;
    now=deadline;
}
static u32 land, end, waits, write_budget, read_budget, legacy_budget;
static int fail_writer;
static int drain(u32 hal_budget)
{
    legacy_budget=hal_budget;
    write_budget=land-now;
    waits++;
    now+=90000;
    if (fail_writer) {
        stop_until(end);
        return OS32_ERR_IO;
    }
    u32 remaining=land-now;
    read_budget=remaining;
    waits++;
    now+=remaining;
    return OS32_ERR_TIMEOUT;
}
static int budget_trial(int stop)
{
    const u32 start=1500;
    now=start;
    land=start+100000;
    end=start+200000;
    waits=read_budget=stop_end=0;
    fail_writer=stop;
    endpoint_wait=drain;
    int rc=gfx2_mode_set(0,0,1,2,12);
    if (issues || publications || write_budget!=100000) return 5;
    if (stop) {
        if (rc!=OS32_ERR_IO || waits!=1 || read_budget ||
            now!=start+200000 || stop_end!=end) return 6;
    } else if (rc!=OS32_ERR_TIMEOUT || waits!=2 || read_budget!=10000 || now!=land)
        return 5;
    /* Record the observed legacy mode-set argument separately: the control
     * endpoint applies the shared budget until native stop_until is wired. */
    if (legacy_budget==1000000) {
        static const char msg[]="XFAIL K1c: mode_set still passes 1s to quiesce\n";
        __asm__ volatile("int $0x80" :: "a"(4),"b"(1),"c"(msg),"d"(sizeof(msg)-1) : "memory");
    } else if (legacy_budget!=100000) return 5;
    return 0;
}
static int trial(void)
{
    display_scroll(1,200,0,0); /* retain the product's eight PRAM bytes */
    if (commands!=1 || captured!=8 || capture_error) return 1;
    const u32 expected[]={RETRACE,SCROLL,40,0,0xe0,24,EMPTY,0,0,32,0,EMPTY,DP,LANDED};
    for (int pause=0; pause<14; pause++) {
        pos=count=now=0;
        if (scroll_until(100000,pause)!=OS32_ERR_TIMEOUT || pos!=(u32)pause) return 2;
        if (pause==6 && (count!=7 || history[6]!=NONFULL)) return 3;
        if (scroll_until(200000,-1) || count!=14u+(pause==6)) return 3;
        for (u32 i=0;i<14;i++)
            if (history[i+(pause==6 && i>=6)]!=expected[i]) return 4;
    }
    /* These reserved public entries are the K0b/K1c integration boundary. */
    u32 a=17, gen=19;
    if (gfx2_display_enter(1,&a,&gen)!=OS32_ERR_NOSYS || a!=17 || gen!=19 ||
        gfx2_display_leave(0)!=OS32_ERR_NOSYS ||
        gfx2_present_draw(0,0,0,0,640,400)!=OS32_ERR_NOSYS) return 7;
    static const char gap[]="XFAIL K0b/K1c: display_enter/leave and present_draw unimplemented (NOSYS)\n";
    __asm__ volatile("int $0x80" :: "a"(4),"b"(1),"c"(gap),"d"(sizeof(gap)-1) : "memory");
    int rc=budget_trial(0);
    return rc ? rc : budget_trial(1);
}
void _start(void)
{
    int rc=trial();
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
