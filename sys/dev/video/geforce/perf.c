/*
 * Copyright 2012 Nouveau Community
 * Copyright 2013 Red Hat Inc.
 *
 * Permission is hereby granted, free of charge, to any person obtaining a
 * copy of this software and associated documentation files (the "Software"),
 * to deal in the Software without restriction, including without limitation
 * the rights to use, copy, modify, merge, publish, distribute, sublicense,
 * and/or sell copies of the Software, and to permit persons to whom the
 * Software is furnished to do so, subject to the following conditions:
 *
 * The above copyright notice and this permission notice shall be included in
 * all copies or substantial portions of the Software.
 *
 * THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
 * IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
 * FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL
 * THE COPYRIGHT HOLDER(S) OR AUTHOR(S) BE LIABLE FOR ANY CLAIM, DAMAGES OR
 * OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE,
 * ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR
 * OTHER DEALINGS IN THE SOFTWARE.
 *
 * Authors of the reference: Martin Peres, Ben Skeggs
 */
#include "feature5.h"
#include "command.h"
#include "diag/gfinit_pll.h"
#define GF_ROM_BIT_ONLY
#include "rom.inc"
#undef GF_ROM_BIT_ONLY

/* nouveau c03c1a1 nvkm/subdev/bios/perf.c:30-145. Offsets here are
 * byte offsets in the ROM, not device addresses. BMP signature:
 * nvkm/subdev/bios/base.c:181-182. Only the NV4a decode families are used. */
enum {
    PERF_BIT_PTR_BYTES=4, PERF_BIT_HEADER=6, PERF_BMP_HEADER=4,
    PERF_BMP_MINOR=6, PERF_BMP_MIN_MINOR=0x25, PERF_BMP_PTR=0x94,
    PERF_OLD_MIN_ENTRY=0x38, PERF_OLD_VOLT=0x38,
    PERF_NV4_MIN_ENTRY=0x0d, PERF_NEW_MIN_ENTRY=0x0e,
    PERF_KHZ_PER_MHZ=1000, PERF_NV4_MEMORY_SCALE=2000,
    PERF_OLD_CORE_SCALE=10, PERF_OLD_MEMORY_SCALE=20
};
struct perf_table { u32 base, header, count, length, stride; u8 version; };

static bool span(const struct gf5_rom_view *r,u32 off,u32 bytes)
{
    return off<=r->size && bytes<=r->size-off;
}
static u32 le16(const u8 *p) { return (u32)p[0] | (u32)p[1]<<8; }
static u32 le32(const u8 *p) { return le16(p) | le16(p+2)<<16; }
static i32 finish(struct gf5 *g,i32 rc)
{
    if (g) { g->source_rc=rc; g->last_rc=gf5_rc_map(rc); }
    return gf5_rc_map(rc);
}

static i32 table_read(struct gf5 *g,struct perf_table *t)
{
    const struct gf5_rom_view *r=&g->rom;
    if (!r->bytes || !r->size) return GF5_ENOTSUP;
    u32 data=0,length=0,base=0;
    u8 version=0;
    int found=gf_rom_bit_entry(r->bytes,r->size,'P',&data,&length,&version);
    if (found<0) return GF5_EBIOS;
    if (!found && (version==1 || version==2)) {
        if (length<PERF_BIT_PTR_BYTES) return GF5_EBIOS;
        base=le32(r->bytes+data);
        if (base) {
            if (!span(r,base,PERF_BIT_HEADER)) return GF5_EBIOS;
            const u8 *p=r->bytes+base;
            if (p[0]<0x20 || p[0]>=0x40) return GF5_ENOTSUP;
            *t=(struct perf_table){base,p[1],p[2],p[3],p[3]+p[4]*p[5],p[0]};
            if (t->header<PERF_BIT_HEADER) return GF5_EBIOS;
        }
    }
    if (!base) {
        static const u8 signature[]={0xff,0x7f,'N','V',0};
        for (u32 off=0;span(r,off,sizeof(signature));++off) {
            u32 i=0;
            while (i<sizeof(signature) && r->bytes[off+i]==signature[i]) ++i;
            if (i!=sizeof(signature)) continue;
            if (!span(r,off,PERF_BMP_MINOR+1)) return GF5_EBIOS;
            if (r->bytes[off+PERF_BMP_MINOR]<PERF_BMP_MIN_MINOR) return GF5_ENOTSUP;
            if (!span(r,off,PERF_BMP_PTR+2)) return GF5_EBIOS;
            base=le16(r->bytes+off+PERF_BMP_PTR);
            if (!base) return GF5_ENOTSUP;
            if (!span(r,base,PERF_BMP_HEADER)) return GF5_EBIOS;
            const u8 *p=r->bytes+base;
            *t=(struct perf_table){base,p[0],p[2],p[3],p[3],p[1]};
            if (t->header<PERF_BMP_HEADER) return GF5_EBIOS;
            break;
        }
        if (!base) return GF5_ENOTSUP;
    }
    u32 min_entry;
    switch (t->version) {
    case 0x12: case 0x13: case 0x14: min_entry=PERF_OLD_MIN_ENTRY; break;
    case 0x21: case 0x23: case 0x24: min_entry=PERF_NV4_MIN_ENTRY; break;
    case 0x25: case 0x30: case 0x35: min_entry=PERF_NEW_MIN_ENTRY; break;
    default: return GF5_ENOTSUP;
    }
    if (t->length<min_entry || !span(r,base,t->header+t->count*t->stride))
        return GF5_EBIOS;
    return GF5_OK;
}

/* clk/base.c:421-425: disabled pstates never enter the public list. */
static bool entry_valid(const u8 *p)
{
    return p[0]!=0xff;
}

static i32 entry_read(struct gf5 *g,u32 index,struct gf5_perf_entry *out)
{
    struct perf_table t;
    i32 rc=table_read(g,&t);
    if (rc) return rc;
    u32 bios_index=0, valid_index=0;
    const u8 *p=g->rom.bytes+t.base+t.header;
    for (;bios_index<t.count;++bios_index,p+=t.stride) {
        if (!entry_valid(p)) continue;
        if (valid_index==index) break;
        ++valid_index;
    }
    if (bios_index==t.count) return GF5_EINVAL;
    struct gf5_perf_entry e={0};
    e.pstate=p[0]; e.bios_index=(u8)bios_index;
    switch (t.version) {
    case 0x12: case 0x13: case 0x14:
        if (le32(p+1)>(u32)0xffffffffU/PERF_OLD_CORE_SCALE ||
            le32(p+5)>(u32)0xffffffffU/PERF_OLD_MEMORY_SCALE) return GF5_EBIOS;
        e.clock.core_khz=le32(p+1)*PERF_OLD_CORE_SCALE;
        e.clock.mem_khz=le32(p+5)*PERF_OLD_MEMORY_SCALE;
        e.fanspeed=p[0x37];
        if (t.length>PERF_OLD_VOLT) e.voltage=p[PERF_OLD_VOLT];
        break;
    case 0x21: case 0x23: case 0x24: {
        e.fanspeed=p[4]; e.voltage=p[5];
        e.clock.shader_khz=le16(p+6)*PERF_KHZ_PER_MHZ;
        i32 core=(i32)e.clock.shader_khz+(i32)(signed char)p[8]*PERF_KHZ_PER_MHZ;
        if (core<0) return GF5_EBIOS;
        e.clock.core_khz=(u32)core;
        e.clock.mem_khz=le16(p+0x0b)*PERF_NV4_MEMORY_SCALE;
        break;
    }
    case 0x25:
        e.fanspeed=p[4]; e.voltage=p[5];
        e.clock.core_khz=le16(p+6)*PERF_KHZ_PER_MHZ;
        e.clock.shader_khz=le16(p+0x0a)*PERF_KHZ_PER_MHZ;
        e.clock.mem_khz=le16(p+0x0c)*PERF_KHZ_PER_MHZ;
        break;
    case 0x30: case 0x35:
        e.fanspeed=p[6]; e.voltage=p[7];
        e.clock.core_khz=le16(p+8)*PERF_KHZ_PER_MHZ;
        e.clock.shader_khz=le16(p+0x0a)*PERF_KHZ_PER_MHZ;
        e.clock.mem_khz=le16(p+0x0c)*PERF_KHZ_PER_MHZ;
        break;
    }
    *out=e;
    return GF5_OK;
}

i32 gf5_perf_count(struct gf5 *g,u32 *out)
{
    if (!g || !out) return finish(g,GF5_EINVAL);
    struct perf_table t;
    i32 rc=table_read(g,&t);
    if (!rc) {
        u32 count=0;
        const u8 *p=g->rom.bytes+t.base+t.header;
        for (u32 i=0;i<t.count;++i,p+=t.stride)
            if (entry_valid(p)) ++count;
        *out=count;
    }
    return finish(g,rc);
}
i32 gf5_perf_get(struct gf5 *g,u32 index,struct gf5_perf_entry *out)
{
    if (!g || !out) return finish(g,GF5_EINVAL);
    return finish(g,entry_read(g,index,out));
}

static bool heat_le(const struct gf5_clock *a,const struct gf5_clock *b)
{
    return a->core_khz<=b->core_khz && a->shader_khz<=b->shader_khz;
}
static bool heat_lower(const struct gf5_clock *a,const struct gf5_clock *b)
{
    return heat_le(a,b) &&
           (a->core_khz<b->core_khz || a->shader_khz<b->shader_khz);
}
/* Decode the planned source as clock.c:read_pll/read_source does. In
 * particular fixedgain2 actual is NOT the frequency after both stages.
 * Compare the programmed core/shader readback against this decoded value. */
static i32 plan_decode(const struct gf5_plan *p,struct gf5_clock *c)
{
    u32 m=p->nn&255U,n=(p->nn>>8)&255U;
    if (!(p->nc&0x80000000U) || !m || !n) return GF5_ERANGE;
    u32 core=GF_PLL_REF*n/m;
    if ((p->nc&0x40000100U)==0x40000000U) {
        m=(p->nn>>16)&255U; n=(p->nn>>24)&255U;
        if (!m || !n) return GF5_ERANGE;
        core=core*n/m;
    }
    core>>=(p->nc>>16)&7U;
    u32 shader=0;
    if ((p->mux&3U)!=3U) return GF5_ERANGE;
    if (((p->mux>>4)&3U)==3U) shader=core;
    else if (((p->mux>>4)&3U)==2U) {
        m=p->sc&255U; n=(p->sc>>8)&255U;
        if (!(p->sc&0x80000000U) || !m || !n) return GF5_ERANGE;
        shader=(GF_PLL_REF*n/m)>>((p->sc>>16)&7U);
    } else return GF5_ERANGE;
    c->core_khz=core; c->shader_khz=shader;
    return core && shader ? 0 : GF5_ERANGE;
}

/* PROP raises use a ROM frequency. For voltage drops also recognize the
 * PLL readback of a ROM entry, using the same decoding as thermal control. */
i32 gf5_perf_check_voltage(struct gf5 *g,u32 core,u32 uv,bool readback)
{
    u32 count,required=0;
    if (!core || gf5_perf_count(g,&count)) return GF5_EINVAL;
    for (u32 i=0;i<count;++i) {
        struct gf5_perf_entry e;
        if (entry_read(g,i,&e)) return GF5_EINVAL;
        if (e.clock.core_khz!=core) {
            if (!readback) continue;
            struct gf5_plan plan;
            struct gf5_clock actual;
            if (gf5_clock_calc(g,&e.clock,&plan) || plan_decode(&plan,&actual) ||
                actual.core_khz!=core) continue;
        }
        u32 request;
        if (gf5_volt_check_id(g,e.voltage,e.voltage,&request) ||
            (required && required!=request)) return GF5_EINVAL;
        required=request;
    }
    return required && uv>=required ? 0 : GF5_EINVAL;
}

/* In MANUAL compare against the actual duty, not AUTO's last cstate.
 * Keep performance changes on the correct side of core programming. */
static i32 perf_fan(struct gf5 *g,u8 percent,i32 direction)
{
    if (g->fan.mode!=GF5_FAN_MANUAL) return gf5_fan_cstate(g,percent,direction);
    u32 current;
    i32 rc=gf5_fan_get(g,&current);
    if (rc) return rc;
    if (direction>0 ? percent<=current : percent>=current) return 0;
    return gf5_fan_manual(g,percent);
}

/* service owns busy/phase admission checks and the outer absolute deadline.
 * Do not replace that deadline here: restore may nest performance work.
 * PM decision 15: clock_calc fills mc/mn too; RAM only programs the plan.
 * PM decision 21: RAM owns its pause/unpause and admission preservation.
 * In particular, nested restore must keep admission closed until publication.
 * Ordering: nouveau nvkm/subdev/clk/base.c:159-215,266-305. */
i32 gf5_perf_select(struct gf5 *g,u8 index)
{
    if (!g) return GF5_EINVAL;
    struct gf5_perf_entry e;
    struct gf5_plan plan={0};
    bool programming=false;
    i32 rc=entry_read(g,index,&e), absent=0;
    if (rc) return finish(g,rc);
    if (gf5_above_ceiling(g,&e.clock))
        return finish(g,GF5_EBUSY);
    g->source_rc=0;
    rc=gf5_clock_calc(g,&e.clock,&plan);
    if (rc) return rc;
    rc=gf5_plan_ceiling(g,&plan);
    if (rc) return finish(g,rc);
#define OPTIONAL(call) do { \
    g->source_rc=0; rc=(call); \
    if (gf5_rc_map(rc)==GF5_ENODEV) { absent=g->source_rc ? g->source_rc : rc; } \
    else if (rc) goto fault; \
} while (0)
    /* clk/base.c:178-192 only tolerates a missing component. Resolve all
     * support before RAM changes hardware; unsupported tables are errors. */
    OPTIONAL(gf5_fan_check_cstate(g,e.fanspeed));
    OPTIONAL(gf5_volt_check_id(g,e.voltage,e.voltage,0));
    if (e.fanspeed<g->fan.min_duty) e.fanspeed=g->fan.min_duty;
    programming=true;
    g->source_rc=0; rc=gf5_ram_prog(g,&plan);
    if (rc) goto lower;
    OPTIONAL(perf_fan(g,e.fanspeed,+1));
    OPTIONAL(gf5_volt_id(g,e.voltage,e.voltage,+1));
    g->source_rc=0; rc=gf5_clock_prog(g,&plan);
lower: {
    i32 saved_rc=rc, saved_source=g->source_rc;
    /* clk/base.c:201-216: lowering errors do not replace prog rc. */
    (void)gf5_volt_id(g,e.voltage,e.voltage,-1);
    (void)perf_fan(g,e.fanspeed,-1);
    rc=saved_rc; g->source_rc=saved_source;
    if (rc) goto fault;
}
#undef OPTIONAL
    /* Keep absence visible while returning success for available features. */
    (void)finish(g,absent);
    return GF5_OK;
fault: {
        i32 source=g->source_rc ? g->source_rc : rc;
        i32 mapped=gf5_rc_map(rc);
        if (programming) { g->phase=GF5_FAULT; g->accepting=false; }
        g->source_rc=source; g->last_rc=mapped;
        return mapped;
    }
}

/* Heat policy: GF_GUARD_THERM_DESIGN §6. therm.c owns the one-second
 * sample deadline; do not borrow its next_sensor or a fan deadline here.
 * nouveau therm/temp.c:104-158 supplies thresholds, clk/nv40.c:146-195
 * supplies core-only programming. Three-sample recovery is OS32 policy. */
/* ROM walk, no heap or retained array. Order is core descending, shader
 * descending, BIOS index ascending. Only a strictly lower decoded clock
 * is reachable; never write an equal clock at the bottom. */
static i32 heat_next(struct gf5 *g,const struct gf5_clock *from,
                     struct gf5_clock *request,struct gf5_clock *decoded,bool *found)
{
    u32 count;
    i32 rc=gf5_perf_count(g,&count);
    if (rc) return rc;
    *found=false;
    struct gf5_perf_entry best={0};
    for (u32 i=0;i<count;++i) {
        struct gf5_perf_entry e;
        rc=entry_read(g,i,&e);
        if (rc) return rc;
        if (!e.clock.shader_khz) e.clock.shader_khz=e.clock.core_khz;
        if (!heat_lower(&e.clock,from)) continue;
        if (*found && (e.clock.core_khz<best.clock.core_khz ||
            (e.clock.core_khz==best.clock.core_khz &&
             (e.clock.shader_khz<best.clock.shader_khz ||
              (e.clock.shader_khz==best.clock.shader_khz && e.bios_index>best.bios_index)))))
            continue;
        struct gf5_plan plan;
        struct gf5_clock actual=e.clock;
        e.clock.mem_khz=g->heat.entry_clock.mem_khz;
        rc=gf5_clock_calc(g,&e.clock,&plan);
        if (rc) return rc;
        rc=plan_decode(&plan,&actual);
        if (rc) return rc;
        if (!heat_lower(&actual,from)) continue;
        best=e; *decoded=actual; *found=true;
    }
    if (*found) *request=best.clock;
    return 0;
}
static i32 heat_error(struct gf5 *g,i32 rc)
{
    i32 raw_rc=g->source_rc ? g->source_rc : rc;
    g->heat.cool_samples=0;
    g->last_rc=gf5_rc_map(rc); g->source_rc=raw_rc;
    gf5_stop_request(g,g->last_rc,g->temperature,raw_rc);
    return g->last_rc;
}
i32 gf5_heat_step(struct gf5 *g,const struct gf5_thermal *sample,u64 now)
{
    (void)now; /* Exactly one call per sensor sample, no catch-up work. */
    if (!g) return GF5_EINVAL;
    g->source_rc=0;
    if (!sample || !sample->calibrated) {
        g->heat.cool_samples=0;
        return g->heat.down_active ? heat_error(g,GF5_EIO) : finish(g,GF5_EIO);
    }
    const i64 temp=sample->milli_c;
    const i64 down=(i64)g->fan.threshold[1]*1000;
    const i64 cool=((i64)g->fan.threshold[1]-g->fan.hyst[1])*1000;
    if (temp>=(i64)g->fan.threshold[3]*1000) {
        gf5_stop_request(g,GF5_ESTATE,sample->milli_c,0); g->heat.cool_samples=0;
        return finish(g,0); /* T1/F0s consume shutdown before any PLL work. */
    }
    if (gf5_stopping(g)) return g->stop->reason;
    if (!g->heat.down_active && temp<down) return finish(g,0);
    bool lowering=temp>=down;
    if (!lowering) {
        if (temp>cool || g->heat.critical_paused) {
            g->heat.cool_samples=0; return finish(g,0);
        }
        if (++g->heat.cool_samples<GF5_HEAT_COOL_SAMPLES) return finish(g,0);
        g->heat.cool_samples=0;
    } else g->heat.cool_samples=0;
    if (g->phase!=GF5_RUN || !g->ch || g->ch->state!=GF2_RUN ||
        g->ch->fault.latched || !g->ch->f || !g->ch->f->running)
        return finish(g,0);
    if (g->heat.down_active && g->heat.epoch!=g->ch->epoch)
        return heat_error(g,GF5_ESTATE);
    struct gf5_clock current;
    i32 rc=gf5_clock_read(g,&current);
    if (rc) return heat_error(g,rc);
    if (!current.core_khz || !current.shader_khz || !current.mem_khz)
        return heat_error(g,GF5_ESTATE);
    if (!g->heat.down_active) {
        g->heat.entry_clock=current; g->heat.ceiling=current;
        g->heat.epoch=g->ch->epoch; g->heat.down_active=true;
    }
    struct gf5_clock request={0},decoded={0}; bool found=false;
    if (lowering) rc=heat_next(g,&current,&request,&decoded,&found);
    else {
        /* Reconstruct precisely the descending reachable chain from entry.
         * The entry itself is the top, even when boot is 200 MHz and the
         * BIOS advertises 300 MHz. Never invent a 300 MHz recovery step. */
        struct gf5_clock cursor=g->heat.entry_clock,previous=cursor;
        for (;;) {
            struct gf5_clock next_request,next_decoded;
            rc=heat_next(g,&cursor,&next_request,&next_decoded,&found);
            if (rc || !found) { found=false; break; }
            if (heat_le(&next_decoded,&current)) {
                request=previous; found=heat_lower(&current,&previous); break;
            }
            previous=next_request; cursor=next_decoded;
        }
    }
    if (rc) return heat_error(g,rc);
    if (!found) return finish(g,0);
    request.mem_khz=g->heat.entry_clock.mem_khz;
    struct gf5_plan plan;
    rc=gf5_clock_calc(g,&request,&plan);
    if (!rc) { decoded=request; rc=plan_decode(&plan,&decoded); }
    if (!rc && (!heat_le(&decoded,&g->heat.entry_clock) ||
        (lowering && !heat_lower(&decoded,&current)))) rc=GF5_ERANGE;
    if (rc) return heat_error(g,rc);
    if (!lowering && !heat_lower(&current,&decoded)) return finish(g,0);
    struct gf5_clock old_ceiling=g->heat.ceiling;
    /* Policy alone authorizes one recovery step, checked against entry above. */
    g->heat.ceiling=decoded;
    rc=gf5_clock_prog(g,&plan); /* No RAM, voltage or fan change. */
    g->heat.ceiling=old_ceiling;
    if (rc) return heat_error(g,rc);
    rc=gf5_clock_read(g,&current);
    if (!rc && (current.core_khz!=decoded.core_khz ||
                current.shader_khz!=decoded.shader_khz)) rc=GF5_EIO;
    if (rc) return heat_error(g,rc);
    g->heat.ceiling=decoded;
    if (!lowering && request.core_khz==g->heat.entry_clock.core_khz &&
        request.shader_khz==g->heat.entry_clock.shader_khz)
        g->heat.down_active=false;
    return finish(g,0);
}
