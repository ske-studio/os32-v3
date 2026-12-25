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
static u32 backing[MEM_SHLIB_SIZE / PAGE_SIZE];
static unsigned private_pages;
int as_va_to_pa_read(u32 pd, u32 va, u32 *pa)
{
    *pa = backing[(va - MEM_SHLIB_BASE) / PAGE_SIZE];
    return *pa ? 0 : -1;
}
void paging_addrspace_drop_empty_pt(struct addrspace *as, u32 va) {}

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
    backing[(va - MEM_SHLIB_BASE) / PAGE_SIZE] = phys;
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
        backing[(va - MEM_SHLIB_BASE) / PAGE_SIZE] = 0;
        private_pages--;
    }
    if (end > begin && !host_unmap(begin, end - begin)) unmapped += (end - begin) / PAGE_SIZE;
    return (end - begin) / PAGE_SIZE;
}

#define exec_shlib_addrspace_attach shlib_addrspace_attach
#define exec_sound_attach shlib_sound_attach
#define exec_shlib_data_pages shlib_data_pages
#define exec_sound_data_pages shlib_sound_data_pages
#define exec_shlib_loaded shlib_loaded
#include "image_reject.inc"

/* SNDL_LOAD_DESIGN §3. Use two private sound pages to distinguish
 * sound-only from the fixture GUI's single private page. */
static int check_dependencies(struct addrspace *as)
{
    static const struct { u32 protocol, flags, pages; } cases[] = {
        {0, 0, 0},
        {OS32_SHLIB_PROTOCOL, 0, 1},
        {OS32_SHLIB_PROTOCOL, OS32X_FLAG_SND, 2},
        {OS32_SHLIB_PROTOCOL, OS32X_FLAG_SND | OS32X_FLAG_WITH_GUI, 3},
    };
    sound.loaded = sound.text_pages = 1;
    sound.data_vaddr = sound.base + PAGE_SIZE;
    sound.data_pages = 2;
    for (unsigned i = 0; i < 3; i++) sound.pages[i] = pgalloc_alloc_phys(0, 1);
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        OS32Header h = {.flags = OS32X_FLAG_RING3 | cases[i].flags,
                        .shlib_protocol = cases[i].protocol};
        if (exec_ring3_extra_pages(&h) != cases[i].pages ||
            exec_attach_libraries(as, &h) || private_pages != cases[i].pages) return 50;
        shlib_addrspace_detach(as);
        if (private_pages || mapped != unmapped) return 51;
    }
    return 0;
}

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
    if (vfs_open(SYS_SHLIB_GUI, 0) != VFS_ERR_NOTFOUND || shlib_init() == 0 ||
        !exec_image_reject_reason(&child, 0, MEM_EXEC_LOAD_ADDR, MEM_EXEC_HEAP_BASE - MEM_EXEC_LOAD_ADDR) || count) return 43;
    if (vfs_write(SYS_SHLIB_GUI, original_begin, original_end - original_begin) < 0) return 44;
    int fd = vfs_open(SYS_SHLIB_GUI, 0);
    if (fd < 0) return 45;
    vfs_close(fd);
    if (shlib_init() || !shlib_loaded() ||
        exec_image_reject_reason(&child, 0, MEM_EXEC_LOAD_ADDR, MEM_EXEC_HEAP_BASE - MEM_EXEC_LOAD_ADDR)) return 46;
    if (shlib_addrspace_attach(&as) || !mapped ||
        host_map(child.load_addr, PAGE_ALIGN_UP(child.text_size + child.bss_size))) return 47;
    kmemcpy((void *)child.load_addr, child_begin + OS32X_HDR_SIZE, child.text_size);
    ExecEntry entry = (void *)(child.load_addr + child.entry_offset);
    entry(0, 0, &api);
    if (exits != 1 || count != 3 || memcmp(events, "EIP", 3)) return 48;
    shlib_addrspace_detach(&as);
    if (unmapped != mapped) return 49;
    return check_dependencies(&as);
}
