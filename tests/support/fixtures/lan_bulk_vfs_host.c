/* Exercise a pre-opened FD and the four SerialFS operations. */
#define BULK_VFS_MODEL
#include "lan_bulk_link_host.c"
#include "sys/fs/vfs_fd.c"
#include "sys/fs/serialfs/serialfs.h"

static SfsClient client;
static u32 backlog, waits, bad_wait, turns;
static u8 data[100000];
static u32 now(void *ctx) { return link_platform_now(); }
static const SfsIo clock_io = { .now = now };

const SfsClient *sfs_persistent_client(void) { return &client; }
const struct SfsBulkOps *sfs_persistent_bulk(void) { return &sfs_bulk_ops; }
u32 sfs_persistent_generation(void) { return 0; }
int sfs_ensure_session(u32 deadline) { return 0; }
int sfs_request_deadline(u8 op, const void *in, u16 n, struct SfsReply *out, u32 deadline)
{ return OS32_ERR_IO; }
void vfs_resource_stale_mount(void *ctx) {}
int sfs_client_call(SfsClient *c, u8 type, const u8 *p, u16 n, const u8 **r, u16 *len)
{ return OS32_ERR_IO; }
int fd_is_redirected(int fd) { return 0; }
int fd_redirect_read(int fd, void *p, u32 n) { return -1; }
struct VfsStdinRead *exec_stdin_state(void) { return 0; }
int input_getchar_kapi(void) { return -1; }

int progress_fg(struct io_slice *slice)
{
    u32 step[] = { 0, us }, in[4];
    transfer(1, step, sizeof(step));
    transfer(0, in, sizeof(in));
    backlog = in[3];
    if (in[0]) {
        enqueue(in[0], in[1], in[2]);
        frame[ETH_HLEN + LINK_OFF_FLAGS] = in[0] == LINK_OP_ACK ? LINK_F_RELACK : 0;
    }
    link_dispatch_fg(1);
    turns++;
    us += 1000;
    return IO_MORE;
}

int net_link_backlog(void) { return backlog; }
void idle_wait_step(void) { waits++; bad_wait += backlog; }

void _start(void)
{
    link_init(local);
    link_sess = 4;
    link_epoch = 7;
    link_hs_due = 0;
    kmemcpy(link_peer_mac, peer, 6);
    VfsOps *ops = serialfs_get_ops();
    client.io = &clock_io;
    for (;;) {
        u32 in[3];
        transfer(0, in, sizeof(in));
        u32 cmd = in[0], size = in[1], off = in[2];
        waits = bad_wait = turns = 0;
        model_if = cmd != 'i';
        link_state = cmd == 'd' ? LINK_S_DOWN : LINK_S_UP;
        int rc;
        if (cmd == 'p') {
            /* Reuse the destination after read returned, then deliver the old DATA. */
            data[1024] = 0xa5;
            progress_fg(0);
            rc = data[1024] == 0xa5 ? 0 : -1;
        } else if (cmd == 'w' || cmd == 'a') {
            transfer(0, data, size);
            rc = cmd == 'w' ? ops->write_file(&client, "x", data, size)
                            : ops->write_stream(&client, "x", data, size, off);
        } else if (cmd == 'f') {
            open_files[VFS_FIRST_FILE_FD] = (VfsFile){
                .in_use = 1, .ops = ops, .fs_ctx = &client, .path = "x", .size = size };
            rc = vfs_read_fd(VFS_FIRST_FILE_FD, data, size);
        } else {
            rc = cmd == 'r' ? ops->read_file(&client, "x", data, size)
                            : ops->read_stream(&client, "x", data, size, off);
        }
        u32 result[] = { U32_MAX, rc, waits, bad_wait, turns };
        transfer(1, result, sizeof(result));
        if (rc > 0 && cmd != 'w' && cmd != 'a') transfer(1, data, rc);
    }
}
