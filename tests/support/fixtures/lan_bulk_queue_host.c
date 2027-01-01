/* 期待の出所: LAN_BULK_DESIGN 縮め §3・§5、docs/design/net/nic.md */
#include "sys/net/nic_rx.h"
#include "sys/net/rx_work.h"
#include "sys/kern/irq/tick_budget.h"
#include "net_eth.h"
#include "os32_kapi_shared.h"

unsigned model_if = 1;
static unsigned serial, pending;
static const u8 local[6];
static void *last_slot;
int net_rx_defer_reset(u16 protocol) { return 0; }
void net_rx_schedule(void) {}
void net_rx_note(void) {}
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
int rx_work_take(struct rx_work_budget *b) { return 1; }

static int receive(void *out, u32 cap, u32 *len)
{
    u8 *frame = out;
    if (!pending) return OS32_ERR_AGAIN;
    pending--;
    last_slot = out;
    frame[ETH_TYPE_OFF] = OS32_ETHERTYPE >> 8;
    frame[ETH_TYPE_OFF + 1] = OS32_ETHERTYPE & 255;
    frame[ETH_HLEN] = 1;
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
int main(void)
{
    const unsigned slots = 23;
    u32 len;
    pending = 1;
    CHECK(pump() == 1);
    const u8 *first = last_slot;
    pending = slots;
    CHECK(pump() == slots - 1 && pending == 1);
    CHECK(net_rx_queued(NET_RX_LINK) == slots);
    CHECK(net_rx_link_head(&len) == first && len == ETH_HLEN + 4);
    CHECK(first[len - 1] == 0 && net_rx_queued(NET_RX_LINK) == slots);
    net_rx_link_done();
    CHECK(pump() == 1 && last_slot == first);
    for (unsigned i = 1; i <= slots; i++) {
        const u8 *f = net_rx_link_head(&len);
        CHECK(f && len == ETH_HLEN + 4 && f[len - 1] == i);
        net_rx_link_done();
    }
    CHECK(model_if && !net_rx_link_head(&len));
    pending = 2;
    CHECK(pump() == 2);
    net_rx_reset(NET_RX_LINK);
    CHECK(!net_rx_queued(NET_RX_LINK));
    pending = 1;
    CHECK(pump() == 1 && last_slot == first);
    CHECK(net_rx_link_head(&len) == first);
    net_rx_link_done();
    return 0;
}
