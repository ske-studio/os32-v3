/* Run the foreground UART lifecycle against an in-memory RPC peer. */
#include "serialfs/serialfs.h"
#include "serialfs/sfs_lan.h"
#include "sys/net/nic.h"
#include "loop_contract.h"
#include "kstring.h"
#include "ext2.h"

int port_is_initialized(void) { return 1; }
int sysconfig_get_int(const char *path, const char *key, int def) { return 0; }
int sysconfig_get_str(const char *path, const char *key, char *out, int cap)
{
    out[0] = 0;
    return 0;
}
int port_get_status(u32 *mode, u32 *baud, u32 *fifo) { *baud = 115200; return 0; }
void port_gate_set(int on) {}
u32 port_hold_take(u8 *buf, u32 max) { return 0; }
u32 port_hold_dropped(void) { return 0; }
int sfs_client_quiesce(SfsClient *c, u32 quiet, u32 max) { return 1; }
const SfsIo sfs_link_io = {0};
const struct SfsBulkOps sfs_bulk_ops = {0};
int sfs_link_describe(void *ctx, struct SfsTransportInfo *out) { __builtin_trap(); }
void sfs_link_poll(void) { __builtin_trap(); }
int sfs_persistent_start(const struct SfsPersistentConfig *cfg) { __builtin_trap(); }
int serialfs_session_begin(void) { __builtin_trap(); }
int idle_work_register(void (*fn)(void)) { __builtin_trap(); }
int net_start(const char *name, const u8 peer[6]) { __builtin_trap(); }
void net_unbind(void) { __builtin_trap(); }

void sfs_client_init(SfsClient *c, const SfsIo *io, void *ctx, u32 baud)
{
    kmemset(c, 0, sizeof(*c));
    c->max_payload = SFS_MAX_PAYLOAD;
    c->io = io;
    c->ctx = ctx;
}
int sfs_client_hello(SfsClient *c, u32 nonce) { c->sid = 1; return 0; }
int sfs_client_oneway(SfsClient *c, u8 type, const u8 *pl, u16 len)
{
    return type == SFS_T_BYE ? 0 : -1;
}
const struct SfsBulkOps *sfs_persistent_bulk(void) { return 0; }
const SfsClient *sfs_persistent_client(void) { return 0; }

static unsigned calls;
static u8 image[320 * 512];
static int fail_super_write;
extern int discard_messages;
extern int shell_loop_remove(void);
int sfs_client_call(SfsClient *c, u8 type, const u8 *pl, u16 len,
                    const u8 **resp, u16 *rlen)
{
    static u8 reply[SFS_LAN_MAX_PAYLOAD];
    calls++;
    if (!c->io) __builtin_trap();
    kmemset(reply, 0, sizeof(reply));
    *resp = reply;
    if (type == SFS_T_STAT64) {
        sfs_put32(reply, OS32_ERR_INVAL);
        *rlen = SFS_STATUS_LEN;
    } else if (type == SFS_T_STAT) {
        reply[SFS_STATUS_LEN] = SFS_KIND_FILE;
        sfs_put32(reply + SFS_STATUS_LEN + 1, 163840);
        *rlen = SFS_STATUS_LEN + SFS_STAT_RSP_LEN;
    } else if (type == SFS_T_READ) {
        u16 count = sfs_get16(pl + SFS_READ_COUNT_OFF);
        if (count > sizeof(reply) - SFS_STATUS_LEN) return -1;
        u32 offset = sfs_get32(pl);
        if (offset > sizeof(image) - count) return -1;
        kmemcpy(reply + SFS_STATUS_LEN, image + offset, count);
        sfs_put32(reply, count);
        *rlen = SFS_STATUS_LEN + count;
    } else if (type == SFS_T_WRITE) {
        unsigned header = SFS_WRITE_HDR_LEN + 1 + pl[SFS_WRITE_HDR_LEN];
        if (header > len) return -1;
        u32 offset = sfs_get32(pl);
        if (offset > sizeof(image) - (len - header)) return -1;
        if (fail_super_write && offset == EXT2_BLOCK_SIZE) {
            sfs_put32(reply, 0);
            *rlen = SFS_STATUS_LEN;
            return 0;
        }
        kmemcpy(image + offset, pl + header, len - header);
        sfs_put32(reply, len - header);
        *rlen = SFS_STATUS_LEN;
    } else {
        return -1;
    }
    return 0;
}

int probe_session(void)
{
    OS32_FsInfo info;
    u8 sector[512];
    if (serialfs_init() || sfs_session_fg.begin() ||
        vfs_fs_info("/host", 0, &info, sizeof(info)) || info.total_blocks ||
        loop_dev_attach("/host/a.img", 0) ||
        loop_dev_read_lba(0, 0, 1, sector) ||
        loop_dev_write_lba(0, 0, 1, sector)) return 22;
    if (ext2_format(OS32_DRV_LOOP(0), 320) || vfs_mount("/lo0", "lo0", "ext2") ||
        vfs_write("/hd0/replacement.img", image, sizeof(image)) < 0) return 28;
    fail_super_write = 1;
    if (vfs_write("/lo0/dirty", "x", 1) >= 0 ||
        vfs_umount_checked("/lo0") != VFS_ERR_IO || !vfs_is_mounted("/lo0") ||
        discard_messages) return 29;
    if (sfs_session_fg.end(0) || vfs_is_mounted("/host") ||
        serialfs_is_mounted()) return 23;
    for (int session = 0; session < 2; session++) {
        unsigned before = calls;
        if (loop_dev_read_lba(0, 0, 1, sector) >= 0 ||
            loop_dev_write_lba(0, 0, 1, sector) >= 0 || calls != before) return 24;
        if (session == 0 && sfs_session_fg.begin()) return 25;
    }
    if (shell_loop_remove() || discard_messages != 1) return 30;
    if (loop_dev_attach("/hd0/replacement.img", 0) ||
        vfs_mount("/lo0", "lo0", "ext2") || shell_loop_remove()) return 31;
    return sfs_session_fg.end(0) ? 25 : 0;
}
