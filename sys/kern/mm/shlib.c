/* T2c: noncontiguous shlib originals; only private AS aliases are USER. */
#include "shlib.h"
#include "arch_exec_cache.h"
#include "config.h"
#include "endian_le.h"
#include "kmalloc.h"
#include "serial_diag.h"
#include "os32_gui_shared.h"
#include "memmap.h"
#include "kprintf.h"
#include "kstring.h"
#include "paging_app.h"
#include "pgalloc.h"
#include "vfs.h"
#include "os32_kapi_shared.h"
#include "os32x_hdr.h"
#include "os32_sndl_table.h"

static struct shlib *libraries;
static int reject;
static u32 reject_min_api;

static u32 shlib_bytes(const struct shlib *lib)
{
    return (lib->text_pages + lib->data_pages) * PAGE_SIZE;
}

static void release_image(struct shlib *lib, u32 count)
{
    while (count)
        pgalloc_free_n_owner(LEDGER_OWNER_SHLIB, lib->pages[--count] / PAGE_SIZE, 1);
    kfree(lib);
}

void shlib_release_unused(void)
{
    struct shlib **link = &libraries;
    while (*link) {
        struct shlib *lib = *link;
        if (lib->resident || lib->users) {
            link = &lib->next;
        } else {
            *link = lib->next;
            release_image(lib, lib->text_pages + lib->data_pages);
        }
    }
}

/* OSLK offsets are little-endian. Each points to the native high half
 * of an address, whose bytes can live in separate physical frames. */
static int relocate_image(const struct shlib *image, int fd, u32 text_size)
{
    u8 buf[512];
    if (vfs_read_fd(fd, buf, 12) != 12 || kstrncmp((const char *)buf, "OSLK", 4)) return -1;
    u32 remaining = le32_rd(buf + 8);
    /* Only resident originals outlive every importer. The linker puts
     * aligned import records at the beginning of private data. */
    for (u32 n = le32_rd(buf + 4); n; n--) {
        if (vfs_read_fd(fd, buf, 32) != 32) return -1;
        const struct shlib *dep = libraries;
        while (dep && kstrncmp(dep->name, (const char *)buf, 24)) dep = dep->next;
        u32 off = le32_rd(buf + 28);
        if (!dep || !dep->resident || dep->version != le32_rd(buf + 24) ||
            (off & 3) || off > text_size - 4) return -1;
        u8 *page = P2V(image->pages[off / PAGE_SIZE]);
        *(u32 *)(page + off % PAGE_SIZE) = dep->base;
    }
    while (remaining) {
        u32 count = sizeof(buf) / sizeof(u32);
        if (count > remaining) count = remaining;
        int bytes = count * sizeof(u32);
        if (vfs_read_fd(fd, buf, bytes) != bytes) return -1;
        for (u32 i = 0; i < count; i++) {
            u32 off = le32_rd(buf + i * sizeof(u32));
            if (off > text_size - 2) return -1;
            u8 *a = (u8 *)P2V(image->pages[off / PAGE_SIZE]) + off % PAGE_SIZE;
            off++;
            u8 *b = (u8 *)P2V(image->pages[off / PAGE_SIZE]) + off % PAGE_SIZE;
            u16 word;
            u8 *parts = (u8 *)&word;
            parts[0] = *a;
            parts[1] = *b;
            word += image->base >> 16;
            *a = parts[0];
            *b = parts[1];
        }
        remaining -= count;
    }
    return 0;
}

static int acquire(const char *name, u32 version, int (*cancelled)(void),
                   struct shlib **lib, const char **why, int resident)
{
    OS32Header oh;
    u8 wire[OS32X_HDR_SIZE];
    OS32ShlibHeader *sh;
    u32 pages, i, size, allocated = 0;
    int fd, error = EXEC_ERR_INVALID;
    struct shlib *image = 0;
    struct shlib **link = &libraries;
    char path[sizeof(SYS_SHLIB_DIR ".shlib") + 24] = SYS_SHLIB_DIR;
    const u32 floor = MEM_EXEC_HEAP_BASE + MEM_EXEC_HEAP_MIN + PAGE_SIZE + MEM_APP_STACK_MIN;
    const u32 capacity = MEM_APP_STACK_TOP - floor;

    if (cancelled && cancelled()) {
        *why = "cancelled";
        return EXEC_ERR_GENERAL;
    }
    for (struct shlib *cur = libraries; cur; cur = cur->next) {
        if (kstrcmp(cur->name, name)) continue;
        if (cur->version != version) {
            *why = "version mismatch";
            return EXEC_ERR_INVALID;
        }
        *lib = cur;
        return 0;
    }
    kstrcat(path, name);
    kstrcat(path, ".shlib");
    fd = vfs_open(path, 0);
    if (fd < 0) {
        *why = "cannot open";
        return EXEC_ERR_INVALID;
    }
    *why = "invalid library";
    if (vfs_read_fd(fd, wire, sizeof(wire)) != sizeof(wire)) goto fail;
    if (os32x_decode(&oh, wire, sizeof(wire)) != OS32X_LAYOUT_OK) goto fail;
    int layout = os32x_layout_check(&oh, sizeof(oh), KAPI_DATA_FIELDS_OFF);
    if (layout == OS32X_LAYOUT_MIN_API) {
        if (resident) reject = SHLIB_REJECT_MIN_API;
        if (resident) reject_min_api = oh.min_api_ver;
        goto fail;
    }
    if (layout != OS32X_LAYOUT_OK) {
        if (resident) reject = SHLIB_REJECT_LAYOUT;
        goto fail;
    }
    u32 flags = oh.flags & ~OS32X_FLAG_PPC32;
    if (flags != OS32X_FLAG_SHLIB || oh.load_addr != 0 ||
        oh.entry_offset != 0 || oh.text_size < PAGE_SIZE ||
        !oh.code_size || (oh.code_size & (PAGE_SIZE - 1)) || oh.code_size > oh.text_size)
        goto fail;
    if (oh.text_size > capacity || oh.bss_size > capacity - oh.text_size) goto nomem;
    size = PAGE_ALIGN_UP(oh.text_size + oh.bss_size);
    pages = size / PAGE_SIZE;
    u32 top = MEM_APP_STACK_TOP, base;
    for (;;) {
        base = (top - size) & ~0xffffU;
        if (base < floor) goto nomem;
        if (!*link || base >= (*link)->base + shlib_bytes(*link)) break;
        top = (*link)->base;
        link = &(*link)->next;
    }
    image = kmalloc(sizeof(*image) + pages * sizeof(u32));
    if (!image) goto nomem;
    image->base = base;
    image->version = version;
    image->users = 0;
    image->resident = resident;
    kstrncpy(image->name, name, sizeof(image->name));
    for (i = 0; i < pages; i++) {
        u32 n = 0;
        if (cancelled && cancelled()) goto stop;
        image->pages[i] = pgalloc_alloc_phys(LEDGER_OWNER_SHLIB, 1);
        if (!image->pages[i]) goto nomem;
        allocated++;
        kmemset(P2V(image->pages[i]), 0, PAGE_SIZE);
        if (i * PAGE_SIZE < oh.text_size) {
            n = oh.text_size - i * PAGE_SIZE;
            if (n > PAGE_SIZE) n = PAGE_SIZE;
        }
        if (n && vfs_read_fd(fd, P2V(image->pages[i]), n) != (int)n) goto fail;
    }
    if (relocate_image(image, fd, oh.text_size)) goto fail;
    sh = P2V(image->pages[0]);
    if (sh->version != version) {
        *why = "version mismatch";
        goto fail;
    }
    if ((!kstrcmp(name, "libos32snd") && sh->nfunc < SNDL_V1_MIN_ENTRIES) ||
        sh->magic != OS32_SHLIB_MAGIC || sh->_rsvd[0] != oh.shlib_protocol ||
        sh->nfunc > OS32_SHLIB_MAX_FUNC || !sh->text_pages ||
        sh->text_pages > pages || oh.code_size != sh->text_pages * PAGE_SIZE ||
        sh->data_vaddr != image->base + sh->text_pages * PAGE_SIZE ||
        sh->data_pages > pages - sh->text_pages ||
        sh->text_pages + sh->data_pages != pages) goto fail;
    for (i = 0; i < sh->nfunc; i++) {
        u32 entry = ((u32 *)sh)[OS32_SHLIB_ENTRY_OFF / sizeof(u32) + i];
        if (entry < image->base + PAGE_SIZE ||
            entry >= image->base + sh->text_pages * PAGE_SIZE) goto fail;
    }
    if (cancelled && cancelled()) goto stop;
    for (i = 1; i < sh->text_pages; i++)
        arch_exec_publish(P2V(image->pages[i]), PAGE_SIZE);
    image->text_pages = sh->text_pages;
    image->data_pages = sh->data_pages;
    vfs_close(fd);
    image->next = *link;
    *link = image;
    *lib = image;
    if (!serial_gate_active()) {
        serial_puts_polled("[shlib] ");
        serial_puts_polled(name);
        serial_puts_polled(" ");
        serial_diag_hex(base, 8);
        serial_puts_polled("\r\n");
    }
    return 0;
stop:
    *why = "cancelled";
    error = EXEC_ERR_GENERAL;
    goto fail;
nomem:
    *why = "out of memory";
    error = EXEC_ERR_NOMEM;
fail:
    vfs_close(fd);
    if (image) release_image(image, allocated);
    return error;
}

int shlib_init(void)
{
    struct shlib *lib;
    const char *why;
    return acquire("libos32gui", GUI_PROTO_VERSION, 0, &lib, &why, 1) ? -1 : 0;
}

int shlib_reject_reason(void) { return reject; }
u32 shlib_reject_min_api(void) { return reject_min_api; }

int shlib_acquire(const char *name, u32 version, int (*cancelled)(void),
                  struct shlib **lib, const char **why)
{
    return acquire(name, version, cancelled, lib, why, 0);
}

int shlib_read_page(u32 va, u32 frame)
{
    for (struct shlib *lib = libraries; lib; lib = lib->next) {
        if (va < lib->base) continue;
        u32 page = (va - lib->base) / PAGE_SIZE;
        return page < lib->text_pages && lib->pages[page] == frame &&
               pgalloc_page_owned(frame / PAGE_SIZE, LEDGER_OWNER_SHLIB);
    }
    return 0;
}

int shlib_attach(struct addrspace *as, struct shlib *image)
{
    u32 i, phys;
    if (!as || paging_current_cr3() != paging_kernel_pd_phys()) return -1;
    for (i = 0; i < image->text_pages; i++) {
        if (paging_addrspace_map_user(as, image->base + i * PAGE_SIZE,
                                     image->pages[i], PAGE_RO | PTE_USER)) return -1;
        if (!i) image->users++;
    }
    for (i = 0; i < image->data_pages; i++) {
        phys = pgalloc_alloc_phys(as->owner, 1);
        if (!phys) return -1;
        kmemcpy(P2V(phys), P2V(image->pages[image->text_pages + i]), PAGE_SIZE);
        if (paging_addrspace_map_user(as, image->base + (image->text_pages + i) * PAGE_SIZE,
                                     phys, PAGE_RW | PTE_USER)) {
            pgalloc_free_n_owner(as->owner, phys / PAGE_SIZE, 1);
            return -1;
        }
    }
    return 0;
}

void shlib_addrspace_detach(struct addrspace *as)
{
    u32 frame;
    if (!as || paging_current_cr3() != paging_kernel_pd_phys()) return;
    for (struct shlib *lib = libraries; lib; lib = lib->next) {
        if (as_va_to_pa_read(as->pd_phys, lib->base, &frame) || frame != lib->pages[0])
            continue;
        for (u32 i = 0; i < lib->text_pages; i++) {
            u32 va = lib->base + i * PAGE_SIZE;
            if (!as_va_to_pa_read(as->pd_phys, va, &frame))
                paging_addrspace_map_user(as, va, 0, 0);
        }
        paging_addrspace_free_user_range(as, lib->base + lib->text_pages * PAGE_SIZE,
                                         lib->base + shlib_bytes(lib));
        lib->users--;
    }
}
