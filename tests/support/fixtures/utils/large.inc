/* A 10 GiB regular file. Refusing it must leave the archive untouched. */
#include <string.h>
#include "ls.h"
#include "msg/os32_msg.h"
#include <fcntl.h>

const char *os32_msg(unsigned long id, const char *en) { return en; }
void os32_msg_bind(const char *s, void *(*alloc)(unsigned long), unsigned long n) {}
static int tty(int fd) { return 0; }
extern int _open(const char *, int, ...);
extern int _read(int, void *, int);
extern int _close(int);
extern int _write(int, void *, int);
extern int _lseek(int, int, int);
static int call(int nr, int a, int b, int c);
static int file_unlink(const char *path) { return call(10, (int)path, 0, 0); }

static int wide(const char *path, OS32_Stat64 *st, u32 size)
{
    *st = (OS32_Stat64){.size = sizeof(*st), .st_mode = OS_S_IFREG};
    if (!strcmp(path, "unreadable")) {
        st->st_mode = OS_S_IFDIR;
        return 0;
    }
    if (!strcmp(path, "big") || !strcmp(path, "overflow")) {
        st->st_size_lo = 0x80000000;
        st->st_size_hi = 2;
        return 0;
    }
    int fd = _open(path, O_RDONLY);
    if (fd < 0) return OS32_ERR_NOTFOUND;
    st->st_size_lo = _lseek(fd, 0, SEEK_END);
    _close(fd);
    return 0;
}
int os32_ls(const char *path, DirCallback visit, void *ctx)
{
    if (!strcmp(path, "unreadable")) return OS32_ERR_IO;
    DirEntry_Ext e = {.name = "big", .size = 0x80000000, .size_hi = {2}};
    visit(&e, ctx);
    return 0;
}
static unsigned long long cursor;
static const unsigned long long end_big = 10ULL << 30;
static int file_open(const char *path, int mode)
{
    if (!strcmp(path, "overflow")) return OS32_ERR_OVERFLOW;
    if (mode & KAPI_O_CREAT) {
        if (!strcmp(path, "archive")) exit(2); /* Reject big before opening the output. */
        return _open(path, O_WRONLY | O_CREAT | O_TRUNC, 0644);
    }
    if (!strcmp(path, "bad")) return 98;
    cursor = 0;
    if (strcmp(path, "big")) return _open(path, O_RDONLY);
    return mode & KAPI_O_LARGEFILE ? 99 : OS32_ERR_OVERFLOW;
}
static void file_close(int fd) { if (fd < 98) _close(fd); }
static int file_seek(int fd, const OS32_Off64 *off, int whence, OS32_Off64 *out)
{
    if (fd == 99) {
        cursor = whence == SEEK_END ? end_big : ((unsigned long long)off->hi << 32) | off->lo;
        *out = (OS32_Off64){(u32)cursor, (u32)(cursor >> 32)};
        return 0;
    }
    int pos = _lseek(fd, off->lo, whence);
    if (pos < 0) return OS32_ERR_INVAL;
    cursor = pos;
    *out = (OS32_Off64){pos, 0};
    return 0;
}
static int file_read(int fd, void *buf, u32 n)
{
    if (fd == 98) return OS32_ERR_IO;
    // A file can return a short block even before EOF.
    if (fd != 99) {
        if (fd && cursor && n > 8191) n = 8191;
        int got = _read(fd, buf, n);
        if (got > 0) cursor += got;
        return got;
    }
    if (cursor == end_big) return 0;
    if (!cursor) {
        *(char *)buf = 'X';
        cursor = end_big;
        return 1;
    }
    if (cursor + n > end_big) return OS32_ERR_IO;
    memset(buf, 'x', n);
    cursor += n;
    if (cursor == end_big) memcpy((char *)buf + n - 3, "\nX\n", 3);
    return n;
}
static int file_write(int fd, const void *buf, u32 n) { return _write(fd, (void *)buf, n); }

void os32_yield_tick(void) {}

extern int main(int, char **, KernelAPI *);
KernelAPI *kapi;
void run(int argc, char **argv)
{
    static KernelAPI api = {.sys_isatty = tty, .sys_stat64 = wide,
        .sys_open = file_open, .sys_close = file_close, .sys_lseek64 = file_seek,
        .sys_unlink_target = file_unlink, .sys_read = file_read, .sys_write = file_write};
    kapi = &api;
    exit(main(argc, argv, &api));
}
