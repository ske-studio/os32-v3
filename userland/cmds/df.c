/* See LICENSE file for copyright and license details. */
/* Adapted from ubase df.c (lib/ubase/LICENSE).
 * OS32 supplies mount entries and block counts through sys_fs_info.
 * Use one display unit per row and accept an optional existing path. */
#include "os32api.h"
#include "../../sdk/include/stat32.h"
#include "msg/os32_msg.h"
#include "msg_df.h"
#include <stdio.h>
#include <string.h>

typedef unsigned long long Count;

static Count kib(u32 blocks, u32 bytes)
{
    return ((Count)blocks * bytes + 1023) / 1024;
}

/* The small printf has no long long conversion. */
static char *amount(char buf[24], Count value, Count unit, char suffix, int decimal)
{
    char *p = buf + 23;
    *p = 0;
    if (suffix) *--p = suffix;
    if (decimal) {
        *--p = '0' + value % unit * 10 / unit;
        *--p = '.';
    }
    value /= unit;
    do {
        *--p = '0' + value % 10;
        value /= 10;
    } while (value);
    return p;
}

static void mnt_show(const OS32_FsInfo *fs, int k)
{
    char a[24], b[24], c[24];
    const char *fmt = k ? "%-10s %9s %9s %9s" : "%-10s%6s%7s%7s";
    if (!fs->total_blocks) {
        printf(fmt, fs->dev, "-", "-", "-");
        printf("%6s  %s\n", "-", fs->prefix);
        return;
    }
    u32 taken = fs->total_blocks - fs->free_blocks;
    Count total = kib(fs->total_blocks, fs->block_size);
    Count used = kib(taken, fs->block_size);
    Count avail = kib(fs->free_blocks, fs->block_size);
    unsigned percent = ((Count)taken * 100 + fs->total_blocks - 1) / fs->total_blocks;
    unsigned scale = k || total < 1024 ? 0 : total < 1048576 ? 1 : 2;
    Count unit = 1u << (10 * scale);
    char suffix = k ? 0 : "KMG"[scale];
    int decimal = !k && total < 10 * unit;
    printf(fmt, fs->dev, amount(a, total, unit, suffix, decimal),
           amount(b, used, unit, suffix, decimal), amount(c, avail, unit, suffix, decimal));
    printf("%5u%%  %s\n", percent, fs->prefix);
}

static int failure(const char *path, int rc)
{
    if (rc == OS32_ERR_NOMOUNT) printf(os32_msg(M_UNMOUNTED), path);
    else printf("df: %s: %s %d\n", path ? path : "mounts", os32_msg(M_ERROR), rc);
    return 1;
}

int main(int argc, char **argv, KernelAPI *api)
{
    if (api->sys_isatty(1)) os32_msg_bind("app:df", api->mem_alloc, MSG_DF_BUF_BYTES);
    OS32_FsInfo fs;
    OS32_Stat64 st;
    int k = argc > 1 && !strcmp(argv[1], "-k");
    const char *path = argc > 1 + k ? argv[1 + k] : NULL;
    if (argc > 2 + k || (path && *path == '-')) {
        printf("usage: df [-k] [PATH]\n");
        return 2;
    }
    if (path) {
        int rc = os32_stat32(api, path, &st);
        if (rc == OS32_ERR_NOTFOUND) {
            printf(os32_msg(M_MISSING), path);
            return 1;
        }
        if (rc < 0) return failure(path, rc);
    }
    for (u32 i = 0; ; i++) {
        int rc = api->sys_fs_info(path, i, &fs, sizeof(fs));
        if (!path && rc == OS32_ERR_NOTFOUND) break;
        if (rc < 0) return failure(path, rc);
        if (!i) printf(k ? "Filesystem 1K-blocks      Used      Free  Use%%  Mounted on\n"
                         : "Filesystem  Size   Used   Free  Use%%  Mounted on\n");
        mnt_show(&fs, k);
        if (path) break;
    }
    return 0;
}
