/* LAN_BULK_DESIGN §5 H3: FIFO, descriptor ownership and first demux take. */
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
#include "sys/platform/powermac/nic_gem.c"

unsigned model_if = 1;
volatile u32 kctx_irq_depth;
u32 link_hello_ok;
u8 link_peer_mac[6];
static u32 now, requests, links, peeks, receives, polls, packets;
static int expired, offline, bad_descriptor;
static unsigned sequence, scans;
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
    if (expired || s->units >= s->max_units) return 0;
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
static int busy, bad_dispatch, link_result = IO_WAIT;
int link_dispatch_fg(struct io_slice *s)
{
    if (!model_if || s != &slice) bad_dispatch = 1;
    links++;
    if (link_result != IO_WAIT && !io_slice_take(s)) return IO_MORE;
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
u32 e82557_rx_free(void) { return 19; }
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
static struct gem device = { .state = GEM_STATE_READY, .io.tb = tb };
struct gem *pm_lan_running_gem(u8 *mac) { return offline || device.state != GEM_STATE_READY ? 0 : &device; }
static u8 dma_pool[GEM_POOL_SIZE];
static u32 completion;
static u32 read_reg(void *ctx, u32 reg) { return completion; }
static void write_reg(void *ctx, u32 reg, u32 value) {}
static int sync_dma(void *p, u32 n, enum dma_sync op) { return 0; }
void gem_enter_reset(struct gem *g) { g->state = GEM_STATE_RESETTING; }
static int poll_uses_slice;
int gem_poll(struct gem *g, unsigned long long t, u32 budget)
{
    polls++;
    if (poll_uses_slice) io_slice_take(&slice);
    return g->dma.cpu ? gem_tx_reclaim(g, t, budget) : GEM_OK;
}
int gem_rx_some(struct gem *g, void *p, u32 cap, u32 *len, u32 *budget)
{
    scans++;
    if (bad_descriptor) {
        bad_descriptor = 0;
        g->rx_head++;
        (*budget)--;
        return GEM_AGAIN;
    }
    if (!packets) return GEM_AGAIN;
    packets--;
    (*budget)--;
    g->rx_head++;
    *(u8 *)p = ++sequence;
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
    if (rx_work_take(b) && !ops->rx(&byte, 1, &len) && len == 1) delivered++;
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

static unsigned model_work;
static void model_poll(void) {}
static int model_fg(struct io_slice *s)
{
    while (model_work && io_slice_take(s)) model_work--;
    return model_work ? IO_MORE : IO_WAIT;
}

static int shared_poll_adapter(void)
{
    static const struct NetNicOps ops = {
        .tx = e82557_send, .rx = e82557_recv_ready, .mac = e82557_get_mac,
        .poll = model_poll, .rx_credit_bytes = e82557_rx_free, .fg_service = model_fg,
    };
    struct NetRxCapacity cap = {1, 1};
    if (net_rx_capacity(&cap) != NET_CAP_LEGACY || cap.free_slots || cap.free_pages ||
        net_rx_credit_bytes()) return 60;
    if (net_bind(&ops)) return 43;
    cap = (struct NetRxCapacity){1, 1};
    if (net_rx_capacity(&cap) != NET_CAP_LEGACY || cap.free_slots || cap.free_pages ||
        net_rx_credit_bytes() != e82557_rx_free()) return 60;
    now++;
    slice.units = 0;
    slice.max_units = 5;
    model_work = 4;
    step();
    if (model_work) return 39;
    model_work = 1;
    slice.units = 0;
    step();
    if (!model_work) return 40;
    now++;
    step();
    if (model_work) return 40;
    net_unbind();
    return 0;
}

static int gem_slots(const struct NetNicOps *nic, u32 slots)
{
    struct NetRxCapacity cap = {1, 1};
    return nic->rx_capacity(&cap) == NET_CAP_SLOTS && !cap.free_pages && cap.free_slots == slots;
}

static int gem_fifo(void)
{
    const struct NetNicOps *nic;
    u8 byte;
    u32 len;
    if (net_gem_adapter.acquire(&nic)) return 44;
    if (nic->rx_credit_bytes() != 23 * 1514) return 44;
    if (!gem_slots(nic, 23)) return 44;
    offline = 1;
    if (!gem_slots(nic, 0) || nic->rx_credit_bytes()) return 61;
    offline = 0;
    device.io.read32 = read_reg;
    device.io.write32 = write_reg;
    device.io.sync = sync_dma;
    device.io.tb_hz = 1000;
    device.dma.cpu = dma_pool;
    device.ring_publish_step = 3;
    u8 frame[14] = {0};
    for (unsigned i = 0; i < GEM_TX_RING_COUNT - 1; i++)
        if (nic->tx(frame, sizeof(frame))) return 54;
    if (nic->tx(frame, sizeof(frame)) != OS32_ERR_AGAIN) return 54;
    completion = GEM_TX_RING_COUNT - 1;
    slice.units = 0;
    slice.max_units = 1;
    nic->fg_service(&slice);
    for (unsigned i = 0; i < 8; i++)
        if (nic->tx(frame, sizeof(frame))) return 55;
    if (nic->tx(frame, sizeof(frame)) != OS32_ERR_AGAIN) return 55;
    sequence = 0;
    /* Resume a partial scan without a second TX/status unit. */
    unsigned before = polls;
    packets = 3;
    slice.max_units = 2;
    nic->fg_service(&slice);
    if (polls != before || packets != 2 || fg_rx_left != 7) return 56;
    nic->poll();
    if (fg_rx_left || packet_count != 3) return 53;
    packets = 1;
    slice.units = 0;
    slice.max_units = 2;
    before = polls;
    nic->fg_service(&slice);
    if (polls != before + 1 || packets || packet_count != 4 ||
        packet[3][0] != 4 || fg_rx_left != 7) return 57;
    net_gem_adapter.release();
    if (net_gem_adapter.acquire(&nic)) return 44;
    sequence = 0;
    packets = 24;
    if (nic->rx_credit_bytes() != 23 * 1514) return 44;
    nic->poll();
    if (packet_count != 8) return 45;
    nic->poll();
    nic->poll();
    if (packets != 1 || !gem_slots(nic, 0) || nic->rx_credit_bytes()) return 45;
    for (unsigned i = 1; i <= 24; i++) {
        if (nic->rx(&byte, 1, &len) || byte != i) return 46;
        if (i == 1) {
            if (!gem_slots(nic, 1) || nic->rx_credit_bytes() != 1514) return 44;
            nic->poll();
            if (!gem_slots(nic, 0) || nic->rx_credit_bytes()) return 44;
        }
    }
    if (nic->rx_credit_bytes() != 23 * 1514) return 44;
    net_gem_adapter.release();
    if (!gem_slots(nic, 0)) return 61;
    for (unsigned loss = 0; loss < 3; loss++) {
        if (net_gem_adapter.acquire(&nic)) return 47;
        packets = 4;
        slice.units = 0;
        slice.max_units = 4;
        bad_descriptor = 1;
        nic->fg_service(&slice);
        if (slice.units != 4 || fg_rx_left != 5 || packet_count != 2 ||
            nic->rx(&byte, 1, &len) || byte != sequence - 1) return 48;
        if (loss == 0) offline = 1;
        if (loss == 1) device.state = GEM_STATE_RESETTING;
        if (loss == 2) net_gem_adapter.release();
        else nic->fg_service(&slice);
        if (packet_count || packet_head || fg_rx_left) return 49 + loss;
        offline = 0;
        device.state = GEM_STATE_READY;
        if (loss == 2 && net_gem_adapter.acquire(&nic)) return 52;
        unsigned before = polls;
        slice.units = 0;
        slice.max_units = 1;
        nic->fg_service(&slice);
        if (polls != before + 1 || packet_count) return 52;
        nic->poll();
        if (fg_rx_left || packets || packet_count != 2) return 53;
        net_gem_adapter.release();
    }
    return 0;
}

static int expired_demux(void)
{
    for (int deadline = 0; deadline <= 1; deadline++) {
        packets = 2;
        ops.poll();
        unsigned before = delivered, seen = scans;
        slice.units = 0;
        slice.max_units = deadline ? 8 : 0;
        expired = deadline;
        net_rx_service_slice(&slice);
        expired = 0;
        if (delivered != before + 1 || packet_count != 1 ||
            scans != seen || slice.units) return 34;
        u8 byte;
        u32 len;
        if (ops.rx(&byte, 1, &len)) return 34;
    }
    return 0;
}

int exercise(int gem)
{
    if (gem == 2) return gem_fifo();
    struct rx_work_budget b;
    rx_work_begin(&b, 1);
    if (!rx_work_take(&b) || rx_work_take(&b)) return 23;
    rx_work_from_slice(&b, &slice);
    if (!rx_work_take(&b) || rx_work_take(&b)) return 24;
    rx_work_from_slice_capped(&b, &slice);
    if (!rx_work_take(&b) || rx_work_take(&b)) return 25;
    if (gem && (net_adapter_register_named(PM_NET_NIC_GEM, 3, &net_gem_adapter, 0) ||
                net_start(NET_NIC_AUTO, 0))) return 14;
    if (gem) net_unbind();
    if (net_adapter_register(2, &net_lgy98_adapter) ||
        net_adapter_register_named("lgy98", 2, &net_lgy98_adapter, 0)) return 13;
    if (net_rx_state() != NET_RX_DOWN) return 15;
    if (net_adapter_register_named("82557", 1, &net_e82557_adapter, test_rx_state) ||
        net_start(NET_NIC_AUTO, 0)) return 16;
    if (net_rx_state() != NET_RX_FULL) return 17;
    struct NetRxCapacity cap;
    if (net_rx_capacity(&cap) != NET_CAP_SLOTS || cap.free_pages || cap.free_slots != 19)
        return 62;
    net_unbind();
    if (net_rx_state() != NET_RX_DOWN) return 18;
    int rc = interrupt_adapter("82557");
    if (rc) return rc;
    if (!gem) {
        rc = interrupt_adapter("lgy98");
        return rc ? rc : shared_poll_adapter();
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
    nested_tick = 1;
    slice.units = 0;
    slice.max_units = 4;
    if (step() != IO_MORE || polls != 4) return 11;
    now++;
    jiffy();
    if (peeks != 2) return 12;
    poll_uses_slice = 1;
    link_result = IO_DONE;
    slice.max_units = 1;
    slice.units = 0;
    if (step() != IO_MORE || last_fg == now) return 32;
    now++;
    slice.units = 0;
    if (step() != IO_MORE || last_fg != now) return 33;
    poll_uses_slice = 0;
    rc = expired_demux();
    if (rc) return rc;
    link_result = IO_WAIT;
    net_unbind();
    return interrupt_adapter("82557");
}

#ifdef NATIVE_HOST
int main(int argc, char **argv) { return exercise(argc - 1); }
#else
__asm__(".global _start\n_start:\n mov (%esp),%eax\n dec %eax\n push %eax\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
#endif
