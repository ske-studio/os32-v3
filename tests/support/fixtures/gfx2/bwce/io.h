#ifndef RA266_BWCE_H
#include_next "io.h"
#else
#include "model.h"
#define irq_save bwce_irq_save
#define irq_restore bwce_irq_restore
#define outpd bwce_outpd
#define inpd bwce_inpd
#define outp bwce_outp

static inline unsigned irq_save(void)
{
    if (bridge.locked++) bridge.bad = 1;
    return bridge.flags;
}

static inline void irq_restore(unsigned flags)
{
    if (bridge.locked != 1 || flags != bridge.flags) bridge.bad = 1;
    bridge.locked = 0;
}

static inline void outpd(unsigned port, unsigned addr)
{
    if (!bridge.locked || port != 0xcf8) bridge.bad = 1;
    if (addr == 0x80000050) ++bridge.selects;
    else if (addr == 0x80000000) ++bridge.root_selects;
    else bridge.bad = 1;
    bridge.address = addr;
}

static inline unsigned inpd(unsigned port)
{
    if (!bridge.locked || port != 0xcfc) bridge.bad = 1;
    if (bridge.address == 0x80000000) {
        ++bridge.roots;
        return bridge.id;
    }
    if (bridge.address != 0x80000050) bridge.bad = 1;
    ++bridge.reads;
    return bridge.dbc << 24 | 0x123456;
}

static inline void outp(unsigned port, unsigned char value)
{
    if (!bridge.locked || port != 0xcff || bridge.address != 0x80000050) bridge.bad = 1;
    if (value & 2) bridge.restore = ++bridge.tick;
    else bridge.drop = ++bridge.tick;
    bridge.dbc = value;
    ++bridge.writes;
}
#endif
