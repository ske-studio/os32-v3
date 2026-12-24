/* ======================================================================== */
/*  WC.C -- 行・単語・バイトカウンタ                                          */
/*                                                                          */
/*  Usage: wc [-l|-w|-c] [FILE...]                                           */
/*  stdin からも読み取り可能 (パイプ対応)                                     */
/* ======================================================================== */
#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_wc.h"
#include "../lib/rt/decimal64.h"
#include <stdio.h>

static KernelAPI *api;
static int failed;

static void wc_file(const char *path, int show_l, int show_w, int show_c)
{
    static char buf[65536];
    unsigned long long lines = 0, words = 0, bytes = 0;
    int in_word = 0;
    int fd = path ? api->sys_open(path, KAPI_O_RDONLY | KAPI_O_LARGEFILE) : 0;
    if (fd < 0) {
        if (fd == OS32_ERR_OVERFLOW) failed = 1;
        printf(fd == OS32_ERR_OVERFLOW ? os32_msg(M_TOO_LARGE) : os32_msg(M_MISSING), path);
        return;
    }
    int sz;
    while ((sz = api->sys_read(fd, buf, sizeof(buf))) > 0) {
        bytes += sz;
        for (int i = 0; i < sz; i++) {
            char c = buf[i];
            if (c == '\n') lines++;
            if (c == ' ' || c == '\t' || c == '\n' || c == '\r') {
                in_word = 0;
            } else if (!in_word) {
                words++;
                in_word = 1;
            }
        }
        /* The keyboard has no end of input: count the one line. */
        if (!path && api->sys_isatty(0)) break;
    }
    if (path) api->sys_close(fd);
    if (sz < 0) {
        printf(os32_msg(M_READ_FAILED), path ? path : "(stdin)");
        failed = 1;
        return;
    }
    char digits[21];
    if (!bytes) {
        printf("      0");
    } else {
        if (show_l) printf(" %s", os32_decimal64(digits, lines));
        if (show_w) printf(" %s", os32_decimal64(digits, words));
        if (show_c) printf(" %s", os32_decimal64(digits, bytes));
    }
    if (path) printf(" %s", path);
    printf("\n");
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    int show_l = 0, show_w = 0, show_c = 0;
    int i, file_start = 1;
    api = kapi;
    if (kapi->sys_isatty(1)) os32_msg_bind("app:wc", kapi->mem_alloc, MSG_WC_BUF_BYTES);

    /* オプション解析 */
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-') {
            int j;
            for (j = 1; argv[i][j]; j++) {
                if (argv[i][j] == 'l') show_l = 1;
                else if (argv[i][j] == 'w') show_w = 1;
                else if (argv[i][j] == 'c') show_c = 1;
            }
            file_start = i + 1;
        } else {
            break;
        }
    }

    /* デフォルト: 全表示 */
    if (!show_l && !show_w && !show_c) {
        show_l = show_w = show_c = 1;
    }

    if (file_start >= argc) {
        /* ファイル引数なし: stdin から読む */
        wc_file(NULL, show_l, show_w, show_c);
    } else {
        for (i = file_start; i < argc; i++) {
            wc_file(argv[i], show_l, show_w, show_c);
        }
    }

    return failed;
}
