/* 期待の出所: LAN_BULK_DESIGN 縮め §3・§5、docs/design/net/nic.md */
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
static void *last_slot;
static u16 interrupt_take;
static u8 taken[ETH_HLEN + 4];
static int take_rc;
int net_nic_poll_once(void) { polls++; return 0; }
int net_rx_defer_reset(u16 protocol) { return 0; }
void net_rx_schedule(void) {}
void net_rx_note(void) {}
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
int rx_work_take(struct rx_work_budget *b) { return 1; }
void *kmemcpy(void *dst, const void *src, u32 n)
{
    if (model_if) {
        last_slot = dst;
        if (interrupt_take) {
            u32 len;
            __builtin_memcpy(dst, src, n / 2);
            model_if = 0;
            take_rc = net_rx_take(interrupt_take, taken, sizeof(taken), &len);
            model_if = 1;
            interrupt_take = 0;
            __builtin_memcpy((u8 *)dst + n / 2, (const u8 *)src + n / 2,
                             n - n / 2);
            return dst;
        }
    }
    return __builtin_memcpy(dst, src, n);
}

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

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
static int check_fifo(u16 protocol, unsigned slots)
{
    u8 out[ETH_HLEN + 4];
    u32 len = 0;
    send_sfs = protocol == NET_RX_SFS;
    serial = polls = 0;
    pending = 1;
    CHECK(pump() == 1);
    void *first = last_slot;
    pending = slots;
    CHECK(pump() == slots - 1 + send_sfs);
    CHECK(pending == !send_sfs && net_rx_queued(protocol) == slots);
    if (send_sfs) CHECK(net_rx_sfs_dropped == 1);
    model_if = 0;
    CHECK(net_link_free_slots() == (send_sfs ? 23 : 0));
    model_if = 1;
    CHECK(net_rx_take(protocol, out, 0, &len) == OS32_ERR_NOSPC);
    CHECK(len == sizeof(out) && net_rx_queued(protocol) == slots);
    CHECK(net_rx_take(protocol, out, sizeof(out), &len) == 0 && out[len - 1] == 0);
    CHECK(net_rx_queued(protocol) == slots - 1);
    model_if = 0;
    CHECK(net_link_free_slots() == (send_sfs ? 23 : 1));
    model_if = 1;
    if (send_sfs) pending = 1;
    interrupt_take = protocol;
    CHECK(pump() == 1 && last_slot == first);
    CHECK(!interrupt_take && !take_rc && taken[sizeof(taken) - 1] == 1);
    CHECK(net_rx_queued(protocol) == slots - 1);
    pending = 1;
    CHECK(pump() == 1 && net_rx_queued(protocol) == slots);
    for (unsigned i = 2; i < serial; i++) {
        if (send_sfs && i == slots) continue;
        CHECK(net_rx_take(protocol, out, sizeof(out), &len) == 0 && out[len - 1] == i);
    }
    CHECK(!polls && model_if);
    CHECK(net_rx_take(protocol, out, sizeof(out), &len) == OS32_ERR_AGAIN && polls == 1);
    pending = 2;
    CHECK(pump() == 2);
    net_rx_reset(protocol);
    CHECK(!net_rx_queued(protocol));
    if (send_sfs) CHECK(net_rx_sfs_dropped == 1);
    serial = 0;
    pending = 1;
    CHECK(pump() == 1 && last_slot == first);
    pending = slots - 1;
    CHECK(pump() == slots - 1);
    for (unsigned i = 0; i < slots; i++)
        CHECK(net_rx_take(protocol, out, sizeof(out), &len) == 0 && out[len - 1] == i);
    return 0;
}

int main(void)
{
    int rc = check_fifo(NET_RX_LINK, 23);
    return rc ? rc : check_fifo(NET_RX_SFS, 4);
}
