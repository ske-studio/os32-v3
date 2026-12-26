#include "ls.h"
#include "../lib/msg/fs_error.h"
/* ======================================================================== */
/*  DU.C -- ディスク使用量表示                                                */
/*                                                                          */
/*  Usage: du [-s] [PATH]                                                    */
/*  ディレクトリ内のファイルサイズを再帰的に合計して表示する。                   */
/* ======================================================================== */
#include "os32api.h"
#include "../lib/rt/decimal64.h"
#include <stdio.h>
#include <string.h>

static int failed;

static int list_dir(const char *path, DirCallback cb, void *ctx)
{
    int rc = os32_ls(path, cb, ctx);
    if (rc < 0) {
        printf("du: %s: %s\n", path, fs_error_text(rc, os32_msg));
        failed = 1;
    }
    return rc;
}
static int opt_summary = 0;

/* パス結合ヘルパー */
static void join_path(char *dst, int dst_size, const char *dir, const char *name)
{
    int i = 0, j = 0;
    while (dir[i] && i < dst_size - 2) { dst[i] = dir[i]; i++; }
    if (i > 0 && dst[i-1] != '/' && i < dst_size - 2) dst[i++] = '/';
    while (name[j] && i < dst_size - 1) { dst[i++] = name[j++]; }
    dst[i] = '\0';
}

struct du_ctx {
    char basepath[256];
    unsigned long long total;
    int depth;
};

static void du_cb(const DirEntry_Ext *entry, void *ctx)
{
    struct du_ctx *dc = (struct du_ctx *)ctx;
    char fullpath[256], digits[21];

    /* . と .. をスキップ */
    if (entry->name[0] == '.') {
        if (entry->name[1] == '\0') return;
        if (entry->name[1] == '.' && entry->name[2] == '\0') return;
    }

    join_path(fullpath, sizeof(fullpath), dc->basepath, entry->name);

    if (entry->type == OS32_FILE_TYPE_DIR) {
        /* ディレクトリ: 再帰 */
        if (dc->depth < 8) {
            struct du_ctx sub;
            int i;
            for (i = 0; fullpath[i] && i < 255; i++) sub.basepath[i] = fullpath[i];
            sub.basepath[i] = '\0';
            sub.total = 0;
            sub.depth = dc->depth + 1;
            if (list_dir(fullpath, du_cb, &sub) < 0) return;
            dc->total += sub.total;
            if (!opt_summary) {
                printf("%8s  %s\n", os32_decimal64(digits, sub.total), fullpath);
            }
        }
    } else {
        dc->total += ((unsigned long long)OS32_LS_SIZE_HI(*entry) << 32 | entry->size);
    }
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    struct du_ctx ctx;
    char digits[21];
    const char *target = ".";
    int i;

    failed = 0;
    if (kapi->sys_isatty(1)) os32_msg_bind("app:du", kapi->mem_alloc, MSG_COMMON_BUF_BYTES);

    for (i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-s") == 0) {
            opt_summary = 1;
        } else if (argv[i][0] != '-') {
            target = argv[i];
        }
    }

    {
        int j = 0;
        while (target[j] && j < 255) { ctx.basepath[j] = target[j]; j++; }
        ctx.basepath[j] = '\0';
    }
    ctx.total = 0;
    ctx.depth = 0;

    if (list_dir(target, du_cb, &ctx) < 0) return 1;
    printf("%8s  %s\n", os32_decimal64(digits, ctx.total), target);

    return failed;
}
