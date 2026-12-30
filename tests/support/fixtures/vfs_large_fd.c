#include "fail.h"
#include "userland/lib/rt/decimal64.h"
#include "sys/fs/vfs.c"
#include "sys/fs/fd_redirect.h"
#include "sys/dev/hostdrv/hostdrv_stat_rules.inc"
#include "sys/kern/exec/ring3_ls.c"

#include "sys/kern/mm/pgalloc.h"
#include "memmap.h"

static u8 blocks[2][65536] __attribute__((aligned(65536)));
static int allocated;

u32 pgalloc_free_pages(void) { return 2048; }
u32 pgalloc_alloc_phys(u32 owner, int n)
{
    FAIL_IF(owner != LEDGER_OWNER_KERNEL || n != 16, "block allocation");
    for (int i = 0; i < 2; i++) {
        if (allocated & (1 << i)) continue;
        allocated |= 1 << i;
        return V2P(blocks[i]);
    }
    return 0;
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    int i = pfn == V2P(blocks[0]) / PAGE_SIZE ? 0 : 1;
    FAIL_IF(owner != LEDGER_OWNER_KERNEL || n != 16 || !(allocated & (1 << i)) ||
            pfn != V2P(blocks[i]) / PAGE_SIZE, "block release");
    allocated &= ~(1 << i);
    return 1;
}

/* 端末の読みは通らない。 */
int input_getchar_kapi(void) { __builtin_trap(); }
struct VfsStdinRead *exec_stdin_state(void) { __builtin_trap(); }

#define BIG ((5ULL << 30) + 17)
static u64 length, last_write, maximum;
static int truncations, writes, fail_append;
/* This fixture mounts only a synthetic non-USB filesystem. */
Device *dev_find(const char *name) { __builtin_trap(); }

int redir_access_capture(RedirAccess *out) { *out = (RedirAccess){0}; return 1; }
int redir_access_copy(const RedirAccess *a, u8 *base, u32 *pos, void *peer, u32 len, int write)
{
    for (u32 i = 0; i < len; i++) {
        if (write) base[*pos + i] = ((u8 *)peer)[i];
        else ((u8 *)peer)[i] = base[*pos + i];
    }
    *pos += len;
    return len;
}
void console_write(const char *buf, u32 size, u8 color) { __builtin_trap(); }
int redir_access_check(const RedirAccess *a, u32 va, u32 len, int write) { return 1; }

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
static const char *expected;
static int write_ino(void *ctx, u32 ino, const void *src, u32 n, u64 off)
{
    if (expected)
        FAIL_IF(n != 2 || memcmp(src, expected, n), "shared output order");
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

static void nested_redirects(void)
{
    FdRedirectState parked;
    u8 buf[8] = {0};
    length = write_result = 0;
    res_owner_set(1);
    int before_lines = writes;
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND), "open lines");
    for (int i = 0; i < 1000; i++)
        FAIL_IF(vfs_write_fd(1, "line\n", 5) != 5, "line write");
    fd_redirect_reset(1);
    FAIL_IF(writes != before_lines + 1 || allocated, "line batching");

    expected = "ab";
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND) || fd_redirect_push(2, 1) ||
            fd_redirect_write(1, "a", 1) != 1 ||
            fd_redirect_write(2, "b", 1) != 1 || fd_redirect_write(1, "", 0) ||
            last_write || writes != before_lines + 2, "shared position");
    expected = 0;
    fd_redirect_reset(2);
    FAIL_IF(!vfs_fd_mount_busy(&length, 0) ||
            fd_redirect_write(1, "c", 1) != 1 || fd_redirect_write(1, "", 0) ||
            last_write != 2, "shared target closed early");
    FAIL_IF(fd_redirect_push(1, 1) || fd_redirect_to_file(1, "/y", FD_REDIR_APPEND) ||
            fd_redirect_write(1, "d", 1) != 1 ||
            fd_redirect_write(1, "", 0) || last_write, "nested open");
    fd_redirect_reset(1);
    FAIL_IF(fd_redirect_write(1, "e", 1) != 1 ||
            fd_redirect_write(1, "", 0) || last_write != 3, "nested restore");
    FAIL_IF(fd_redirect_push(2, 1), "share again");
    write_result = OS32_ERR_IO;
    FAIL_IF(fd_redirect_write(2, "f", 1) != 1 ||
            fd_redirect_write(1, "", 0) != OS32_ERR_IO ||
            fd_redirect_write(2, "", 0) != OS32_ERR_IO, "shared error");
    write_result = 0;
    FAIL_IF(fd_redirect_to_buffer(1, buf, sizeof(buf), 0) ||
            fd_redirect_write(2, "g", 1) != 1 ||
            fd_redirect_write(2, "", 0) != OS32_ERR_IO || last_write != 4, "shared replacement");
    fd_redirect_reset(2);
    FAIL_IF(vfs_fd_mount_busy(&length, 0), "last reference retained");
    FAIL_IF(fd_redirect_push(2, 1) || fd_redirect_write(1, "a", 1) != 1 ||
            fd_redirect_write(2, "b", 1) != 1 || fd_redirect_get_buf_len(1) != 2 ||
            buf[0] != 'a' || buf[1] != 'b', "shared pipe");
    fd_redirect_reset(2);
    FAIL_IF(fd_redirect_push(-1, 1) != OS32_ERR_INVAL ||
            fd_redirect_push(3, 1) != OS32_ERR_INVAL ||
            fd_redirect_push(1, -1) != OS32_ERR_INVAL ||
            fd_redirect_push(1, 3) != OS32_ERR_INVAL, "invalid push");
    for (int i = 0; i < FD_REDIRECT_NEST; i++)
        FAIL_IF(fd_redirect_push(1, 1), "push limit");
    FAIL_IF(fd_redirect_push(1, 0) != OS32_ERR_FULL ||
            fd_redirect_get_buf_len(1) != 2, "depth overflow");
    for (int i = 0; i < FD_REDIRECT_NEST; i++) {
        fd_redirect_reset(1);
        FAIL_IF(fd_redirect_get_buf_len(1) != 2, "depth changed");
    }
    FAIL_IF(fd_redirect_push(1, 1), "parent push");
    res_owner_set(2);
    for (int i = 0; i < 2; i++)
        FAIL_IF(fd_redirect_push(1, 1) || fd_redirect_to_file(1, "/x", FD_REDIR_APPEND),
                "child push");
    fd_redirect_reset_owned(2);
    res_owner_set(1);
    fd_redirect_save(&parked);
    FAIL_IF(fd_is_redirected(1) || !fd_redirect_state_active(&parked, 1), "park");
    fd_redirect_restore(&parked);
    fd_redirect_clear_state(&parked);
    FAIL_IF(fd_redirect_write(1, "c", 1) != 1 || buf[2] != 'c', "resume");
    fd_redirect_reset(1);
    FAIL_IF(fd_redirect_get_buf_len(1) != 3, "parent depth");
    length = BIG;
    for (int i = 1; i <= 2; i++) {
        fail_append = i;
        FAIL_IF(fd_redirect_push(1, 1) ||
                fd_redirect_to_file(1, "/x", FD_REDIR_APPEND) != OS32_ERR_OVERFLOW ||
                fd_is_redirected(1), "open or seek failure");
        fd_redirect_reset(1);
        FAIL_IF(fd_redirect_get_buf_len(1) != 3, "restore after failure");
    }
    fd_redirect_reset(1);

    static u8 data[65552], out[sizeof(data)];
    for (u32 i = 0; i < sizeof(data); i++) data[i] = i ^ (i >> 8);
    FAIL_IF(fd_redirect_to_buffer(1, buf, sizeof(buf), 0) ||
            fd_redirect_write(1, data, sizeof(data)) != sizeof(data) ||
            fd_redirect_push(0, 1), "pipe overflow");
    fd_redirect_reset(1);
    for (u32 pos = 0; pos < sizeof(out); ) {
        int n = fd_redirect_read(0, out + pos, sizeof(out) - pos);
        FAIL_IF(n <= 0, "short pipe");
        for (int i = 0; i < n; i++)
            FAIL_IF(out[pos + i] != data[pos + i], "pipe order");
        pos += n;
    }
    FAIL_IF(fd_redirect_read(0, out, 1) || allocated, "pipe end");
    fd_redirect_reset(0);

    for (int pass = 0; pass < 2; pass++) {
        for (int i = 0; i < FD_REDIRECT_NEST; i++)
            FAIL_IF(fd_redirect_push(1, 1) || fd_redirect_to_file(1, "/x", FD_REDIR_APPEND),
                    "target reuse");
        int before = truncations;
        FAIL_IF(fd_redirect_to_file(2, "/x", FD_REDIR_WRITE) != OS32_ERR_FULL ||
                truncations != before, "full targets opened file");
        int before_park = writes;
        FAIL_IF(vfs_write_fd(1, "end", 3) != 3, "park write");
        fd_redirect_save(&parked);
        fd_redirect_reset_owned(1);
        FAIL_IF(!vfs_fd_mount_busy(&length, 0), "park closed file");
        vfs_close_owned(1);
        fd_redirect_clear_state(&parked);
        FAIL_IF(writes != before_park + 1 || allocated, "park flush");
        FAIL_IF(vfs_fd_mount_busy(&length, 0), "owner cleanup");
    }
}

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
            vfs_write_fd(1, "x", 1) != 1 || vfs_fstat64(1, &st, sizeof(st)) || last_write != BIG, "append position");
    fd_redirect_reset(1);
    fail_append = 2;
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND) != OS32_ERR_OVERFLOW ||
            fd_is_redirected(1) || writes != 2 || vfs_fd_mount_busy(&length, 0),
            "failed append retained descriptor");
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND), "redirect reopen");
    static u8 direct[65536];
    write_result = OS32_ERR_ROFS;
    FAIL_IF(vfs_write_fd(1, direct, sizeof(direct)) != OS32_ERR_ROFS, "redirect return");
    write_result = OS32_ERR_IO;
    FAIL_IF(vfs_write_fd(1, direct, sizeof(direct)) != OS32_ERR_IO, "redirect second return");
    write_result = 0;
    FAIL_IF(vfs_write_fd(1, "x", 1) != 1 ||
            vfs_write_fd(1, "", 0) != OS32_ERR_ROFS, "redirect first error");
    fd_redirect_reset(1);
    FAIL_IF(fd_redirect_to_file(1, "/x", FD_REDIR_APPEND) ||
            vfs_write_fd(1, "", 0), "redirect reset");
    write_result = 1;
    FAIL_IF(vfs_write_fd(1, "xx", 2) != 2 ||
            vfs_write_fd(1, "", 0) != OS32_ERR_NOSPC, "redirect short write");
    fd_redirect_reset(1);
    nested_redirects();
    return 0;
}
