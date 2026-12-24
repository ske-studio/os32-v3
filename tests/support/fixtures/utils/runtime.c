// Minimal Linux user-mode ABI for running the newlib command sources under qemu.
#include <errno.h>
#include <stdlib.h>
#ifdef LARGE_COMMAND
#include "large.inc"
#endif
#include <fcntl.h>
#include <string.h>
int os32_crt_open_flags __attribute__((weak));
#include <sys/stat.h>

#ifndef LARGE_COMMAND
extern int main(int, char **);
void run(int argc, char **argv) { exit(main(argc, argv)); }
#endif

#ifdef __PPC__
__asm__(".text\n.globl _start\n_start:\n lwz 3,0(1)\n addi 4,1,4\n stwu 1,-32(1)\n bl run");
static int call(int nr, int a, int b, int c)
{
    register int r0 asm("r0") = nr;
    register int r3 asm("r3") = a;
    register int r4 asm("r4") = b;
    register int r5 asm("r5") = c;
    asm volatile("sc\n bns 1f\n neg 3,3\n1:" : "+r"(r3)
                 : "r"(r0), "r"(r4), "r"(r5) : "memory", "cc");
    return r3;
}
#else
__asm__(".text\n.globl _start\n_start:\n mov %esp,%eax\n sub $8,%esp\n lea 4(%eax),%edx\n push %edx\n push (%eax)\n call run");
static int call(int nr, int a, int b, int c)
{
    asm volatile("int $0x80" : "+a"(nr) : "b"(a), "c"(b), "d"(c) : "memory");
    return nr;
}
#endif

void _exit(int status) { call(1, status, 0, 0); for (;;) {} }
int _read(int fd, void *p, int n) { return call(3, fd, (int)p, n); }
int _write(int fd, void *p, int n)
{
    int written = call(4, fd, (int)p, n);
    return written == -28 ? 0 : written; // OS32 reports a full target as 0.
}
int _open(const char *path, int flags, ...)
{
    if (!strcmp(path, "overflow") && !os32_crt_open_flags) {
        errno = EOVERFLOW;
        return -1;
    }
    int mode = flags & 3;
    if (flags & O_CREAT) mode |= 64;
    if (flags & O_TRUNC) mode |= 512;
    return call(5, (int)path, mode, 0644);
}
int _close(int fd) { return call(6, fd, 0, 0); }
int _unlink(char *p) { return call(10, (int)p, 0, 0); }
int _lseek(int fd, int pos, int whence) { return call(19, fd, pos, whence); }
int _isatty(int fd) { return 0; }
int _fstat(int fd, struct stat *st)
{
    *st = (struct stat){ .st_mode = S_IFREG | 0644 };
    return 0;
}
int _kill(int pid, int sig) { _exit(128 + sig); }
int _getpid(void) { return 1; }

void *_sbrk(int n)
{
    static unsigned char heap[8388608] __attribute__((aligned(16)));
    static int used;
    if (n > (int)sizeof heap - used || n < -used) {
        errno = ENOMEM;
        return (void *)-1;
    }
    used += n;
    return heap + used - n;
}
extern __typeof__(_read) read __attribute__((alias("_read")));
extern __typeof__(_write) write __attribute__((alias("_write")));
extern __typeof__(_open) open __attribute__((alias("_open")));
extern __typeof__(_close) close __attribute__((alias("_close")));
extern __typeof__(_unlink) unlink __attribute__((alias("_unlink")));
extern __typeof__(_fstat) fstat __attribute__((alias("_fstat")));
extern __typeof__(_lseek) lseek __attribute__((alias("_lseek")));
extern __typeof__(_isatty) isatty __attribute__((alias("_isatty")));
extern __typeof__(_sbrk) sbrk __attribute__((alias("_sbrk")));
extern __typeof__(_kill) kill __attribute__((alias("_kill")));
extern __typeof__(_getpid) getpid __attribute__((alias("_getpid")));
