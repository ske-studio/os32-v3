/* docs/design/kdebug/README.md「peek の読み出し」。模型で未写像の次頁も
 * ホストでは読めるので、判定を抜く変異は例外に頼らず検出できる。 */
#include "sys/kern/kdebug/kpeek.h"
#include "sys/kern/mm/paging.h"
#include "tests/support/fixtures/fail.h"

static u8 pages[2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static KdebugPeek req;
static u32 missing, flags;

int paging_is_present(u32 page) { return page != missing; }
u32 paging_pte_flags(u32 page) { return flags; }

static u32 read_status(u32 addr, u32 width, u32 len)
{
    req.addr = addr;
    req.width = width;
    req.len = len;
    FAIL_IF(kpeek_call(KDEBUG_OP_PEEK, &req, sizeof(req)), "call");
    return req.status;
}

int probe(void)
{
    u32 addr = (u32)pages + PAGE_SIZE - 4;
    pages[PAGE_SIZE - 4] = 0x12;
    pages[PAGE_SIZE + 3] = 0x34;
    for (u32 w = 1; w <= 4; w *= 2) {
        req.data[0] = 0;
        FAIL_IF(read_status(addr, w, 8) || req.data[0] != 0x12 || req.data[7] != 0x34, "width");
    }
    FAIL_IF(read_status(addr, 3, 6) != KDEBUG_PEEK_WIDTH, "bad_width");
    FAIL_IF(read_status(addr, 1, 0) != KDEBUG_PEEK_ARG ||
            read_status(addr, 1, 1025) != KDEBUG_PEEK_ARG ||
            read_status(addr, 2, 3) != KDEBUG_PEEK_ARG ||
            read_status(addr + 1, 4, 4) != KDEBUG_PEEK_ARG, "length_alignment");
    FAIL_IF(read_status(0xfffffffcU, 4, 8) != KDEBUG_PEEK_ARG, "overflow");
    missing = addr + 4;
    req.data[0] = 0;
    FAIL_IF(read_status(addr, 4, 8) != KDEBUG_PEEK_NOMAP ||
            req.fail_addr != missing || req.data[0], "missing_page");
    FAIL_IF(read_status(0x9ffff, 1, 2) != KDEBUG_PEEK_DENY ||
            req.fail_addr != 0xa0000, "reserved");
    flags = PTE_PCD;
    FAIL_IF(read_status(addr, 4, 4) != KDEBUG_PEEK_DENY, "pcd");
    flags = PTE_PWT;
    FAIL_IF(read_status(addr, 4, 4) != KDEBUG_PEEK_DENY, "pwt");
    return 0;
}
