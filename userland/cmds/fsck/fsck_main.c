#ifdef FSCK_OS32
#include "os32api.h"
int fsck_prepare(KernelAPI *, const char *, const char *);
int fsck_schedule(const char *, const char *, const char *);
int fsck_detach(int);
void fsck_done(const char *);
#endif
#include "compat.h"
#include "fsck_msg.h"
#include "sys/fs/ext2/ext2_features.h"
#include "lib/fsck_ext2fs/ufs/ext2fs/ext2fs.h"

extern int rerun, preen, fsmodified, bflag;
extern int __real_main(int, char **);
extern void __real_pass1(void);
unsigned fsck_no;
int fsck_recheck;
static int entered;

void __wrap_pass1(void)
{
    entered = 1;
    __real_pass1();
}

static uint64_t need_kib(const struct ext2fs *sb)
{
    uint64_t blocks = sb->e2fs_bcount;
    uint64_t groups = howmany(blocks - sb->e2fs_first_dblock, sb->e2fs_bpg);
    uint64_t bytes = howmany(blocks, 8) + 4ULL * sb->e2fs_icount + 32 * groups;
    return 308 + howmany(bytes, 1024);
}

static int sb_precheck(const char *dev, int sector)
{
    struct ext2fs raw, sb;
    int fd = open(dev, O_RDONLY);
    if (fd < 0)
        return 8;
    int ok = lseek(fd, (int64_t)sector * DEV_BSIZE, SEEK_SET) >= 0 &&
             read(fd, &raw, sizeof raw) == sizeof raw;
    close(fd);
    if (!ok || fs2h16(raw.e2fs_magic) != E2FS_MAGIC) {
        FSCK_MSG(M_MAGIC, "fsck: %s: MAGIC NUMBER WRONG; try -b with an alternate superblock\n", dev);
        return 8;
    }
    e2fs_sbload(&raw, &sb);
    if (sb.e2fs_features_compat & 4) {
        FSCK_MSG(M_JOURNAL, "fsck: %s: not supported (ext3 journal); nothing was changed\n", dev);
        return 8;
    }
    if (ext2_bad_block_size(sb.e2fs_log_bsize) ||
        ext2_bad_features(sb.e2fs_rev, sb.e2fs_features_incompat, sb.e2fs_features_rocompat) ||
        !sb.e2fs_bpg || !sb.e2fs_bcount) {
        FSCK_MSG(M_FEATURES, "fsck: %s: not supported (ext2, 1 or 4 KiB blocks). No changes\n", dev);
        return 8;
    }
    uint64_t kib = need_kib(&sb);
    void *trial = kib <= SIZE_MAX / 1024 ? malloc(kib * 1024) : NULL;
    if (!trial) {
        FSCK_MSG(M_MEMORY, "fsck: not enough memory (need %u KiB); nothing was changed\n", (unsigned)kib);
        return 8;
    }
    free(trial);
    return 0;
}

#ifdef FSCK_OS32
int __wrap_main(int argc, char **argv, KernelAPI *api)
#else
int __wrap_main(int argc, char **argv)
#endif
{
    char *mode = NULL, *backup = NULL;
    int sector = 2;
    for (int i = 1; i < argc - 1; i++) {
        char *arg = argv[i];
        if (!mode && (!strcmp(arg, "-n") || !strcmp(arg, "-p") || !strcmp(arg, "-y"))) {
            mode = arg;
        } else if (!backup && !strcmp(arg, "-b") && ++i < argc - 1) {
            backup = argv[i];
            if (!*backup || backup[strspn(backup, "0123456789")])
                goto usage;
            unsigned long n = strtoul(backup, NULL, 10);
            if (!n || n > INT_MAX)
                goto usage;
            sector = n;
        } else {
            goto usage;
        }
    }
    if (argc < 2 || !*argv[argc - 1] || argv[argc - 1][0] == '-' ||
        (backup && mode && !strcmp(mode, "-p")))
        goto usage;
    char *dev = argv[argc - 1];
#ifdef FSCK_OS32
    int state = fsck_prepare(api, dev, mode);
    if (state < 0) return 8;
    if (state == 2 && (!mode || strcmp(mode, "-n")))
        return fsck_schedule(dev, mode, backup);
#endif
    if (sb_precheck(dev, sector))
        return 8;
#ifdef FSCK_OS32
    if (fsck_detach(state)) return 8;
#endif
    char *args[7] = {argv[0], "-f"};
    int count = 2;
    if (mode)
        args[count++] = mode;
    if (backup) {
        args[count++] = "-b";
        args[count++] = backup;
    }
    args[count++] = dev;
    int result = __real_main(count, args);
    if (!result && entered && fsmodified && (!mode || strcmp(mode, "-n"))) {
        FSCK_MSG(M_RECHECK, "fsck: %s: checking again after repairs\n", dev);
        fsck_recheck = 1;
        entered = 0;
        fsck_no = 0;
        rerun = preen = optind = bflag = 0;
        count = 2;  /* the primary superblock is good again: drop -b */
        if (mode)
            args[count++] = mode;
        args[count++] = dev;
        result = __real_main(count, args);
    }
    if (result || !entered || fsck_no || rerun) {
#ifdef FSCK_OS32
        if (state == 2 || state == 3)
            FSCK_MSG(M_ROOT_REMAIN, "fsck: %s: errors remain\n", dev);
        else
#endif
            FSCK_MSG(M_REMAIN, "fsck: %s: errors remain (run: fsck -y %s)\n", dev, dev);
        return 8;
    }
#ifdef FSCK_OS32
    fsck_done(dev);
#endif
    return 0;
usage:
    puts("usage: fsck [-n | -p | -y] [-b sector] device");
    return 1;
}
