#include "exec.h"
#include "dev.h"
#include "kapi_strings.h"
#include "os32_kapi_slots.h"
#include "../fail.h"
#include "appslot.h"
#include "exec_arch.h"
#include "kapi_call.h"
#include "paging.h"
#include "pgalloc.h"
#include "redir_access.h"
#include "os32_kapi_shared.h"
#include "../fm_control/check.h"

extern volatile int ring3_in_syscall;
extern int kapi_sys_time_now(u32 *lo, u32 *hi);
unsigned input_test_irq;
u32 __kernel_resident_end;
struct ledger_surface ledger_surfaces[LEDGER_MAX_SURFACES];

static u32 pd[PDE_COUNT] __attribute__((aligned(PAGE_SIZE)));
static u32 pt[PTE_COUNT] __attribute__((aligned(PAGE_SIZE)));
static u32 foreign[PAGE_SIZE / sizeof(u32)] __attribute__((aligned(PAGE_SIZE)));
/* User-mode QEMU cannot install our synthetic CR3. Place the writable
 * fixture pages at their test VAs for the wrapper's direct stores. */
static u32 user[3][PAGE_SIZE / sizeof(u32)]
    __attribute__((section(".user_pages"), aligned(PAGE_SIZE)));
static struct addrspace as;
static AppSlot slot;
static u32 root;
static unsigned killed;

int appslot_cur(void) { return 2; }
int res_owner_get(void) { return 2; }
AppSlot *appslot_get(int id) { return id == 2 ? &slot : 0; }
u32 paging_current_cr3(void) { return root; }
u32 paging_kernel_pd_phys(void) { return V2P(pd); }
int paging_is_present(u32 va) { return va == V2P(pd) || va == V2P(pt); }
u32 paging_registered_pt(u32 va) { return 0; }
int paging_boot_user_page(u32 frame) { return 0; }
int ledger_surface_validate(const struct ledger_surface *sf) { return 0; }
int shlib_read_page(u32 va, u32 frame) { return 0; }

int pgalloc_page_owned(u32 pfn, u32 owner)
{
    return owner == 2 && (pfn == V2P(pd) / PAGE_SIZE || pfn == V2P(pt) / PAGE_SIZE ||
                         (pfn >= V2P(user) / PAGE_SIZE && pfn < V2P(user) / PAGE_SIZE + 3));
}

int sys_time_now(u32 *lo, u32 *hi)
{
    *lo = 123;
    *hi = 456;
    return 0;
}

void __wrap_ring3_fault_kill(void) { killed++; }

u32 kapi_invoke(void *target, const void *args, u32 bytes) { FAIL("unexpected_invoke"); }
static char path[4096];
void *kmalloc(u32 size) { return size <= sizeof(path) ? path : 0; }
void kfree(void *ptr) { }

static int probe(Device *disk, u32 *generation)
{
    FAIL_IF(input_test_irq, "probe_irq");
    disk->sect_size = 512;
    *generation = 1;
    return 0;
}

static void device_info(void)
{
    Device disk = {.name = "ud0", .type = DEV_BLOCK, .total_sects = 123, .media_check = probe};
    OS32_DevInfo info = {.type = 99};
    dev_init();
    FAIL_IF(dev_register(&disk) || dev_api_info(0, &info, 4) ||
            info.size != 4 || info.type != 99, "dev_info_prefix");
    FAIL_IF(dev_api_info(0, &info, 3) != OS32_ERR_INVAL ||
            dev_api_info(1, &info, sizeof(info)) != OS32_ERR_NOTFOUND ||
            info.size != 4 || info.type != 99, "dev_info_reject");
    FAIL_IF(dev_api_info(0, &info, sizeof(info)) || info.size != 52 ||
            info.type != DEV_BLOCK || info.sect_size || info.total_sects_lo != 123 ||
            info.total_sects_hi || __builtin_memcmp(info.name, "ud0", 4), "dev_info_full");
    u32 generation;
    FAIL_IF(disk.sect_size || dev_media_check(&disk, &generation) ||
            dev_api_info(0, &info, sizeof(info)) || info.sect_size != 512, "format_probe");
    dev_unregister(&disk);
}

int main(void)
{
    const u32 rw = PAGE_RW | PTE_USER;
    const u32 ro = PAGE_RO | PTE_USER;
    u32 *lo = &user[0][0], *hi = &user[0][1];
    u32 *other = &user[1][0];
    u32 *tail = &user[0][PAGE_SIZE / sizeof(u32) - 1];
    u32 *cross = (u32 *)((u8 *)user[0] + PAGE_SIZE - 2);
    CallerAccessFrame saved;
    struct caller_access caller;
    u32 native[12] = {0};
    struct arch_syscall call = {.native = native};
    struct kapi_arg_source source;
    struct kapi_values values = {0};
    u32 staging[2] = {0, 0};

    check(V2P(user) == MEM_APP_BAND_BASE, "fixture user page placement");
    as.owner = 2;
    as.generation = 1;
    as.pd_phys = root = V2P(pd);
    as.app_pt_phys[0] = V2P(pt);
    pd[APP_BAND_PDE] = V2P(pt) | rw;
    pt[0] = V2P(user[0]) | rw;
    pt[1] = V2P(user[1]) | rw;
    pt[2] = V2P(user[2]) | rw;
    slot.as = &as;
    slot.cpl3 = 1;
    ring3_in_syscall = 1;
    check(caller_access_enter(&saved, CALLER_USER) &&
          caller_access_get_user(&caller), "fixture caller");

    user[0][2] = 17;
    user[0][3] = 19;
    native[11] = V2P(&user[0][1]);
    arch_kapi_source(&source, &call);
    check(arch_kapi_read_block(&source, 0, 2, &values) &&
          values.value[0] == 17 && values.value[1] == 19 && !input_test_irq,
          "single-page stack args");
    device_info();
    /* Last mapped byte is nonzero, with no accessible terminator. */
    u32 result;
    user[2][PAGE_SIZE / 4 - 1] = 0xffffffffu;
    user[0][2] = V2P(user[2]) + PAGE_SIZE - 1;
    user[0][3] = 0;
    FAIL_IF(kapi_strings_from_source(KAPI_SLOT_SYS_STAT64, 0, &source, 3, 3,
                                     &result) != -1, "stat64_path");
    FAIL_IF(kapi_strings_from_source(KAPI_SLOT_SYS_SET_MTIME, 0, &source, 2, 1,
                                     &result) != -1,
            "mtime_path");
    user[0][2] = 17;
    user[0][3] = 19;
    root = 0;
    check(!arch_kapi_read_block(&source, 0, 1, &values), "stale caller refused");
    root = as.pd_phys;

    check(kapi_sys_time_now(lo, hi) == 0 && *lo == 123 && *hi == 456 && !killed,
          "same-page time outputs");
    check(kapi_sys_time_now(cross, &user[1][1]) == 0 &&
          kapi_sys_time_now(&user[1][1], cross) == 0 &&
          kapi_sys_time_now(cross, lo) == 0 &&
          kapi_sys_time_now(lo, cross) == 0, "shared page at either end");
    check(kapi_sys_time_now(lo, other) == 0 && *lo == 123 && *other == 456,
          "separate pages");
    check(kapi_sys_time_now(lo, lo) == OS32_ERR_INVAL &&
          kapi_sys_time_now(lo, (u32 *)(uptr)U32_MAX) == OS32_ERR_INVAL &&
          kapi_sys_time_now(lo, 0) == OS32_ERR_INVAL, "invalid words refused");
    check(kapi_sys_time_now(lo, (u32 *)(uptr)PAGE_SIZE) == OS32_ERR_INVAL &&
          !killed && *lo == 123, "unmapped output refused before store");

    *lo = 37;
    pt[1] = V2P(user[1]) | ro;
    check(kapi_sys_time_now(lo, other) == OS32_ERR_INVAL && killed == 1 &&
          *lo == 37 && *other == 456, "read-only second output faults before store");
    check(kapi_sys_time_now(lo, cross) == OS32_ERR_INVAL && killed == 2,
          "shared page cannot hide read-only tail");
    check(kapi_sys_time_now(other, cross) == OS32_ERR_INVAL && killed == 2,
          "overlap rejected before permissions");

    pt[0] = V2P(user[0]) | ro;
    pt[1] = 0;
    check(kapi_sys_time_now(lo, other) == OS32_ERR_INVAL && killed == 2 &&
          *lo == 37, "unreadable second output takes precedence");
    pt[0] = V2P(user[0]) | rw;
    *tail = 41;
    check(!copy_caller_bytes(&caller, tail, staging, sizeof(staging)) &&
          staging[0] == 0 && staging[1] == 0 && !input_test_irq,
          "failed spanning read leaves staging unchanged");
    check(!copy_to_caller(&caller, tail, staging, sizeof(staging)) &&
          *tail == 41, "failed spanning write leaves output unchanged");
    pt[1] = V2P(user[1]) | rw;
    check(copy_caller_bytes(&caller, tail, staging, sizeof(staging)) &&
          staging[0] == 41 && staging[1] == 456, "valid spanning read");

    pt[1] = V2P(foreign) | rw;
    check(kapi_sys_time_now(lo, other) == OS32_ERR_INVAL && killed == 2 && *lo == 37,
          "foreign payload refused");
    pt[1] = V2P(pt) | rw;
    check(kapi_sys_time_now(lo, other) == OS32_ERR_INVAL && killed == 2 && *lo == 37,
          "table payload refused");
    caller_access_leave(&saved);
    return 0;
}
