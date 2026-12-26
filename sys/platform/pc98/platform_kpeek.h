#ifndef PLATFORM_KPEEK_H
#define PLATFORM_KPEEK_H
#include "sys/kern/kdebug/kpeek.h"
#include "pc98.h"
#include "sys/platform/pc98/kdebug/generated/kdebug_import_macros.h"

#define PLATFORM_KPEEK_LAN 1
static inline int platform_kpeek_denied(u32 page)
{
    return page >= TVRAM_CHAR_BASE && page < BIOS_ROM_BASE;
}

u32 kpeek_mmio(KdebugPeek *req);
u32 kpeek_lan_send(const KdebugPeek *req);
u32 kpeek_lan_probe(KdebugPeek *req);
#endif
