/* Native production transport. Permanent boot maps: no kpeek/recover window,
 * no temporary PTE edits. P5 owns paging_map_phys before reservation freeze. */
#include "production.h"
#include "geforce_module.h"
#include "../../../include/sys.h"
#define GF_PRODUCTION_WAIT_POLLS 1000000U

int gf_production_mapped(struct gf_production *p)
{
    for (u32 i=0;i<RECOVER_BAR_COUNT;i++) {
        const struct recover_bar_extent *b=&p->display.bars[i];
        if (geforce_range_reserved(b->base, b->length)) return -1;
    }
    return 0;
}
/* STUB(gf-words): 恒等写像をやめ、MMIO に LE の口を使う */
int gf_production_mmio(struct gf_production *p, u32 bar, u32 off, u32 width,
                        bool write, u32 *value)
{
    u32 phys=p->display.bars[bar].base+off;
    if (width==1) {
        volatile u8 *v=P2V_IO(phys);
        if (write) *v=(u8)*value; else *value=*v;
    } else if (width==2) {
        volatile u16 *v=P2V_IO(phys);
        if (write) *v=(u16)*value; else *value=*v;
    } else {
        volatile u32 *v=P2V_IO(phys);
        if (write) *v=*value; else *value=*v;
    }
    return 0;
}
int gf_production_clock(void *opaque, u32 *value)
{
    (void)opaque;
    u32 hi;
    return sys_time_now(value,&hi);
}
int gf_production_wait(void *opaque, u32 us)
{
    while (us) {
        u32 part=us>GF_INIT_WAIT_CHUNK_US ? GF_INIT_WAIT_CHUNK_US : us;
        u32 start,now;
        int rc=gf_production_clock(opaque,&start);
        if (rc) return rc;
        u32 i;
        for (i=0;i<GF_PRODUCTION_WAIT_POLLS;i++) {
            rc=gf_production_clock(opaque,&now);
            if (rc) return rc;
            if (now-start>=part) break;
        }
        if (i==GF_PRODUCTION_WAIT_POLLS) return -1; /* finite if PIT stops */
        us-=part;
    }
    return 0;
}
