#include "host.h"

/* Linux i386 int 0x80 ABI, including old_mmap's argument block. */
static long syscall3(int number, long a, long b, long c)
{
    long result;
    __asm__ volatile("int $0x80" : "=a"(result)
                     : "0"(number), "b"(a), "c"(b), "d"(c) : "memory", "cc");
    return result;
}

void abort(void)
{
    syscall3(1, 125, 0, 0);
    __builtin_unreachable();
}

int open_file_host(const char *path, int flags) { return syscall3(5, (long)path, flags, 0600); }
int read(int fd, void *buf, u32 size) { return syscall3(3, fd, (long)buf, size); }
int write(int fd, const void *buf, u32 size) { return syscall3(4, fd, (long)buf, size); }
int close(int fd) { return syscall3(6, fd, 0, 0); }
int lseek(int fd, int pos, int whence) { return syscall3(19, fd, pos, whence); }
int mkdir_host(const char *path) { return syscall3(39, (long)path, 0700, 0); }

int host_is_directory(const char *path)
{
    int fd = open_file_host(path, HOST_DIRECTORY);
    if (fd < 0) return 0;
    close(fd);
    return 1;
}

int file_size(const char *path)
{
    int fd = open_file_host(path, HOST_RDONLY);
    if (fd < 0) return -1;
    int size = lseek(fd, 0, 2);
    close(fd);
    return size;
}

void *allocate(u32 size)
{
    /* Keep the mapping length in a 16-byte prefix for munmap. */
    u32 args[] = {0, size + 16, 3, 0x22, -1, 0};
    long addr = syscall3(90, (long)args, 0, 0);
    if ((u32)addr >= (u32)-4095) return NULL;
    *(u32 *)addr = args[1];
    return (void *)(addr + 16);
}

void release(void *ptr)
{
    if (ptr) {
        long addr = (long)ptr - 16;
        if (syscall3(91, addr, *(u32 *)addr, 0)) abort();
    }
}

static void output(const char *s, u32 n)
{
    while (n) {
        int count = write(1, s, n);
        if (count <= 0) abort();
        s += count;
        n -= count;
    }
}

void print_attr(u8 attr)
{
    char prefix[] = "[00]";
    const char *digits = "0123456789abcdef";
    prefix[1] = digits[attr >> 4];
    prefix[2] = digits[attr & 15];
    if (write(1, prefix, 4) != 4) abort();
}

/* Only the conversions used by the installer transcripts. */
void print_args(const char *fmt, va_list args)
{
    while (*fmt) {
        const char *start = fmt;
        while (*fmt && *fmt != '%') ++fmt;
        output(start, fmt - start);
        if (!*fmt) break;
        ++fmt;
        int hex = !strncmp(fmt, "02x", 3) || !strncmp(fmt, "08x", 3);
        if (*fmt == 's') {
            const char *s = va_arg(args, const char *);
            output(s, strlen(s));
        } else if (*fmt == 'c') {
            char ch = va_arg(args, int);
            output(&ch, 1);
        } else if (*fmt == '%') {
            output("%", 1);
        } else if (*fmt == 'u' || *fmt == 'd' || hex) {
            unsigned value;
            if (*fmt == 'd') {
                int signed_value = va_arg(args, int);
                value = signed_value;
                if (signed_value < 0) {
                    output("-", 1);
                    value = 0u - value;
                }
            } else {
                value = va_arg(args, unsigned);
            }
            char buf[10], *end = buf + sizeof(buf), *p = end;
            unsigned base = hex ? 16 : 10;
            do {
                *--p = "0123456789abcdef"[value % base];
                value /= base;
            } while (value);
            if (hex) {
                while (end - p < fmt[1] - '0') *--p = '0';
                fmt += 2;
            }
            output(p, end - p);
        } else {
            abort();
        }
        ++fmt;
    }
}
