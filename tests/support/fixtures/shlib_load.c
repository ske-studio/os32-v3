/* In-memory files and non-contiguous physical frames. */
#include "fail.h"
#include "sys/kern/mm/shlib.c"

enum { FRAME_COUNT = 256 };
static u8 frames[FRAME_COUNT][2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static u32 owners[FRAME_COUNT], used, opened, attempt, fail_at;
static u32 heap[3][FRAME_COUNT + 32], busy[3];
static const u8 *cursor, *limit;

int serial_gate_active(void) { return 1; }
void serial_puts_polled(const char *s) {}
void *kmalloc(u32 size)
{
    if (++attempt == fail_at) return 0;
    for (u32 i = 0; i < 3; i++) {
        if (busy[i]) continue;
        FAIL_IF(size > sizeof(heap[i]), "heap request");
        busy[i] = 1;
        return heap[i];
    }
    FAIL("heap exhausted");
}
void kfree(void *p)
{
    for (u32 i = 0; i < 3; i++)
        if (heap[i] == p && busy[i]) { busy[i] = 0; return; }
    FAIL("invalid free");
}
#ifdef __PPC__
void arch_exec_publish(void *dst, u32 bytes) {}
#endif
void *kmemset(void *dst, int value, u32 n)
{
    for (u32 i = 0; i < n; i++) ((u8 *)dst)[i] = value;
    return dst;
}
void *kmemcpy(void *dst, const void *src, u32 n)
{
    for (u32 i = 0; i < n; i++) ((u8 *)dst)[i] = ((const u8 *)src)[i];
    return dst;
}
int kstrncmp(const char *a, const char *b, u32 n)
{
    for (u32 i = 0; i < n; i++) {
        if (a[i] != b[i]) return a[i] - b[i];
        if (!a[i]) break;
    }
    return 0;
}
int kstrcmp(const char *a, const char *b) { return kstrncmp(a, b, 24); }
char *kstrncpy(char *dst, const char *src, u32 n)
{
    u32 i = 0;
    while (i + 1 < n && src[i]) { dst[i] = src[i]; i++; }
    dst[i] = 0;
    return dst;
}
char *kstrcat(char *dst, const char *src)
{
    char *p = dst;
    while (*p) p++;
    while ((*p++ = *src++)) {}
    return dst;
}
int vfs_open(const char *path, int mode) { return ++opened; }
void vfs_close(int fd) { FAIL_IF(fd != 1 || opened != 1, "fd"); opened--; }
int vfs_read_fd(int fd, void *dst, u32 n)
{
    if (n > (u32)(limit - cursor)) return -1;
    kmemcpy(dst, cursor, n);
    cursor += n;
    return n;
}
u32 pgalloc_alloc_phys(u32 owner, int n)
{
    if (++attempt == fail_at) return 0;
    FAIL_IF(n != 1 || !owner, "frame request");
    for (u32 i = 0; i < FRAME_COUNT; i++) {
        if (owners[i]) continue;
        owners[i] = owner;
        used++;
        return V2P(frames[i]);
    }
    FAIL("frame exhaustion");
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    u32 i = (pfn - V2P(frames) / PAGE_SIZE) / 2;
    FAIL_IF(i >= FRAME_COUNT || owners[i] != owner || n != 1, "frame free");
    owners[i] = 0;
    used--;
    return 1;
}

static int load(const u8 *file, const u8 *end, int snd, struct shlib **out)
{
    const char *why = 0;
    u32 version;
    kmemcpy(&version, file + OS32X_HDR_SIZE + 4, 4);
    cursor = file;
    limit = end;
    int rc = shlib_acquire(snd == 2 ? "libos32gui2" : snd ? "libos32snd" : "libos32gui", version, 0, out, &why);
    FAIL_IF(opened || (rc && !why), "load cleanup");
    return rc;
}

u32 load_original(const u8 *file, const u8 *end, int snd, u8 *dst)
{
    struct shlib *lib;
    FAIL_IF(load(file, end, snd, &lib), "shlib load");
    u32 base = lib->base;
    for (u32 i = 0; i < lib->text_pages + lib->data_pages; i++)
        kmemcpy(dst + i * PAGE_SIZE, P2V(lib->pages[i]), PAGE_SIZE);
    shlib_release_unused();
    return base;
}
