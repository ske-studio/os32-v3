/* LAN_BULK 8b. Real foreground link, virtual 1 ms NIC and SFS peer. */
#define BULK_VFS_MODEL
#define SFS_SCOPE_MODEL
#include "lan_bulk_link_host.c"
#include "sys/fs/serialfs/serialfs.h"
#include "sys/fs/vfs_device.h"
#include "sys/fs/vfs_fd.c"
#include "sys/platform/pc98/platform_osri.h"
#include "sysconfig.h"
#include "config.h"
#include "dev.h"

static int model_netcd;
static int online, hellos, sends, windows;
static u32 window_rid;
static u8 bound, reply[64];
static u32 last_nonce;
static u32 pending_len, pending_rid, generation = 1;
static void (*poll_io)(void);

int sysconfig_get_int(const char *path, const char *key, int def)
{
    return !kstrcmp(path, SYS_SYSTEM_CFG) || model_netcd;
}
int sysconfig_get_str(const char *path, const char *key, char *out, int cap)
{
    kstrncpy(out, !kstrcmp(path, SYS_SYSTEM_CFG) ? "02:00:00:00:00:01" : "02:00:00:00:00:02", cap);
    return 17;
}
int net_start(const char *name, const u8 mac[6]) { bound = mac ? mac[5] : 0; return 0; }
void net_unbind(void) {}
const char *net_nic_name(void) { return "model"; }
int idle_work_register(void (*fn)(void)) { poll_io = fn; return !serialfs_is_mounted(); }
void host_alive_snapshot(struct HostAlive *out)
{
    *out = (struct HostAlive){ .valid = 1, .observation = generation, .host_generation = generation };
}
void boot_token_get(u8 out[16]) { kmemset(out, 0, 16); }
Device *dev_find(const char *name) { return 0; }
int fd_is_redirected(int fd) { return 0; }
int fd_redirect_read(int fd, void *p, u32 n) { return -1; }
struct VfsStdinRead *exec_stdin_state(void) { return 0; }
int input_getchar_kapi(void) { return -1; }
static int drops;
static void drop(void) { drops++; link_xs_drop(); }
const struct SfsBulkOps sfs_bulk_ops = { .drop = drop };

static void receive(u8 op, u8 flags, u32 rid, const u8 *body, u32 n)
{
    u8 *h = frame + ETH_HLEN;
    kmemcpy(frame, local, 6);
    kmemcpy(frame + 6, peer, 6);
    frame[ETH_TYPE_OFF] = LINK_ETHERTYPE >> 8;
    frame[ETH_TYPE_OFF + 1] = LINK_ETHERTYPE & 255;
    kmemset(h, 0, LINK_HDR_LEN);
    h[LINK_OFF_OP] = op;
    h[LINK_OFF_FLAGS] = flags;
    le_write16(h + LINK_OFF_SESS, link_sess);
    le_write16(h + LINK_OFF_EPOCH, link_epoch);
    le_write32(h + LINK_OFF_RID, rid);
    le_write32(h + LINK_OFF_SEQ, 1);
    le_write16(h + LINK_OFF_LENGTH, n);
    if (n) kmemcpy(h + LINK_HDR_LEN, body, n);
    queued = ETH_HLEN + LINK_HDR_LEN + n;
}

int net_tx(const void *p, u32 len)
{
    const u8 *h = (const u8 *)p + ETH_HLEN;
    u32 rid = le_read32(h + LINK_OFF_RID);
    sends++;
    if (!online || link_sess != generation) return 0;
    switch (h[LINK_OFF_OP]) {
    case LINK_OP_WINDOW:
        windows++;
        window_rid = rid;
        break;
    case LINK_OP_REQUEST: receive(LINK_OP_ACK, 0, rid, 0, 0); break;
    case LINK_OP_RELEASE: receive(LINK_OP_ACK, LINK_F_RELACK, rid, 0, 0); break;
    case LINK_OP_WDATA: {
        const u8 *req = h + LINK_HDR_LEN;
        u8 body[32] = {0};
        u8 type = req[SFS_OFF_TYPE];
        u32 size;
        if (type == SFS_T_HELLO) {
            u32 nonce = sfs_get32(req + SFS_HDR_LEN + SFS_HELLO_REQ_NONCE);
            if (nonce != last_nonce) hellos++;
            last_nonce = nonce;
            sfs_put16(body + SFS_HELLO_RSP_VER, SFS_VERSION);
            sfs_put16(body + SFS_HELLO_RSP_MAX, SFS_LAN_MAX_PAYLOAD);
            sfs_put32(body + SFS_HELLO_RSP_NONCE,
                      sfs_get32(req + SFS_HDR_LEN + SFS_HELLO_REQ_NONCE));
            size = SFS_HELLO_RSP_LEN;
        } else if (type == SFS_T_STAT64) {
            sfs_put32(body, OS32_ERR_INVAL);
            size = SFS_STATUS_LEN;
        } else {
            body[SFS_STATUS_LEN] = SFS_KIND_FILE;
            sfs_put32(body + SFS_STATUS_LEN + 1, 1);
            size = SFS_STATUS_LEN + SFS_STAT_RSP_LEN;
        }
        pending_rid = rid;
        pending_len = sfs_encode(reply, type | SFS_T_RESP, 7, sfs_get16(req + SFS_OFF_SEQ), body, size);
        u8 status[LINK_RESP_LEN] = {0};
        le_write16(status, 200);
        le_write32(status + LINK_RESPONSE_LENGTH_OFF, pending_len);
        receive(LINK_OP_RESPONSE, 0, pending_rid, status, sizeof(status));
        break;
    }
    }
    return 0;
}

void idle_wait_step(void)
{
    us += 1000;
    if (online && link_state == LINK_S_SYN) {
        link_sess = generation;
        link_epoch = 1;
        link_hello_ok = 1;
        link_state = LINK_S_UP;
        link_hs_due = 0;
        kmemcpy(link_peer_mac, peer, 6);
    }
    if (!queued && pending_len) {
        receive(LINK_OP_DATA, 0, pending_rid, reply, pending_len);
        pending_len = 0;
    }
    link_dispatch_fg(1);
    poll_io();
}

#include "fail.h"

static void overlap(void)
{
    const u8 *out;
    enum { RESUME, CANCEL, EXIT, LARGE };
    us += 31000000;  /* Next SFS access must renew the session. */
    for (int mode = RESUME; mode <= LARGE; mode++) {
        for (int i = 0; i < 10; i++) idle_wait_step();
        i32 h = link_host_open("RSH READY", 9, 1);
        FAIL_IF(h < 0, "ready open");
        idle_wait_step();
        idle_wait_step();
        u8 status[LINK_RESP_LEN] = {0};
        le_write16(status, 200);
        le_write32(status + LINK_RESPONSE_LENGTH_OFF, mode == LARGE ? LINK_MAX_PAYLOAD + 1 : 3);
        receive(LINK_OP_RESPONSE, 0, link_h[h].rid, status, sizeof(status));
        idle_wait_step();
        FAIL_IF(link_host_read_stage(h, 1, &out, 1) != OS32_ERR_AGAIN, "ready wait");
        receive(LINK_OP_DATA, 0, link_h[h].rid, (const u8 *)"abc", mode == LARGE ? 1 : 3);
        idle_wait_step();
        if (mode == LARGE) link_dispatch_fg(1);  /* Finish ACK and reduced WINDOW before reading. */
        int before_windows = windows;
        FAIL_IF(link_host_read_stage(h, 1, &out, 1) != 1 || *out != 'a', "ready first");
        if (mode == RESUME) {
            int before = hellos;
            u32 start = us;
            int rc = sfs_ensure_session(link_platform_now() + 100);
            FAIL_IF(rc == OS32_ERR_HOSTDOWN, "HELLO HOSTDOWN");
            FAIL_IF(rc || hellos != before + 1 || us - start >= 1000000, "HELLO deadline");
            FAIL_IF(link_host_read_stage(h, 4, &out, 1) != 2 ||
                    out[0] != 'b' || out[1] != 'c', "ready rest");
        }
        if (mode == LARGE) {
            /* Reading the only buffered byte frees a full page of credit. */
            FAIL_IF(windows != before_windows + 1 || window_rid != link_h[h].rid,
                    "large first WINDOW");
            static const u8 tail[LINK_MAX_PAYLOAD] = {'b', 'c', 42};
            receive(LINK_OP_DATA, 0, link_h[h].rid, tail, sizeof(tail));
            le_write32(frame + ETH_HLEN + LINK_OFF_SEQ, 2);
            idle_wait_step();
            FAIL_IF(link_host_read_stage(h, LINK_MAX_PAYLOAD, &out, 1) != LINK_MAX_PAYLOAD ||
                    out[0] != 'b' || out[1] != 'c' || out[2] != 42, "large rest");
            FAIL_IF(link_host_read_stage(h, 1, &out, 1), "large end");
        }
        if (mode == EXIT) link_host_owner_exit(1);
        else FAIL_IF(link_host_close(h, 1), "ready close");
        FAIL_IF(link_host_owner_holds(1) || link_ring_owner >= 0, "ready leak");
    }
}

int probe(void)
{
    static const struct vfs_device_name lan = {"LAN", VFS_NAME_EXACT, VFS_DEV_SERIAL, 0, 1};
    OS32_Stat st;
    vfs_device_names_register(&lan, 1);
    link_init(local);
    if (serialfs_init() || pc98_sfs_start() || bound != (model_netcd ? 2 : 1) || sends || !poll_io ||
        platform_osri_mount_busy() || pc98_sfs_start() != OS32_ERR_BUSY) return 1;
    if (sfs_persistent_scope_begin_owned(1) != OS32_ERR_HOSTDOWN || us != 2000000) return 2;
    online = 1;
    if (sfs_persistent_scope_begin_owned(1) || sfs_persistent_scope_end_owned(1, 0)) return 3;
    if (kstrcmp(vfs_devname("/host"), "LAN")) return 10;
    drops = 0;
    if (sfs_persistent_scope_begin_owned(1) || hellos != 2 ||
        sfs_persistent_scope_end_owned(1, 0)) return 8;
    if (!drops) return 9;
    if (vfs_stat("/host/x", &st) || st.st_size != 1) return 4;
    open_files[VFS_FIRST_FILE_FD] = (VfsFile){ .in_use = 1, .ops = serialfs_get_ops(),
        .fs_ctx = (void *)sfs_persistent_client(), .path = "/x", .size = 1,
        .resource_generation = sfs_persistent_generation() };
    /* Deliver the previous RELEASE and its ACK before rebooting the peer. */
    for (int i = 0; i < 10; i++) idle_wait_step();
    /* Open on the next tick so CALL expires before link silence. */
    while (us % 10000 != 9000) idle_wait_step();
    generation++;
    u32 start = us;
    if (sfs_persistent_scope_begin_owned(1) || us - start >= 2000000 || hellos != 3) return 5;
    if (vfs_stat("/host/x", &st) || st.st_size != 1) return 6;
    u8 byte;
    if (vfs_read_fd(VFS_FIRST_FILE_FD, &byte, 1) != OS32_ERR_STALE) return 7;
    overlap();
    return 0;
}

void run(int argc)
{
    model_netcd = argc == 2;
    int rc = probe();
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
}

__asm__(".global _start\n_start: call run");
