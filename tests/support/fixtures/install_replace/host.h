/* Linux/i386 qemu-user services for the installer fixtures. */
#include <stdarg.h>
#include "sys/kern/kstring.h"

enum { HOST_RDONLY = 0, HOST_DIRECTORY = 0200000, HOST_OUTPUT = 1 | 0100 | 01000 };
int open_file_host(const char *path, int flags);
int read(int fd, void *buf, u32 size);
int write(int fd, const void *buf, u32 size);
int lseek(int fd, int pos, int whence);
int close(int fd);
int mkdir_host(const char *path);
int host_is_directory(const char *path);
int file_size(const char *path);
void *allocate(u32 size);
void release(void *ptr);
void abort(void) __attribute__((noreturn));
void print_attr(u8 attr);
void print_args(const char *fmt, va_list args);
