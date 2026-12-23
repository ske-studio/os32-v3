/* LAN_OPERATOR_DESIGN §5: one deferred SFS CALL, one absolute deadline.
 * SfsClient's retries must never allocate a second link request for this frame.
 * PLN1 keeps its independent transport in hostfs_io.c. */
#include <stdbool.h>
#include "serialfs.h"
#include "sys/net/link.h"
#include "sys/net/nic.h"
#include "kstring.h"
#include "sys/fs/serialfs/sfs_lan.h"
#include "platform_host.h"
#include "sys/hal/net/link_platform.h"
#include "sys/kern/idle_work.h"
#include "sys/kern/irq/irq.h"
#include "io.h"
#include "os32_kapi_shared.h"

static u8 rx[SFS_BUFFER_FRAME];
static u32 rx_pos, rx_end;
static u8 tx[SFS_BUFFER_FRAME], response[SFS_BUFFER_FRAME];
static u32 tx_len, written, received, length, until;
static i32 handle = -1;
static int pending, result;
/* The saved tx/deadline owns the unread RX only after its READ installed it. */
static bool owns_rx;

enum { HFS_OPEN, HFS_WRITE, HFS_STATUS, HFS_READ };
static int phase;

static u32 sfs_link_now(void *ctx)
{
    (void)ctx;
    return link_platform_now();
}
static int sfs_link_can_wait(void *ctx)
{
    (void)ctx;
    return kctx_irq_depth == 0 && _irq_enabled();
}

static int sfs_link_rx_frame(const u8 *frame, u32 len)
{
    u32 i, payload;
    if (rx_pos != rx_end || len < SFS_HDR_LEN + SFS_CRC_LEN ||
        len > sizeof(rx)) return -1;
    if (frame[0] != SFS_ENQ || frame[SFS_OFF_MAGIC1] != SFS_MAGIC1 ||
        frame[SFS_OFF_MAGIC2] != SFS_MAGIC2) return -1;
    payload = sfs_get16(frame + SFS_OFF_LEN);
    if (payload > SFS_LAN_MAX_PAYLOAD ||
        len != SFS_HDR_LEN + payload + SFS_CRC_LEN) return -1;
    if (sfs_crc32(frame + SFS_OFF_TYPE, len - SFS_PREAMBLE_LEN - SFS_CRC_LEN) !=
        sfs_get32(frame + len - SFS_CRC_LEN)) return -1;
    for (i = 0; i < len; ++i) rx[i] = frame[i];
    rx_pos = 0;
    rx_end = len;
    owns_rx = false;
    return 0;
}

static int sfs_link_get(void *ctx)
{
    (void)ctx;
    return rx_pos < rx_end ? rx[rx_pos++] : -1;
}

static void finish(int rc)
{
    if (handle >= 0) (void)platform_host_close(handle, 0);
    handle = -1;
    pending = 0;
    result = rc;
}

/* Registered alongside the link foreground service, also used by SfsIo.idle. */
void sfs_link_poll(void)
{
    i32 rc;
    if (!pending || !sfs_link_can_wait(0)) return;
    if ((i32)(sfs_link_now(0) - until) >= 0) {
        finish(OS32_ERR_TIMEOUT);
        return;
    }
    switch (phase) {
    case HFS_OPEN: {
        char request[24] = "SFS CALL ";
        char digits[10];
        u32 n = tx_len, count = 0, pos = 9;
        do { digits[count++] = (char)('0' + n % 10); n /= 10; } while (n);
        while (count) request[pos++] = digits[--count];
        rc = platform_host_open(request, pos, 0);
        /* No WDATA has been sent: retry admission within the same deadline. */
        if (rc == OS32_ERR_AGAIN || rc == OS32_ERR_HOSTDOWN ||
            rc == OS32_ERR_FULL) return;
        if (rc < 0) { finish(rc); return; }
        handle = rc;
        phase = HFS_WRITE;
        return;
    }
    case HFS_WRITE:
        rc = platform_host_write(handle, tx + written, tx_len - written, 0);
        if (rc == OS32_ERR_AGAIN) return;
        /* Only an unsent body can be reopened without replaying a CALL. */
        if (rc == OS32_ERR_STALE && !written) {
            (void)platform_host_close(handle, 0);
            handle = -1;
            phase = HFS_OPEN;
            return;
        }
        if (rc <= 0 || (u32)rc > tx_len - written) { finish(-1); return; }
        written += (u32)rc;
        if (written == tx_len) phase = HFS_STATUS;
        return;
    case HFS_STATUS: {
        u32 status;
        rc = platform_host_status(handle, &status, &length, 0);
        if (rc == OS32_ERR_AGAIN) return;
        if (rc || status != 200 || length > sizeof(response)) { finish(-1); return; }
        /* BYE and other one-way frames complete with an empty 200. */
        if (!length) { finish(0); return; }
        phase = HFS_READ;
    }
        /* Taking the stream is what makes the link send WINDOW. */
        /* fall through */
    case HFS_READ: {
        const u8 *data;
        rc = platform_host_read_stage(handle, length - received, &data, 0);
        if (rc == OS32_ERR_AGAIN) return;
        if (rc <= 0 || (u32)rc > length - received) { finish(-1); return; }
        for (i32 i = 0; i < rc; ++i) response[received++] = data[i];
        if (received == length) {
            rc = sfs_link_rx_frame(response, length);
            owns_rx = rc == 0;
            finish(rc);
        }
        return;
    }
    }
}

static void sfs_link_idle(void *ctx)
{
    /* FG1 wait: progress work, keeping RX active for NET_RX_ACTIVE_MS.
     * Otherwise rest until an interrupt. IRQ context and EE=0 neither
     * poll nor sleep (sfs_link_can_wait). */
    if (!sfs_link_can_wait(ctx)) return;
    idle_wait_step();
}
static int same_frame(const u8 *buf, u32 n)
{
    if (n != tx_len) return 0;
    for (u32 i = 0; i < n; ++i)
        if (buf[i] != tx[i]) return 0;
    return 1;
}

static void sfs_link_cancel(void *ctx, const u8 *buf, u32 n, u32 deadline)
{
    (void)ctx;
    if (deadline != until || !same_frame(buf, n)) return;
    if (pending) finish(OS32_ERR_TIMEOUT);
    if (owns_rx) { /* unread reply of this exchange; a no-op once it was read to the end */
        rx_pos = rx_end;
        owns_rx = false;
    }
}

static int sfs_link_put_until(void *ctx, const u8 *buf, u32 n, u32 deadline)
{
    if (!sfs_link_can_wait(ctx)) return -1;
    if ((i32)(sfs_link_now(ctx) - deadline) >= 0) return OS32_ERR_TIMEOUT;
    if (!buf || !n || n > sizeof(tx)) return -1;
    /* Preserve both completed and failed identities: no reopen after lost reply.
     * A different sid/seq (or HELLO nonce) starts a genuinely new SFS frame. */
    if (same_frame(buf, n)) return result;
    if (pending) return -1;
    for (u32 i = 0; i < n; ++i) tx[i] = buf[i];
    owns_rx = false;
    tx_len = n;
    until = deadline;
    written = received = length = 0;
    phase = HFS_OPEN;
    pending = 1;
    result = 0;
    return 0;
}
static int sfs_link_put(void *ctx, const u8 *buf, u32 n)
{
    u32 deadline = sfs_link_now(ctx) + sfs_ms_ticks(SFS_LAN_PUT_MS);
    return sfs_link_put_until(ctx, buf, n, deadline) == 0 ? 0 : -1;
}
const SfsIo sfs_link_io = {
    sfs_link_put, sfs_link_get, sfs_link_now, sfs_link_idle,
    sfs_link_can_wait, sfs_link_put_until, sfs_link_cancel, 0
};

int sfs_link_describe(void *ctx, struct SfsTransportInfo *out)
{
    (void)ctx;
    *out = (struct SfsTransportInfo){ .nic = net_nic_name(), .peer_valid = link_hello_ok };
    if (link_hello_ok) kmemcpy(out->peer, link_peer_mac, sizeof(out->peer));
    return 0;
}
