#include "fail.h"
#include "userland/lib/rt/decimal64.h"
#include "sys/fs/vfs.c"
#include "sys/fs/fd_redirect.h"
#include "sys/dev/hostdrv/hostdrv_stat_rules.inc"
#include "sys/kern/exec/ring3_ls.c"

#define BIG ((5ULL << 30) + 17)
static u64 length, last_write, maximum;
static int truncations, writes, fail_append;
/* This fixture mounts only a synthetic non-USB filesystem. */
Device *dev_find(const char *name) { __builtin_trap(); }

#ifdef __PPC__
const struct install_medium *platform_install_medium(void) { return 0; }
int install_mount_visible(u32 unit) { return 1; }
#endif
int redir_access_copy(const RedirAccess *a, u8 *base, u32 *pos, void *peer, u32 len, int write)
{
    __builtin_trap();
}
void console_write(const char *buf, u32 size, u8 color) { __builtin_trap(); }
void pm_fd1_write(const char *buf, u32 size, u8 color) { __builtin_trap(); }
int redir_access_check(const RedirAccess *a, u32 va, u32 len, int write) { return 0; }

static int metadata(void *ctx, const char *path, VfsStat *st)
{
    *st = (VfsStat){0};
    return hdrv_stat_fill(0, 0, 0, length, st);
}
static int get_size(void *ctx, const char *path, u64 *size)
{
    *size = length;
    return 0;
}
static int truncate_path(void *ctx, const char *path, const void *data, u32 size)
{
    truncations++;
    length = 0;
    return 0;
}
static int lookup(void *ctx, const char *path, u32 *ino)
{
    *ino = 1;
    return 0;
}
static void limit(void *ctx, u64 *max)
{
    *max = fail_append && !--fail_append ? 0 : maximum;
}
static int write_result;
static int write_ino(void *ctx, u32 ino, const void *src, u32 n, u64 off)
{
    writes++;
    last_write = off;
    if (write_result) return write_result;
    return n;
}
static int stat_ino(void *ctx, u32 ino, VfsStat *st)
{
    return metadata(ctx, "/", st);
}
static const VfsInoOps ino_ops = {
    .lookup = lookup, .write = write_ino, .stat = stat_ino, .limit = limit
};
/* 書ける FS である事だけを示す。呼ばれない。 */
static int write_path(void *ctx, const char *path, const void *src, u32 n, u32 off)
{
    __builtin_trap();
}
static VfsOps fs = {
    .name = "model", .get_file_size = get_size, .stat = metadata, .write_file = truncate_path,
    .write_stream = write_path
};

int probe(void)
{
    char decimal[21];
    FAIL_IF(kstrcmp(os32_decimal64(decimal, ~0ULL), "18446744073709551615"), "decimal size");
    mounts[0] = (MountPoint){.in_use = 1, .prefix = "/", .ops = &fs, .fs_ctx = &length};
    fd_redirect_init();
    length = 1ULL << 31;
    FAIL_IF(vfs_open("/x", 0x1000) != OS32_ERR_INVAL, "unknown open mode");
    int fd = vfs_open("/x", O_WRONLY | O_CREAT | O_TRUNC);
    FAIL_IF(truncations || length != (1ULL << 31), "refused open truncated the file");
    FAIL_IF(fd != OS32_ERR_OVERFLOW || vfs_open("/x", 0) != OS32_ERR_OVERFLOW, "legacy open");
    FAIL_IF(fd_redirect_to_file(1, "/x", 99) != VFS_ERR_INVAL || truncations, "invalid redirect");
    OS32_Stat old;
    OS32_Stat64 st = {0};
    length = U32_MAX;
    FAIL_IF(vfs_stat("/x", &old) || old.st_size != U32_MAX, "legacy stat maximum");
    length = BIG;
    st.st_blocks = 77;
    FAIL_IF(vfs_stat64("/x", &st, 28) || st.size != 28 || st.st_blocks != 77 ||
            st.st_size_hi != 1 || st.st_size_lo != (u32)BIG, "short stat64");
    FAIL_IF(vfs_stat64("/x", &st, sizeof(st)) || st.size != 44 ||
            st.st_blocks != (BIG + 511) / 512 || vfs_stat("/x", &old) != OS32_ERR_OVERFLOW ||
            vfs_open("/x", KAPI_O_LARGEFILE) != OS32_ERR_OVERFLOW, "HostDrv size");
    VfsDirEntry e;
    struct ls_collect batch = {0};
    vfs_dirent_set(&e, "x", (0x010203ULL << 32) + 7, VFS_TYPE_FILE);
    ls_collect_entry(&e, &batch);
    FAIL_IF(OS32_LS_SIZE_HI(batch.packet.entries[0]) != 0x010203 ||
            batch.packet.entries[0].size != 7, "listing high bytes");

    fs.ino = &ino_ops;
    maximum = 16ULL << 30;
    length = 0;
    u64 pos;
    fd = vfs_open("/x", O_RDWR);
    FAIL_IF(fd < 0 || vfs_seek(fd, S32_MAX - 1, SEEK_SET) != S32_MAX - 1 ||
            vfs_write_fd(fd, "ab", 2) != 1 || vfs_write_fd(fd, "b", 1) != OS32_ERR_OVERFLOW ||
            vfs_tell(fd) != S32_MAX, "short legacy write");
    FAIL_IF(vfs_seek64(fd, 1, SEEK_CUR, &pos) != OS32_ERR_OVERFLOW ||
            vfs_tell(fd) != S32_MAX, "legacy seek limit");
    vfs_close(fd);
    length = BIG;
    fd = vfs_open("/x", KAPI_O_LARGEFILE);
    OS32_Off64 off = {(u32)BIG, 1}, result;
    FAIL_IF(fd < 0 || vfs_lseek64(fd, &off, SEEK_SET, &result) ||
            result.hi != 1 || result.lo != off.lo, "position above 4 GiB");
    FAIL_IF(vfs_seek64(fd, -1, SEEK_CUR, &pos) || pos != BIG - 1 ||
            vfs_seek64(fd, (i64)(1ULL << 63), SEEK_END, &pos) != VFS_ERR_INVAL ||
            vfs_seek64(fd, maximum + 1, SEEK_SET, &pos) != OS32_ERR_OVERFLOW ||
            vfs_seek64(fd, 0, 99, &pos) != VFS_ERR_INVAL ||
            vfs_seek(fd, 0, SEEK_END) != OS32_ERR_OVERFLOW ||
            vfs_seek64(fd, 0, SEEK_CUR, &pos) || pos != BIG - 1, "failed seek moved position");
    vfs_close(fd);
    FAIL_IF(fd_redirect_to_file(0, "/x", FD_REDIR_READ) ||
            vfs_lseek64(0, &off, SEEK_SET, &result) || result.hi != 1 ||
            result.lo != off.lo, "redirected input seek");
    fd_redirect_reset(0);
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND) ||
            vfs_fstat64(1, &st, sizeof(st)) || st.st_size_hi != 1 ||
            vfs_fstat(1, &old) != OS32_ERR_OVERFLOW ||
            vfs_write_fd(1, "x", 1) != 1 || last_write != BIG, "append position");
    fd_redirect_reset(1);
    fail_append = 2;
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND) != OS32_ERR_OVERFLOW ||
            fd_is_redirected(1) || writes != 2 || vfs_fd_mount_busy(&length, 0),
            "failed append retained descriptor");
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND), "redirect reopen");
    write_result = OS32_ERR_ROFS;
    FAIL_IF(vfs_write_fd(1, "x", 1) != OS32_ERR_ROFS, "redirect return");
    write_result = OS32_ERR_IO;
    FAIL_IF(vfs_write_fd(1, "x", 1) != OS32_ERR_IO, "redirect second return");
    write_result = 0;
    FAIL_IF(vfs_write_fd(1, "x", 1) != 1 ||
            vfs_write_fd(1, "", 0) != OS32_ERR_ROFS, "redirect first error");
    fd_redirect_reset(1);
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND) ||
            vfs_write_fd(1, "", 0), "redirect reset");
    write_result = 1;
    FAIL_IF(vfs_write_fd(1, "xx", 2) != 1 ||
            vfs_write_fd(1, "", 0) != OS32_ERR_NOSPC, "redirect short write");
    fd_redirect_reset(1);
    return 0;
}
