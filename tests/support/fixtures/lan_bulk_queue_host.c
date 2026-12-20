/* 期待の出所: LAN_BULK_DESIGN 追記 (2026-12-19) H1・N2、確定の E0b の欠けの補い */
#include "sys/net/nic_rx.h"
#include "sys/net/rx_work.h"
#include "sys/kern/irq/tick_budget.h"
#include "net_eth.h"
#include "os32_kapi_shared.h"

extern u32 net_rx_sfs_dropped;

unsigned model_if = 1;
static unsigned polls, serial, pending;
static int send_sfs;
static const u8 local[6];
static const u8 *seen[24];
int net_nic_poll_once(void) { polls++; return 0; }
int net_rx_defer_reset(u16 protocol) { return 0; }
void net_rx_schedule(void) {}
void net_rx_note(void) {}
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
int rx_work_take(struct rx_work_budget *b) { return 1; }
void *kmemcpy(void *dst, const void *src, u32 n) { return __builtin_memcpy(dst, src, n); }

static int receive(void *out, u32 cap, u32 *len)
{
    u8 *frame = out;
    if (!pending) return OS32_ERR_AGAIN;
    pending--;
    frame[ETH_TYPE_OFF] = OS32_ETHERTYPE >> 8;
    frame[ETH_TYPE_OFF + 1] = OS32_ETHERTYPE & 255;
    frame[ETH_HLEN] = send_sfs ? 5 : 1;
    frame[ETH_HLEN + 1] = 0x53;
    frame[ETH_HLEN + 2] = 0x46;
    frame[ETH_HLEN + 3] = serial++;
    *len = ETH_HLEN + 4;
    return 0;
}

static u32 pump(void)
{
    struct rx_work_budget b = {0};
    const struct NetNicOps ops = { .rx = receive };
    return net_rx_demux_budget(&ops, local, 0, &b);
}

static int record(const u8 *frame, u32 len)
{
    seen[frame[len - 1]] = frame;
    return 0;
}

static int middle(const u8 *frame, u32 len)
{
    return !model_if && frame[len - 1] >= 7;
}

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
int main(void)
{
    u8 out[ETH_HLEN + 4];
    u32 len = 0;
    pending = 24;
    CHECK(pump() == 23 && pending == 1 && net_rx_queued(NET_RX_LINK) == 23);
    model_if = 0;
    CHECK(net_link_free_slots() == 0);
    model_if = 1;
    CHECK(net_rx_take_match(NET_RX_SFS, middle, out, sizeof(out), &len) == OS32_ERR_INVAL);
    CHECK(net_rx_take_match(NET_RX_LINK, record, out, sizeof(out), &len) == OS32_ERR_AGAIN);
    CHECK(net_rx_take_match(NET_RX_LINK, middle, out, 0, &len) == OS32_ERR_NOSPC);
    CHECK(len == sizeof(out) && net_rx_queued(NET_RX_LINK) == 23);
    CHECK(net_rx_take_match(NET_RX_LINK, middle, out, sizeof(out), &len) == 0);
    CHECK(out[len - 1] == 7 && net_rx_queued(NET_RX_LINK) == 22);
    model_if = 0;
    CHECK(net_link_free_slots() == 1);
    model_if = 1;
    const u8 *original[23];
    for (unsigned i = 0; i < 23; i++) original[i] = seen[i];
    CHECK(pump() == 1 && net_rx_queued(NET_RX_LINK) == 23);
    CHECK(net_rx_take_match(NET_RX_LINK, record, out, sizeof(out), &len) == OS32_ERR_AGAIN);
    CHECK(seen[23] == original[7]);
    for (unsigned i = 0; i < 24; i++) {
        if (i == 7) continue;
        if (i < 23) CHECK(seen[i] == original[i]);
        CHECK(net_rx_take(NET_RX_LINK, out, sizeof(out), &len) == 0 && out[len - 1] == i);
    }
    CHECK(net_rx_take_match(NET_RX_LINK, middle, out, sizeof(out), &len) == OS32_ERR_AGAIN);
    CHECK(!polls && model_if);
    pending = 3;
    CHECK(pump() == 3);
    net_rx_reset(NET_RX_LINK);
    CHECK(!net_rx_queued(NET_RX_LINK));
    serial = 0;
    pending = 23;
    CHECK(pump() == 23);
    CHECK(net_rx_take_match(NET_RX_LINK, record, out, sizeof(out), &len) == OS32_ERR_AGAIN);
    for (unsigned i = 0; i < 23; i++) CHECK(seen[i] == original[i]);
    net_rx_reset(NET_RX_LINK);
    serial = 0;
    send_sfs = 1;
    pending = 5;
    CHECK(pump() == 5 && net_rx_queued(NET_RX_SFS) == 4 && net_rx_sfs_dropped == 1);
    model_if = 0;
    CHECK(net_link_free_slots() == 23);
    model_if = 1;
    CHECK(net_rx_take(NET_RX_SFS, out, sizeof(out), &len) == 0 && out[len - 1] == 0);
    pending = 1;
    CHECK(pump() == 1);
    for (unsigned i = 1; i <= 5; i++) {
        if (i == 4) continue;
        CHECK(net_rx_take(NET_RX_SFS, out, sizeof(out), &len) == 0 && out[len - 1] == i);
    }
    pending = 2;
    CHECK(pump() == 2);
    net_rx_reset(NET_RX_SFS);
    CHECK(!net_rx_queued(NET_RX_SFS) && net_rx_sfs_dropped == 1);
    pending = 4;
    CHECK(pump() == 4);
    for (unsigned i = 8; i < 12; i++)
        CHECK(net_rx_take(NET_RX_SFS, out, sizeof(out), &len) == 0 && out[len - 1] == i);
    return 0;
}
