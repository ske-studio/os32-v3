#define SFS_WIDE_MODEL
#include "lan_bulk_vfs_host.c"
#include "fail.h"

#define STEP (1u << 31)
#define CHUNK 65536
#define TOP (1ULL << 32)
#define LENGTH (TOP + 2 * CHUNK)
static int narrow, listed, timeout = 1;

void console_write(const char *buf, u32 size, u8 color) { FAIL("console"); }
int fd_redirect_write(int fd, const void *buf, u32 size) { FAIL("redirect"); }

int sfs_request_deadline(u8 op, const void *in, u16 n, struct SfsReply *out, u32 deadline)
{
    if (timeout) return OS32_ERR_HOSTDOWN;
    if (narrow) {
        FAIL_IF(op != SFS_T_STAT64 || n != 2, "narrow host");
        sfs_put32(out->data, OS32_ERR_INVAL);
        out->length = 4;
        return 0;
    }
    u32 msg[] = { 100, op, n };
    transfer(1, msg, sizeof(msg));
    transfer(1, (void *)in, n);
    u32 len;
    transfer(0, &len, sizeof(len));
    FAIL_IF(len > out->capacity, "metadata size");
    transfer(0, out->data, len);
    out->length = len;
    return 0;
}

static void entry(const VfsDirEntry *e, void *ctx)
{
    listed += e->size_hi[0] == 1 && e->size == 2 * CHUNK;
}

/* Move both ends over the sparse middle, or advance the host clock. */
static void advance(u32 skip)
{
    u32 msg[] = { 101, skip };
    transfer(1, msg, sizeof(msg));
    if (skip) {
        xs.pos_rx = xs.pos_app = xs.grant = skip;
        xs.pf_head = xs.pf_len = 0;
    }
}

void _start(void)
{
    link_init(local);
    link_sess = 4;
    link_epoch = 7;
    link_state = LINK_S_UP;
    kmemcpy(link_peer_mac, peer, 6);
    client.io = &clock_io;
    VfsOps *ops = serialfs_get_ops();
    VfsStat st;
    u64 limit;
    FAIL_IF(ops->limit(&client, &limit) != OS32_ERR_HOSTDOWN || client.wide, "probe timeout");
    timeout = 0;
    FAIL_IF(ops->stat(&client, "/x", &st) || st.st_size != LENGTH, "stat size");
    FAIL_IF(ops->list_dir(&client, "/", entry, 0, 0) || listed != 1, "list size");
    VfsFile *f = &open_files[VFS_FIRST_FILE_FD];
    *f = (VfsFile){ .ops = ops, .fs_ctx = &client, .path = "/x", .in_use = 1, .large = 1 };
    int created;
    FAIL_IF(vfs_fd_limit(f, &limit) ||
            vfs_open_probe(ops, &client, "/x", "/x", O_RDONLY, limit, &f->size, &created),
            "open wide");
    for (int i = 0; i < 2; i++) {
        u32 rid = xs.rid;
        advance(STEP - CHUNK);
        f->offset = (u64)i * STEP + STEP - CHUNK;
        FAIL_IF(vfs_read_fd(VFS_FIRST_FILE_FD, data, CHUNK) != CHUNK ||
                xs.rid != rid || data[0] != 1 + 2*i, "before boundary");
        FAIL_IF(vfs_read_fd(VFS_FIRST_FILE_FD, data, CHUNK) != CHUNK ||
                xs.rid != rid + 1 || data[0] != 2 + 2*i, "data above 4 GiB");
    }
    advance(0);
    u32 rid = xs.rid;
    FAIL_IF(vfs_read_fd(VFS_FIRST_FILE_FD, data, CHUNK) != CHUNK ||
            data[0] != 5 || xs.rid != rid + 1, "stale read");
    f->mode = O_RDWR;
    FAIL_IF(vfs_write_fd(VFS_FIRST_FILE_FD, "A", 1) != 1, "write count");
    rid = xs.rid;
    advance(0);
    FAIL_IF(vfs_write_fd(VFS_FIRST_FILE_FD, "B", 1) != 1 ||
            xs.rid != rid + 1, "stale write");
    narrow = 1;
    client.wide = 0;
    FAIL_IF(vfs_fd_limit(f, &limit) || limit != U32_MAX ||
            vfs_open_probe(ops, &client, "/x", "/x", O_RDONLY, limit, &f->size, &created)
            != OS32_ERR_OVERFLOW || xs.wide, "narrow host");
    u32 end[] = { U32_MAX, 0 };
    transfer(1, end, sizeof(end));
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
}
