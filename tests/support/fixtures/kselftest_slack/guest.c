/* Exercise the kdebug entry with a bounded page ledger and a marker stat. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>

typedef uint32_t u32;
typedef uint8_t u8;
typedef struct { u32 st_mode, st_size; } OS32_Stat;
enum { PAGE_SIZE = 4096, KERNEL_LOAD_ADDR = 0x100000,
       MEM_FIXED_PAGING_GUARD_BASE = 0x3e0000, LEDGER_KIND_AS = 1,
       LEDGER_MAX_OWNERS = 8, LEDGER_BOTTOM_UP = 1, KLOG_ATTR = 0,
       OS_S_IFREG = 0100000, OS_S_IFMT = 0170000, VFS_OK = 0, VFS_ERR_NOTFOUND = -2 };
#define kprintf(attr, ...) printf(__VA_ARGS__)
static const u32 end = MEM_FIXED_PAGING_GUARD_BASE / PAGE_SIZE;
static u32 first, owners[MEM_FIXED_PAGING_GUARD_BASE / PAGE_SIZE];
static int marker, live, stats, allocations, passes, ksel_fail;

static void check(int ok, const char *msg)
{
    if (ok) passes++;
    else { ksel_fail++; printf("FAIL %s\n", msg); }
}

static int vfs_stat(const char *path, OS32_Stat *st)
{
    stats++;
    if (strcmp(path, "/etc/kdebug-weekly")) abort();
    st->st_mode = marker == 2 ? 0040000 : OS_S_IFREG;
    st->st_size = marker == 3;
    return marker == 0 ? VFS_ERR_NOTFOUND : marker == 4 ? -1 : VFS_OK;
}

static u32 memory_boot_slack_first(void) { return first; }
static u32 pgalloc_free_pages(void)
{
    u32 free = 0;
    for (u32 p = first; p < end; p++) free += owners[p] == 0;
    return free;
}
static int ledger_owner_new(int kind, int parent, const char *name, u32 *owner)
{
    if (live || kind != LEDGER_KIND_AS || parent || strcmp(name, "slack")) abort();
    *owner = 3;
    return live = 1;
}
static int pgalloc_page_owned(u32 p, u32 o) { return owners[p] == o; }
static int pgalloc_alloc_n_owner(u32 o, int n, u32 lo, u32 hi, int dir, u32 *pfn)
{
    if (o != 3 || !live || n != 1 || dir != LEDGER_BOTTOM_UP || hi > end) abort();
    allocations++;
    for (u32 p = lo; p < hi; p++) {
        if (owners[p]) continue;
        owners[p] = o;
        *pfn = p;
        return 1;
    }
    return 0;
}
static int pgalloc_free_n_owner(u32 o, u32 p, int n)
{
    if (!live || n != 1 || owners[p] != o) abort();
    owners[p] = 0;
    return 1;
}
static u32 ledger_owner_pages(u32 o)
{
    u32 pages = 0;
    for (u32 p = first; p < end; p++) pages += owners[p] == o;
    return pages;
}
static int ledger_owner_retire(u32 o)
{
    if (!live || ledger_owner_pages(o)) return 0;
    live = 0;
    return 1;
}

#include "sys/kern/kdebug/kselftest/slack_cycle.inc"

int main(int argc, char **argv)
{
    if (argc != 4) return 2;
    marker = atoi(argv[1]);
    first = end - atoi(argv[2]);
    if (first < end) owners[first + atoi(argv[3])] = 2;
    u32 before = pgalloc_free_pages();
    test_slack();
    if (pgalloc_free_pages() != before || live || stats != 1 ||
        (first < end && owners[first + atoi(argv[3])] != 2)) return 2;
    printf("passes=%d fail=%d allocations=%d\n", passes, ksel_fail, allocations);
    return 0;
}
