/* LAN_BULK_DESIGN §5 G1: shared FG takes before the first device unit. */
/* LAN_BULK_DESIGN 追記 (2026-12-19) E0・N1・N3、確定 (E0b・E0k の取り下げ) */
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
static u32 fg_tx, fg_status, fg_rx, fg_rx_budget;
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
void idle_work_run(void) {}
int io_slice_limit(struct io_slice *s, u32 us, u32 units) { return 0; }
u32 tick_clock_ms(void) { return now * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_peek(u32 share, u32 tail) { peeks++; return allow_rescue; }
int io_slice_begin(struct io_slice *s, u32 us, u32 units) { s->units = s->max_units = 0; return 0; }
int io_slice_take(struct io_slice *s)
{
    if (s->units >= s->max_units) return 0;
    s->units++;
    return 1;
}
static int observe_reset, reset_order, defer_cleanup;
void net_rx_reset(u16 protocol)
{
    if (observe_reset)
        reset_order = reset_order * 10 + (net_rx_defer_reset(protocol) ? 9 : protocol);
}
void console_printf(u8 attr, const char *fmt, ...) {}
void link_init(const u8 *mac) {}
static u32 last_fg, rescues;
static int hello_due, agent_enabled;
static u32 hello_sent;
static int busy, bad_dispatch, link_result = IO_WAIT;
int link_dispatch_fg(struct io_slice *s)
{
    if (!model_if || s != &slice) bad_dispatch = 1;
    links++;
    if (link_result != IO_WAIT && !io_slice_take(s)) return IO_MORE;
    if (hello_due) {
        u8 hello = 1;
        if (!net_tx(&hello, sizeof(hello))) hello_due = 0;
    }
    last_fg = now;
    return link_result;
}
int link_irq_rescue_due(u32 t) { return !busy && t - last_fg >= 10; }
void link_irq_rescue_tick(void)
{
    if (model_if) bad_dispatch = 1;
    rescues++;
}

int lan_module_session_acquire(void) { return 1; }
void lan_module_session_release(void) {}
int e82557_state(void) { return E82557_RUNNING; }
static enum NetRxState test_rx_state(void) { return NET_RX_FULL; }
void e82557_get_mac(u8 *mac) {}
u32 e82557_rx_free(void) { return 0; }
int e82557_send(const void *p, u32 n) { return 0; }
int e82557_fg_service(struct io_slice *s) { return IO_WAIT; }
int e82557_recv_ready(void *p, u32 cap, u32 *len) { return -1; }
static int ne2k_calls, ne2k_result = IO_WAIT;
int ne2k_fg_service(struct io_slice *s)
{
    if (s != &slice || !model_if) bad_dispatch = 1;
    ne2k_calls++;
    return ne2k_result;
}
int ne2k_state(void) { return NE2K_STATE_RUNNING; }
void ne2k_get_mac(u8 mac[6]) {}
unsigned ne2k_rx_ring_free_pages(void) { return 0; }
unsigned ne2k_rx_queue_free(void) { return 0; }
int ne2k_send(const void *p, unsigned n) { return 0; }
int ne2k_recv(void *p, unsigned cap, unsigned *len) { return NE2K_ERR_AGAIN; }

static unsigned long long tb(void *ctx) { return now; }
static struct gem device = { .io.tb = tb };
struct gem *pm_lan_running_gem(u8 *mac) { return &device; }
int gem_tx(struct gem *g, const void *p, u32 n)
{
    hello_sent++;
    if (agent_enabled) packets++;
    return GEM_OK;
}

int gem_poll(struct gem *g, unsigned long long t, u32 budget)
{
    polls++;
    if (model_if) {
        fg_status++;
        u32 done = budget < g->tx_pending ? budget : g->tx_pending;
        g->tx_pending -= done;
        fg_tx += done;
    }
    return GEM_OK;
}
int gem_rx_some(struct gem *g, void *p, u32 cap, u32 *len, u32 *budget)
{
    if (model_if) { fg_rx++; fg_rx_budget = *budget; }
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
    if (defer_cleanup) {
        net_rx_schedule();
        net_rx_defer_reset(NET_RX_LINK);
        net_rx_defer_reset(NET_RX_SFS);
        net_unbind();
    }
    if (exhaust) net_rx_schedule();
    return 0;
}

static int step(void) { return provider->step(provider->state, &slice); }
static int interrupt_adapter(const char *name)
{
    if (net_start(name, 0)) return 1;
    if (name[0] == 'l') {
        ne2k_result = IO_MORE;
        requests = 0;
        net_rx_service_slice(&slice);
        if (!ne2k_calls) return 35;
        if (!requests) return 38;
        ne2k_result = IO_WAIT;
    }
    requests = links = receives = peeks = 0;
    allow_rescue = 1;
    net_rx_schedule();
    for (int i = 0; i < 4; i++) { now++; jiffy(); }
    if (requests != 5 || links || peeks || receives) return 2;
    if (step() != IO_WAIT || receives != 1 || links != 1) return 3;
    requests = 0;
    now += 10;
    u32 rescues_before_fg = rescues;
    nested_tick = 1;
    if (step() != IO_MORE || links != 2 || requests != 1 || rescues != rescues_before_fg) return 4;
    if (step() != IO_WAIT) return 5;
    exhaust = 1;
    if (step() != IO_MORE) return 26;
    exhaust = 0;
    slice.units = 0;
    slice.max_units = 2;
    link_result = IO_MORE;
    if (step() != IO_MORE) return 27;
    link_result = IO_DONE;
    slice.units = slice.max_units - 1;
    if (step() != IO_DONE) return 28;
    link_result = IO_WAIT;
    u32 before = rescues;
    now += 9;
    jiffy();
    if (rescues != before) return 19;
    now++;
    busy = 1;
    jiffy();
    if (rescues != before) return 20;
    busy = 0;
    jiffy();
    if (rescues != before + 1 || bad_dispatch) return 21;
    if (step() != IO_WAIT) return 29;
    before = rescues;
    link_result = IO_DONE;
    for (int i = 1; i <= 10; i++) {
        now++;
        if (step() != IO_MORE) return 30;
        jiffy();
        if (rescues != before + (i == 10)) return 31;
    }
    link_result = IO_WAIT;
    observe_reset = defer_cleanup = 1;
    reset_order = 0;
    if (step() != IO_DONE || reset_order != 1212) return 22;
    observe_reset = defer_cleanup = 0;
    return step() == IO_DONE ? 0 : 6;
}

int exercise(int gem)
{
    struct rx_work_budget b;
    rx_work_begin(&b, 1);
    if (!rx_work_take(&b) || rx_work_take(&b)) return 23;
    rx_work_from_slice(&b, &slice);
    if (!rx_work_take(&b) || rx_work_take(&b)) return 24;
    rx_work_from_slice_capped(&b, &slice);
    if (!rx_work_take(&b) || rx_work_take(&b)) return 25;
    rx_work_from_shared(&b, &slice);
    if (rx_work_take(&b)) return 34;
    if (gem && (net_adapter_register_named(PM_NET_NIC_GEM, 3, &net_gem_adapter, 0) ||
                net_start(NET_NIC_AUTO, 0))) return 14;
    if (gem) net_unbind();
    if (net_adapter_register(2, &net_lgy98_adapter) ||
        net_adapter_register_named("lgy98", 2, &net_lgy98_adapter, 0)) return 13;
    if (net_rx_state() != NET_RX_DOWN) return 15;
    if (net_adapter_register_named("82557", 1, &net_e82557_adapter, test_rx_state) ||
        net_start(NET_NIC_AUTO, 0)) return 16;
    if (net_rx_state() != NET_RX_FULL) return 17;
    net_unbind();
    if (net_rx_state() != NET_RX_DOWN) return 18;
    int rc = interrupt_adapter("82557");
    if (rc) return rc;
    if (!gem) {
        rc = interrupt_adapter("lgy98");
        return rc ? rc : ne2k_calls ? 0 : 35;
    }
    if (net_adapter_register_named(PM_NET_NIC_GEM, 3, &net_gem_adapter, 0) ||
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
    slice.max_units = 1;
    slice.units = 0;
    nested_tick = 1;
    if (step() != IO_MORE || polls != 4) return 11;

    now++;
    jiffy();
    if (peeks != 2) return 12;

    link_result = IO_DONE;
    slice.max_units = 1;
    slice.units = 0;
    if (step() != IO_MORE || last_fg == now) return 32;
    now++;
    slice.units = 0;
    if (step() != IO_MORE || last_fg != now) return 33;

    link_result = IO_WAIT;
    /* G1: an empty slice holds the phase; subsequent device units rotate. */
    slice.max_units = slice.units = 0;
    u32 observed = fg_status + fg_tx + fg_rx;
    step();
    if (fg_status + fg_tx + fg_rx != observed) return 36;
    for (int i = 0; i < 3; i++) {
        now++;
        slice.max_units = 1;
        slice.units = 0;
        step();
    }
    if (fg_status + fg_tx + fg_rx != observed + 3 || !fg_rx || fg_rx_budget != 1)
        return 37;
    /* Eight completed descriptors behind a full TX ring. */
    device.tx_pending = GEM_TX_RING_COUNT - 1;
    now++;
    slice.max_units = 1;
    slice.units = 0;
    step();
    if (device.tx_pending == GEM_TX_RING_COUNT - 1) {
        now++;
        slice.units = 0;
        step();
    }
    if (device.tx_pending != GEM_TX_RING_COUNT - 1 - 8) return 42;
    /* With the peer offline, repeated idle entries in one ms must leave
     * room for the retransmit. Then collect its reply on the next poll. */
    for (int i = 0; i < 4; i++) {
        now += 100;
        slice.units = 0;
        slice.max_units = 8;
        link_result = IO_WAIT;
        step();
        observed = fg_status + fg_tx + fg_rx;
        agent_enabled = i == 3;
        link_result = IO_DONE;
        hello_due = 1;
        slice.units = 0;
        slice.max_units = 1;
        step();
        if (hello_due || hello_sent != (u32)i + 1 || packets != (u32)agent_enabled ||
            fg_status + fg_tx + fg_rx != observed) return 40;
    }
    link_result = IO_WAIT;
    u32 previous = delivered;
    now++;
    slice.units = 0;
    slice.max_units = 8;
    step();
    if (delivered != previous + 1) return 41;
    now++;
    packets = 4;
    slice.units = 0;
    slice.max_units = 16;
    step();
    if (packets) return 39;
    net_unbind();
    return interrupt_adapter("82557");
}

#ifdef NATIVE_HOST
int main(int argc, char **argv) { return exercise(argc > 1); }
#else
__asm__(".global _start\n_start:\n mov (%esp),%eax\n dec %eax\n push %eax\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
#endif
