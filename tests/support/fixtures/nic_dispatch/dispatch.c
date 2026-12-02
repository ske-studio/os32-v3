#include "sys/net/nic.h"
#include "sys/net/rx_work.h"
#include "sys/platform/powermac/nic_gem.h"
#include "sys/dev/net/gem/gem.h"
#include "sys/dev/net/ne2000/ne2000.h"
#include "sys/dev/net/ne2000/lgy98.h"
#include "sys/dev/net/e82557/lan_module.h"
#include "io.h"

unsigned model_if = 1;
volatile u32 kctx_irq_depth;
u32 link_hello_ok;
u8 link_peer_mac[6];
static u32 now, requests, links, peeks, receives, polls, packets;
static int nested_tick, exhaust, allow_rescue = 1;
static const struct io_desc *provider;
static struct io_slice slice;
static void (*jiffy)(void);

u32 link_platform_now(void) { return now; }
u32 link_platform_lock(void) { return irq_save(); }
void link_platform_unlock(u32 f) { irq_restore(f); }
int link_platform_tick_register(void (*fn)(void)) { jiffy = fn; return 0; }
int io_register(const struct io_desc *d) { provider = d; return 0; }
void io_request(u32 id) { requests++; }
int io_slice_limit(struct io_slice *s, u32 us, u32 units) { return 0; }
u32 tick_clock_ms(void) { return now * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_peek(u32 share, u32 tail) { peeks++; return allow_rescue; }
void rx_work_begin(struct rx_work_budget *b) {}
void rx_work_from_slice(struct rx_work_budget *b, struct io_slice *s) {}
void net_rx_reset(u16 protocol) {}
void console_printf(u8 attr, const char *fmt, ...) {}
void link_init(const u8 *mac) {}
void link_tick(void) { links++; }

int lan_module_session_acquire(void) { return 1; }
void lan_module_session_release(void) {}
int e82557_state(void) { return E82557_RUNNING; }
static enum NetRxState test_rx_state(void) { return NET_RX_FULL; }
void e82557_get_mac(u8 *mac) {}
u32 e82557_rx_free(void) { return 0; }
int e82557_send(const void *p, u32 n) { return 0; }
int e82557_recv(void *p, u32 cap, u32 *len) { return -1; }
int ne2k_state(void) { return NE2K_STATE_RUNNING; }
void ne2k_get_mac(u8 mac[6]) {}
unsigned ne2k_rx_ring_free_pages(void) { return 0; }
unsigned ne2k_rx_queue_free(void) { return 0; }
int ne2k_send(const void *p, unsigned n) { return 0; }
int ne2k_recv(void *p, unsigned cap, unsigned *len) { return NE2K_ERR_AGAIN; }

static unsigned long long tb(void *ctx) { return now; }
static struct gem device = { .io.tb = tb };
struct gem *pm_lan_running_gem(u8 *mac) { return &device; }
int gem_tx(struct gem *g, const void *p, u32 n) { return GEM_OK; }
int gem_poll(struct gem *g, unsigned long long t, u32 budget) { polls++; return GEM_OK; }
int gem_rx_some(struct gem *g, void *p, u32 cap, u32 *len, u32 *budget)
{
    if (!packets) return GEM_AGAIN;
    packets--;
    (*budget)--;
    *(u8 *)p = 42;
    *len = 1;
    return GEM_OK;
}

static int delivered;
u32 net_rx_demux_budget(const struct NetNicOps *ops, const u8 *mac,
                        const u8 *peer, struct rx_work_budget *b)
{
    u8 byte;
    u32 len;
    receives++;
    if (!ops->rx(&byte, 1, &len) && len == 1 && byte == 42) delivered++;
    if (nested_tick) {
        nested_tick = 0;
        jiffy();
    }
    if (exhaust) net_rx_schedule();
    return 0;
}

static int step(void) { return provider->step(provider->state, &slice); }
static int interrupt_adapter(enum NetNicId id, const struct NetAdapter *adapter)
{
    if (id == NET_NIC_LGY98 && net_adapter_register(id, adapter)) return 1;
    if (net_start(id, 0)) return 1;
    requests = links = receives = peeks = 0;
    allow_rescue = 1;
    net_rx_schedule();
    for (int i = 0; i < 4; i++) { now++; jiffy(); }
    if (requests != 1 || links != 4 || peeks || receives) return 2;
    if (step() != IO_DONE || receives != 1) return 3;
    requests = 0;
    nested_tick = exhaust = 1;
    if (step() != IO_MORE || links != 6 || requests != 2) return 4;
    exhaust = 0;
    if (step() != IO_DONE) return 5;
    net_unbind();
    return step() == IO_DONE ? 0 : 6;
}

int exercise(int gem)
{
    if (PM_NET_NIC_GEM == NET_NIC_LGY98) return 13;
    if (gem && (net_adapter_register(PM_NET_NIC_GEM, &net_gem_adapter) ||
                net_start(NET_NIC_AUTO, 0))) return 14;
    if (gem) net_unbind();
    if (net_rx_state() != NET_RX_DOWN) return 15;
    if (net_adapter_register_rx(NET_NIC_E82557, &net_e82557_adapter, test_rx_state) ||
        net_start(NET_NIC_AUTO, 0)) return 16;
    if (net_rx_state() != NET_RX_FULL) return 17;
    net_unbind();
    if (net_rx_state() != NET_RX_DOWN) return 18;
    int rc = interrupt_adapter(NET_NIC_E82557, &net_e82557_adapter);
    if (rc) return rc;
    if (!gem) return interrupt_adapter(NET_NIC_LGY98, &net_lgy98_adapter);
    if (net_adapter_register(PM_NET_NIC_GEM, &net_gem_adapter) ||
        net_start(PM_NET_NIC_GEM, 0)) return 7;
    now++;
    packets = 1;
    jiffy();
    if (polls != 1 || delivered || peeks) return 8;
    now++;
    allow_rescue = 0;
    jiffy();
    if (peeks != 1 || delivered) return 9;
    allow_rescue = 1;
    jiffy();
    if (delivered != 1 || peeks != 2) return 10;
    nested_tick = 1;
    if (step() != IO_MORE || polls != 5) return 11;
    now++;
    jiffy();
    if (peeks != 2) return 12;
    net_unbind();
    return interrupt_adapter(NET_NIC_E82557, &net_e82557_adapter);
}

__asm__(".global _start\n_start:\n mov (%esp),%eax\n dec %eax\n push %eax\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
