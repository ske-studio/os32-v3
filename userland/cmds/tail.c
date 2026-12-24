/* ======================================================================== */
/*  TAIL.C -- 末尾N行表示                                                    */
/*                                                                          */
/*  Usage: tail [-n N] [FILE...]                                             */
/*  stdin からも読み取り可能 (パイプ対応)                                     */
/*                                                                          */
/* ======================================================================== */
#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_tail.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static KernelAPI *api;
static int failed;

#define TAIL_BUF_SIZE 65536
static char buf[TAIL_BUF_SIZE];

/* 末尾の改行は区切りに数えず、N 個目の区切りの次から表示する。 */
static int find_start(int len, int last, int *lines)
{
    if (last && len && buf[len - 1] == '\n') len--;
    while (len > 0) {
        if (buf[--len] == '\n' && --*lines == 0) return len + 1;
    }
    return -1;
}

static void output(int start, int end)
{
    for (int i = start; i < end; i++) putchar(buf[i]);
}

static int seek_to(int fd, unsigned long long pos)
{
    OS32_Off64 off = {(u32)pos, (u32)(pos >> 32)}, out;
    return api->sys_lseek64(fd, &off, SEEK_SET, &out);
}

static int tail_file(int fd, unsigned long long end, int lines)
{
    unsigned long long pos = end;
    while (pos) {
        int len = pos < sizeof(buf) ? (int)pos : (int)sizeof(buf);
        pos -= len;
        if (seek_to(fd, pos) < 0) return -1;
        for (int used = 0; used < len; ) {
            int n = api->sys_read(fd, buf + used, len - used);
            if (n <= 0) return -1;
            used += n;
        }
        int start = find_start(len, pos + len == end, &lines);
        if (start >= 0 || !pos) {
            output(start < 0 ? 0 : start, len);
            break;
        }
    }
    int n;
    while ((n = api->sys_read(fd, buf, sizeof(buf))) > 0) output(0, n);
    return n;
}

static int tail_pipe(int lines)
{
    static char chunk[4096];
    int used = 0, previous = '\n', dropped = 0, n;
    while ((n = api->sys_read(0, chunk, sizeof(chunk))) > 0) {
        if (used + n > TAIL_BUF_SIZE) {
            int skip = used + n - TAIL_BUF_SIZE;
            previous = buf[skip - 1];
            dropped = 1;
            used -= skip;
            memmove(buf, buf + skip, used);
        }
        memcpy(buf + used, chunk, n);
        used += n;
    }
    if (n < 0) return -1;
    int start = find_start(used, 1, &lines);
    output(start < 0 ? 0 : start, used);
    if (start < 0 && dropped && (lines > 1 || previous != '\n')) {
        fflush(stdout);
        fprintf(stderr, "%s", os32_msg(M_TRUNCATED));
        failed = 1;
    }
    return 0;
}

static void tail_input(const char *path, int lines)
{
    int fd = path ? api->sys_open(path, KAPI_O_RDONLY | KAPI_O_LARGEFILE) : 0;
    if (fd < 0) {
        if (fd == OS32_ERR_OVERFLOW) failed = 1;
        printf(fd == OS32_ERR_OVERFLOW ? os32_msg(M_TOO_LARGE) : os32_msg(M_MISSING), path);
        return;
    }
    OS32_Off64 zero = {0}, end;
    int rc = api->sys_lseek64(fd, &zero, SEEK_END, &end);
    if (!rc)
        rc = tail_file(fd, ((unsigned long long)end.hi << 32) | end.lo, lines);
    else if (!path && rc == OS32_ERR_INVAL)
        rc = tail_pipe(lines);
    if (path) api->sys_close(fd);
    if (rc < 0) {
        printf(os32_msg(M_READ_FAILED), path ? path : "(stdin)");
        failed = 1;
    }
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    int max_lines = 10;
    int i, file_start = 1;
    api = kapi;
    if (kapi->sys_isatty(1) || kapi->sys_isatty(2))
        os32_msg_bind("app:tail", kapi->mem_alloc, MSG_TAIL_BUF_BYTES);

    /* オプション解析 */
    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-n") == 0 && i + 1 < argc) {
            max_lines = atoi(argv[++i]);
            if (max_lines <= 0) max_lines = 10;
            file_start = i + 1;
        } else if (argv[i][0] == '-' && argv[i][1] >= '0' && argv[i][1] <= '9') {
            max_lines = atoi(&argv[i][1]);
            if (max_lines <= 0) max_lines = 10;
            file_start = i + 1;
        } else {
            file_start = i;
            break;
        }
    }

    if (file_start >= argc) {
        tail_input(NULL, max_lines);
    } else {
        for (i = file_start; i < argc; i++) {
            if (argc - file_start > 1) printf("==> %s <==\n", argv[i]);
            tail_input(argv[i], max_lines);
        }
    }

    return failed;
}
