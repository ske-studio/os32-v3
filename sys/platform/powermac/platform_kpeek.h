#ifndef PLATFORM_KPEEK_H
#define PLATFORM_KPEEK_H
#include "sys/kern/kdebug/kpeek.h"
#include "diag_slots.h"

#define paging_is_present(page) kdebug_import_slots.present(page)
#define paging_pte_flags(page) kdebug_import_slots.flags(page)
#define PLATFORM_KPEEK_LAN 0

static inline int platform_kpeek_denied(u32 page)
{
    (void)page;
    return 0;
}

static inline u32 kpeek_lan_send(const KdebugPeek *req)
{
    (void)req;
    return KDEBUG_PEEK_LAN;
}

static inline u32 kpeek_lan_probe(KdebugPeek *req)
{
    req->fail_addr = 0;
    return KDEBUG_PEEK_LAN;
}

static inline u32 kpeek_mmio(KdebugPeek *req)
{
    struct hw_req read = { .action = HW_READ, .space = HW_PHYS, .width = req->width };
    if (kdebug_import_slots.phys_check(req->addr, req->width, req->len) != HW_OK) {
        req->fail_addr = req->addr;
        return KDEBUG_PEEK_DENY;
    }
    for (u32 i = 0; i < req->len; i += req->width) {
        read.addr = req->addr + i;
        if (kdebug_import_slots.phys(&read) != HW_OK) {
            req->fail_addr = read.addr;
            return KDEBUG_PEEK_WINDOW;
        }
        for (u32 j = 0; j < req->width; ++j)
            req->data[i + j] = (u8)(read.value >> (8 * j));
    }
    return KDEBUG_PEEK_OK;
}
#endif
