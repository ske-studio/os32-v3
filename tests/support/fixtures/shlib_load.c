/* One in-memory file and every other frame. No privileged IRQ operations. */
#include "fail.h"
#define IO_H
static int _irq_enabled(void) { return 0; }
static unsigned irq_save(void) { return 0; }
static void irq_restore(unsigned flags) {}
static void _idle(void) { FAIL("unexpected wait"); }
#include "sys/kern/mm/shlib.c"

static u8 frames[MEM_SHLIB_SIZE / PAGE_SIZE][2 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static u32 used;
static const u8 *cursor, *limit;

void idle_work_run(void) { FAIL("unexpected waiter"); }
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
int vfs_open(const char *path, int mode) { return 1; }
void vfs_close(int fd) {}
int vfs_read_fd(int fd, void *dst, u32 n)
{
    if (n > (u32)(limit - cursor)) return -1;
    kmemcpy(dst, cursor, n);
    cursor += n;
    return n;
}
u32 pgalloc_alloc_phys(u32 owner, int n)
{
    FAIL_IF(n != 1 || used >= MEM_SHLIB_SIZE / PAGE_SIZE, "frame request");
    return V2P(frames[used++]);
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n) { return 0; }

u32 load_original(const u8 *file, const u8 *end, int snd, u8 *dst)
{
    struct shlib_image *image = snd ? &sound : &gui;
    image->loaded = 0;
    cursor = file;
    limit = end;
    used = 0;
    FAIL_IF(snd ? shlib_sound_acquire(0, 0) : shlib_init(), "shlib load");
    for (u32 i = 0; i < used; i++)
        kmemcpy(dst + i * PAGE_SIZE, P2V(image->pages[i]), PAGE_SIZE);
    return used * PAGE_SIZE;
}
