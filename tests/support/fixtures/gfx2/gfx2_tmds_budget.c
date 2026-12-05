#include "sys/dev/video/geforce/display/api.h"
#include "sys/dev/video/geforce/foundation.h"
#include "kprintf.h"

/* Record product I/O at the device boundary. The guarded endpoint is the
 * first-stage control. The raw endpoint exposes the current encoder's gap. */
static struct gf4_state state;
static struct gf_foundation foundation;
static struct gf2_chan channel = {.f=&foundation};
static u32 end, now, script_dl, scripts, post_reads, late_mmio, late_owner;
static int inject, guarded;

i32 gf4_route_check(struct gf4_ctx *ctx,const struct gf4_route *route) { return 0; }
void __cdecl kprintf(u8 attr, const char *fmt, ...) {}
static int clock_us(void *p, u32 *out)
{
    if (scripts && inject==1) now=end;
    *out=now;
    return 0;
}
static i32 script(void *p,const struct gf4_route *r,u32 khz,u32 dl)
{
    scripts++;
    script_dl=dl;
    now=end-1;
    return 0;
}
static int read_reg(void *p,u32 bar,u32 reg,u32 width,u32 *value)
{
    if (scripts && reg == 0x680848) {
        if (guarded && now >= end) return GF4_ETIME;
        post_reads++;
    }
    if (now >= end) late_mmio++;
    *value=0;
    return 0;
}
static int write_reg(void *p,u32 bar,u32 reg,u32 width,u32 value)
{
    int owner = scripts && reg == 0x6013d4 && value == 0x44;
    if (guarded && now >= end) return GF4_ETIME;
    if (now >= end) {
        late_mmio++;
        late_owner += owner;
    }
    /* Last FP_TG store completed on time. The next clock sample and all
     * owner accesses now see expiry, including a future pre-owner check. */
    if (scripts && inject==2 && reg==0x680848) now=end;
    return 0;
}
static int trial(u32 deadline, int fault, int guard)
{
    static const struct gf4_exec_ops ops={.tmds_script=script};
    struct gf4_ctx ctx={.state=&state,.ch=&channel,.ready=1,.exec=&ops,.deadline=deadline};
    struct gf4_route route={.type=GF4_TMDS,.or_mask=1};
    struct gfinit_mode mode={0};
    state.head[0].mode.t=(struct gf4_timing){1000,10,11,12,13,10,11,12,13};
    foundation.io.read=read_reg;
    foundation.io.write=write_reg;
    foundation.io.timing.clock_us=clock_us;
    end=deadline;
    now=deadline-10;
    inject=fault;
    guarded=guard;
    scripts=post_reads=late_mmio=late_owner=0;
    int rc=gf4_tmds_load(&ctx,&route,&mode,deadline);
    if (scripts!=1 || script_dl!=deadline) return 1;
    if (!fault) return rc || post_reads!=1 || late_mmio ? 2 : 0;
    if (guard) {
        if (late_owner) return 4;
        if (rc!=GF4_ETIME || late_mmio || post_reads!=(fault==2)) return 3;
    } else {
        if (rc==GF4_ETIME && ctx.deadline==end && !late_mmio) return 0;
        /* Known K1b gap only: deadline renewal and actual late issue. */
        if (rc || ctx.deadline!=(fault==1 ? end : end-1)+GF2_TIMEOUT_US || post_reads!=1 ||
            late_owner!=1 || late_mmio!=(fault==1 ? 5u : 2u)) return 5;
        static const char msg[]="XFAIL K1b TMDS: renewed deadline and late MMIO\n";
        __asm__ volatile("int $0x80" :: "a"(4),"b"(1),"c"(msg),"d"(sizeof(msg)-1) : "memory");
    }
    return 0;
}
void _start(void)
{
    int rc=0;
    for (u32 dl=250000; !rc && dl<=1000000; dl*=4)
        for (int fault=0; !rc && fault<3; fault++)
            for (int guard=0; !rc && guard<2; guard++) rc=trial(dl,fault,guard);
    __asm__ volatile("int $0x80" :: "a"(1),"b"(rc));
    __builtin_unreachable();
}
