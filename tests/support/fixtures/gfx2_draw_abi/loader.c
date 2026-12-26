#include "../fail.h"
#include "config.h"
#include "kstring.h"
#include "shlib.h"
#include "os32x_hdr.h"
#include "paging_app.h"
#include "vfs.h"
#include "sys/kern/mm/shlib.c"

extern const u8 child_begin[], child_end[], original_begin[], original_end[];
static u8 frames[32][PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static unsigned used, mapped, unmapped;

u32 pgalloc_alloc_phys(u32 owner, int n)
{
    return n == 1 && used < 32 ? (u32)frames[used++] : 0;
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { return 0; }
u32 paging_current_cr3(void) { return 1; }
u32 paging_kernel_pd_phys(void) { return 1; }
int serial_gate_active(void) { return 1; }
void serial_puts_polled(const char *s) {}
static u32 backing[32];
static unsigned private_pages;
int as_va_to_pa_read(u32 pd, u32 va, u32 *pa)
{
    *pa = backing[(va - libraries->base) / PAGE_SIZE];
    return *pa ? 0 : -1;
}
/* Substitute host pages for the MMU. The product loader selects the
 * originals, copies private data, and requests each map and release. */
static int host_map(u32 va, u32 bytes)
{
    u32 args[6] = {va, bytes, 7, 0x32, (u32)-1, 0};
    u32 result;
    __asm__ volatile("int $0x80" : "=a"(result) : "a"(90), "b"(args) : "memory");
    return result == va ? 0 : -1;
}
static int host_unmap(u32 va, u32 bytes)
{
    int result;
    __asm__ volatile("int $0x80" : "=a"(result) : "a"(91), "b"(va), "c"(bytes) : "memory");
    return result;
}
int paging_addrspace_map_user(struct addrspace *as, u32 va, u32 phys, u32 flags)
{
    backing[(va - libraries->base) / PAGE_SIZE] = phys;
    if (flags & PTE_RW) private_pages++;
    if (!phys) {
        unmapped++;
        return host_unmap(va, PAGE_SIZE);
    }
    if (host_map(va, PAGE_SIZE)) return -1;
    kmemcpy((void *)va, (void *)phys, PAGE_SIZE);
    mapped++;
    return 0;
}
u32 paging_addrspace_free_user_range(struct addrspace *as, u32 begin, u32 end)
{
    for (u32 va = begin; va < end; va += PAGE_SIZE) {
        backing[(va - libraries->base) / PAGE_SIZE] = 0;
        private_pages--;
    }
    if (end > begin && !host_unmap(begin, end - begin)) unmapped += (end - begin) / PAGE_SIZE;
    return (end - begin) / PAGE_SIZE;
}

#define exec_shlib_attach shlib_attach
#include "image_reject.inc"

static char events[4];
static unsigned count, exits;
static int record_event(u8 ch)
{
    if (count >= sizeof(events)) __builtin_trap();
    events[count++] = ch;
    return 0;
}
static void record_exit(int rc)
{
    if (rc) __builtin_trap();
    exits++;
}

int probe_shlib(void)
{
    static struct addrspace as = {.owner = 1, .app_pt_phys = {1}};
    static KernelAPI api = {
        .version = KAPI_VERSION, .serial_putchar = record_event, .sys_exit = record_exit
    };
    OS32Header child;
    if (vfs_mkdir("/sys") || vfs_mkdir("/sys/lib")) return 41;
    if (os32x_decode(&child, child_begin, child_end - child_begin) ||
        os32x_layout_check(&child, sizeof(child), KAPI_DATA_FIELDS_OFF) ||
        child.flags != OS32X_FLAG_RING3 || child.shlib_protocol != OS32_SHLIB_PROTOCOL) return 42;
    OS32Header old = child;
    old.kapi_abi_generation--;
    FAIL_IF(os32x_layout_check(&old, sizeof(old), KAPI_DATA_FIELDS_OFF) != OS32X_LAYOUT_ABI,
            "KAPI generation accepted");
    old.kapi_data_off ^= 4;
    FAIL_IF(os32x_layout_check(&old, sizeof(old), KAPI_DATA_FIELDS_OFF) != OS32X_LAYOUT_ABI,
            "KAPI generation priority");
    old.flags = OS32X_FLAG_SHLIB;
    FAIL_IF(os32x_layout_check(&old, sizeof(old), KAPI_DATA_FIELDS_OFF) != OS32X_LAYOUT_ABI,
            "shared library generation priority");
    const u8 *table = child_begin + OS32X_HDR_SIZE + child.text_size;
    if (memcmp(table, "OSLK", 4) || le32_rd(table + 4) != 1 || le32_rd(table + 8)) return 42;
    const char *name = (const char *)table + 12;
    u32 version = le32_rd(table + 36);
    struct exec_import item;
    struct exec_imports im = {.count = 1, .items = &item};
    const char *why;
    if (!shlib_acquire(name, version, 0, &item.lib, &why) || count) return 43;
    if (vfs_write(SYS_SHLIB_GUI, original_begin, original_end - original_begin) < 0) return 44;
    int fd = vfs_open(SYS_SHLIB_GUI, 0);
    if (fd < 0) return 45;
    vfs_close(fd);
    if (shlib_acquire(name, version, 0, &item.lib, &why) ||
        exec_image_reject_reason(&child, 0, MEM_EXEC_LOAD_ADDR, MEM_EXEC_HEAP_BASE - MEM_EXEC_LOAD_ADDR)) return 46;
    /* Three distinct PTs for image, heap and stack. The GUI shares the
     * stack PT. Moving the stack to the next PDE adds only one table. */
    u32 common = 2 + MEM_EXEC_HEAP_MIN / PAGE_SIZE + MEM_APP_STACK_MIN / PAGE_SIZE;
    u32 end = MEM_EXEC_LOAD_ADDR + 2 * PAGE_SIZE;
    u32 budget = common + 2 + 3 + item.lib->data_pages;
    FAIL_IF(exec_ring3_pages(MEM_EXEC_LOAD_ADDR, end, MEM_EXEC_HEAP_MIN,
                             item.lib->base, MEM_APP_STACK_MIN, &im) != budget, "shared PT budget");
    FAIL_IF(exec_ring3_pages(MEM_EXEC_LOAD_ADDR, end, MEM_EXEC_HEAP_MIN,
                             MEM_APP_STACK_TOP - MEM_APP_BAND_PDE_SIZE,
                             MEM_APP_STACK_MIN, &im) != budget + 1, "separate PT budget");
    if (exec_attach_libraries(&as, &im) || !mapped ||
        host_map(child.load_addr, PAGE_ALIGN_UP(child.text_size + child.bss_size))) return 47;
    kmemcpy((void *)child.load_addr, child_begin + OS32X_HDR_SIZE, child.text_size);
    *(u32 *)(child.load_addr + le32_rd(table + 40)) = item.lib->base;
    ExecEntry entry = (void *)(child.load_addr + child.entry_offset);
    entry(0, 0, &api);
    if (exits != 1 || count != 3 || memcmp(events, "EIP", 3)) return 48;
    shlib_addrspace_detach(&as);
    if (unmapped != mapped) return 49;
    shlib_release_unused();
    return libraries || private_pages ? 51 : 0;
}
