#include "platform_fdisk.h"
#include "msg/os32_msg.h"
#include "msg_fdisk.h"
#include <stdio.h>
#include <string.h>

#define MIB 2048u
static KernelAPI *kernel;
static FdiskTable disk;
static FdiskPart original[63];
static int boot, root;
static int deleted[63];
static char line[64];

static int answer(void)
{
    size_t n = 0;
    int echo = kernel->sys_isatty(0);
    fflush(stdout);
    for (;;) {
        int c = getchar();
        if (c == EOF) return 0;
        if (c == '\n') break;
        if (echo && (c == '\b' || c == 127)) {
            if (n) {
                n--;
                fputs("\b \b", stdout);
                fflush(stdout);
            }
            continue;
        }
        if (n == sizeof line - 1 || c < ' ' || c > '~') {
            if (echo) continue;
            while ((c = getchar()) != EOF && c != '\n') {}
            /* No prompt accepts "?" as a value. */
            strcpy(line, "?");
            return 1;
        }
        line[n++] = c;
        if (echo) {
            putchar(c);
            fflush(stdout);
        }
    }
    if (echo) putchar('\n');
    line[n] = 0;
    return 1;
}

static int number(unsigned *out)
{
    unsigned v = 0;
    if (!answer()) return 0;
    if (!*line) return 1;
    for (char *s = line; *s; ++s) {
        unsigned d = *s - '0';
        if (d > 9 || v > (~0u - d) / 10) return 0;
        v = v * 10 + d;
    }
    *out = v;
    return 1;
}

static int same(const FdiskPart *p, const FdiskPart *q)
{
    return p->start == q->start && p->length == q->length && p->type == q->type &&
           !strcmp(p->label, q->label);
}

static int locate(const FdiskPart *p, const FdiskPart *table)
{
    if (disk.numbered && p->type && !p->space)
        for (int i = 0; i < disk.count; ++i)
            if (same(p, &table[i])) return i;
    return -1;
}

static int changed(int i)
{
    FdiskPart *p = &disk.parts[i], *o = &original[i];
    return !same(p, o);
}

static int dirty(void)
{
    for (int i = 0; i < disk.count; i++)
        if (changed(i)) return 1;
    return 0;
}

static char mounts[63][OS32_MAX_PATH];

static int in_use_scan(void)
{
    OS32_FsInfo f;
    for (unsigned j = 0; ; j++) {
        int rc = kernel->sys_fs_info(NULL, j, &f, sizeof f);
        if (rc == OS32_ERR_NOTFOUND) return 0;
        if (rc) return -1;
        if (strncmp(f.dev, "hd", 2) || f.dev[2] != '0' + disk.unit ||
            (f.dev[3] && f.dev[3] != 'p')) continue;
        if (!strcmp(f.prefix, "/")) root = 1;
        int found = 0;
        for (int i = 0; i < disk.count; i++) {
            FdiskPart *o = &original[i];
            if (o->type && o->start == f.part_start && o->length == f.part_sectors) {
                strcpy(mounts[i], f.prefix);
                found = 1;
            }
        }
        if (!found && !disk.readonly) return 1;
    }
}

static void cmd_print(void)
{
    os32_msg_printf(M_HEADER, disk.unit, disk.total, disk.total / disk.sectors_per_mib, disk.format);
    if (disk.numbered) os32_msg_printf(M_ENTRIES, disk.used, disk.count);
    if (disk.heads) os32_msg_printf(M_GEOMETRY, disk.heads, disk.spt);
    putchar('\n');
    if (!disk.readonly && !disk.numbered) {
        os32_msg_printf(M_LIMITS, disk.bios, disk.limit);
        putchar('\n');
    }
    puts(disk.numbered ? os32_msg(M_WIDE) : os32_msg(M_COLUMNS));
    for (int i = 0; i < disk.count; i++) {
        FdiskPart *p = &disk.parts[i];
        if (!p->type) continue;
        int old = locate(p, original);
        const char *use = old >= 0 ? mounts[old] : changed(i) ? os32_msg(M_NEW) : mounts[i];
        if (p->space) use = "";
        else if ((i == disk.boot || p->protected) && !*use) use = os32_msg(M_BOOT_LABEL);
        printf(disk.numbered ? "%c%2d %10u %10u %6u  %-20s %s\n" :
               "%c%2d %10u %10u %6u  %-8s %s\n", p->invalid ? '!' : ' ', i + 1,
               p->start, p->length, p->length / disk.sectors_per_mib,
               p->space ? os32_msg(M_FREE) : p->label, use);
    }
    if (disk.numbered) return;
    for (int i = 0; i < disk.nruns; i++) {
        FdiskRun r = disk.runs[i];
        printf("  - %10u %10u %6u  %s\n", r.start, r.length, r.length / MIB,
               r.start >= disk.split ? os32_msg(M_BEYOND) : os32_msg(M_FREE));
    }
    if (disk.hidden_free && !disk.readonly) puts(os32_msg(M_HIDDEN_FREE));
}

static int cmd_new(void)
{
    if (!disk.nruns) return -1;
    fputs(os32_msg(M_TYPE), stdout);
    if (!answer()) return -1;
    int fat = !strcmp(line, "fat");
    if (*line && !fat && strcmp(line, "os32")) return -1;
    unsigned start = disk.runs[0].start;
    os32_msg_printf(M_START, start);
    if (!number(&start)) return -1;
    start -= start % disk.alignment;
    for (int i = 0; i < disk.nruns; i++) {
        FdiskRun r = disk.runs[i];
        unsigned end = r.start + r.length;
        if (start < r.start || start >= end) continue;
        unsigned length = end - start, mb = 0;
        os32_msg_printf(M_SIZE, length / MIB);
        if (!number(&mb)) return -1;
        if (*line) {
            if (!mb || mb > ~0u / MIB) return -1;
            length = mb * MIB;
            length -= length % disk.alignment;
            if (!disk.numbered && i + 1 < disk.nruns && disk.runs[i + 1].start == end)
                end += disk.runs[i + 1].length;
        }
        if (!length || length > end - start) return -1;
        return platform_fdisk_add(&disk, start, length, fat);
    }
    return -1;
}

static int cmd_delete(void)
{
    unsigned n = 0;
    fputs(os32_msg(M_NUMBER), stdout);
    if (!number(&n) || !n || n > (unsigned)disk.count) return -1;
    int i = n - 1;
    if (!disk.parts[i].type || disk.parts[i].invalid) return -1;
    if (disk.parts[i].locked) return -1;
    int old = locate(&disk.parts[i], original);
    if (!disk.numbered && !changed(i)) old = i;
    if (old >= 0 && *mounts[old]) {
        os32_msg_printf(M_BUSY, i + 1, mounts[old]);
        putchar('\n');
        return 1;
    }
    if (old >= 0) deleted[old] = 1;
    if ((i == boot || (old >= 0 && original[old].protected)) && !root) {
        os32_msg_printf(M_WARNING, i + 1);
        putchar('\n');
    }
    platform_fdisk_delete(&disk, i);
    return 0;
}

static int commit_check(void)
{
    for (int i = 0; i < disk.count; i++) {
        if (original[i].protected && changed(i) && (root || !deleted[i])) {
            puts(os32_msg(M_BOOT));
            return 1;
        }
        if (*mounts[i] && changed(i)) {
            os32_msg_printf(M_BUSY, i + 1, mounts[i]);
            putchar('\n');
            return 1;
        }
    }
    return 0;
}

static int cancelled(void)
{
    puts(os32_msg(M_CANCEL));
    return 2;
}

static int cmd_write(void)
{
    if (!dirty()) return 0;
    if (commit_check()) return 1;
    if (kernel->ide_write_sectors(disk.unit, 0, 0, NULL)) {
        puts(os32_msg(M_DENIED));
        return 1;
    }
    os32_msg_printf(M_REWRITE, disk.unit);
    putchar('\n');
    for (int i = 0; i < disk.count; i++) {
        if (!changed(i)) continue;
        for (int add = 0; add <= 1; add++) {
            FdiskPart *p = add ? &disk.parts[i] : &original[i];
            if (!p->type || p->space) continue;
            int other = locate(p, add ? original : disk.parts);
            if (other >= 0) {
                if (add) {
                    os32_msg_printf(M_RENUMBER, other + 1, i + 1, p->label);
                    putchar('\n');
                }
                continue;
            }
            os32_msg_printf(M_CHANGE, add ? os32_msg(M_ADD) : os32_msg(M_REMOVE),
                            i + 1, p->label, p->start, p->length, p->length / MIB);
            putchar('\n');
        }
    }
    os32_msg_printf(M_CONFIRM, disk.unit);
    if (!answer() || strcmp(line, "yes")) return cancelled();
    if (platform_fdisk_write(kernel, &disk)) {
        puts(os32_msg(M_FAILED));
        return 1;
    }
    os32_msg_printf(M_WRITTEN, disk.unit);
    putchar('\n');
    for (int i = 0; i < disk.count; i++) {
        if (!changed(i) || !disk.parts[i].type) continue;
        if (disk.parts[i].space || locate(&disk.parts[i], original) >= 0) continue;
        if (disk.parts[i].os32) printf("  format hd%dp%d\n", disk.unit, i + 1);
        else printf("  format hd%dp%d fat\n", disk.unit, i + 1);
    }
    return 0;
}

int main(int argc, char **argv, KernelAPI *api)
{
    kernel = api;
    if (api->sys_isatty(0)) setvbuf(stdin, NULL, _IONBF, 0);
    os32_msg_bind("app:fdisk", api->mem_alloc, MSG_FDISK_BUF_BYTES);
    int list = argc > 1 && !strcmp(argv[1], "-l");
    int arg = 1 + list, requested = -1;
    if (argc > arg) {
        char *s = argv[arg];
        if (argc != arg + 1 || *s < '0' || *s > '3' || s[1]) {
            puts(os32_msg(M_USAGE));
            return 2;
        }
        requested = *s - '0';
    }
    if (platform_fdisk_open(api, requested, &disk)) {
        puts(os32_msg(M_IO));
        return 1;
    }
    boot = disk.boot;
    memcpy(original, disk.parts, disk.count * sizeof *original);
    int scan = in_use_scan();
    cmd_print();
    if (list) return 0;
    if (disk.readonly) {
        if (disk.blank) os32_msg_printf(M_BLANK, disk.unit);
        else os32_msg_printf(M_READONLY, disk.unit);
        putchar('\n');
        return 1;
    }
    if (scan) {
        puts(scan < 0 ? os32_msg(M_IO) : os32_msg(M_UNLISTED));
        return 1;
    }
    for (;;) {
        fputs("fdisk> ", stdout);
        if (!answer()) return cancelled();
        if (!strcmp(line, "w")) return cmd_write();
        if (!strcmp(line, "q")) {
            if (!dirty()) return 0;
            fputs(os32_msg(M_DISCARD), stdout);
            if (!answer() || !strcmp(line, "y")) return cancelled();
        } else if (!strcmp(line, "p")) cmd_print();
        else if (!strcmp(line, "n") || !strcmp(line, "d")) {
            int result = line[0] == 'n' ? cmd_new() : cmd_delete();
            if (result == FDISK_ERR_LIMIT) puts(os32_msg(M_RANGE_LIMIT));
            else if (result < 0) puts(os32_msg(M_INVALID));
            else if (!result) cmd_print();
        } else puts(os32_msg(M_HELP));
    }
}
