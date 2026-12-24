/* ======================================================================== */
/*  HEAD.C -- 先頭N行表示                                                    */
/*                                                                          */
/*  Usage: head [-n N] [FILE...]                                             */
/*  stdin からも読み取り可能 (パイプ対応)                                     */
/* ======================================================================== */
#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_head.h"
#include <string.h>
#include <stdio.h>
#include <stdlib.h>

static KernelAPI *api;

static void head_buffer(const char *buf, int len, int max_lines)
{
    int i, line_count = 0;
    for (i = 0; i < len && line_count < max_lines; i++) {
        putchar(buf[i]);
        if (buf[i] == '\n') line_count++;
    }
}

static int head_file(const char *path, int max_lines)
{
    static char buf[65536];
    int fd, sz;

    fd = api->sys_open(path, KAPI_O_RDONLY | KAPI_O_LARGEFILE);
    if (fd < 0) {
        printf(fd == OS32_ERR_OVERFLOW ? os32_msg(M_TOO_LARGE) : os32_msg(M_MISSING), path);
        return fd == OS32_ERR_OVERFLOW;
    }
    sz = api->sys_read(fd, buf, sizeof(buf));
    api->sys_close(fd);
    if (sz > 0) head_buffer(buf, sz, max_lines);
    return 0;
}

static void head_stdin(int max_lines)
{
    static char buf[65536];
    int sz;
    sz = api->sys_read(0, buf, sizeof(buf));
    if (sz > 0) head_buffer(buf, sz, max_lines);
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    int max_lines = 10, status = 0;
    int i, file_start = 1;
    api = kapi;
    if (kapi->sys_isatty(1)) os32_msg_bind("app:head", kapi->mem_alloc, MSG_HEAD_BUF_BYTES);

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
        head_stdin(max_lines);
    } else {
        for (i = file_start; i < argc; i++) {
            if (argc - file_start > 1) printf("==> %s <==\n", argv[i]);
            status |= head_file(argv[i], max_lines);
        }
    }

    return status;
}
