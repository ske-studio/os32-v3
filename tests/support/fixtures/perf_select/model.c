/* LAN_BULK_DESIGN §5 G1: one shared handoff within the selected scan cap. */
#include "sys/net/link.c"
#include "sys/net/nic_rx.h"
#include "sys/kern/io_work.h"
#include "sys/kern/kdebug/perf.h"
#include "sys/kern/module/module.h"
#include "sys/platform/powermac/nic_gem.h"
#include "sys/dev/net/gem/gem.h"
#include "sys/dev/net/e82557/lan_module.h"
#include "machcfg_contract.h"
#include "io.h"
#include "recovery_call.inc"
#include "diag_call.inc"

static void finish(int rc)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
}
#define CHECK(x) do { if (!(x)) finish(__LINE__); } while (0)

#ifndef PM_KDEBUG
struct kdebug kdebug;
#endif
unsigned model_if = 1;
volatile u32 kctx_irq_depth;
static u32 now, frames, sent, begin_units;
static int request, fail, deferred, link_bound;
static const struct io_desc *provider;

int sysconfig_temp_begin(const char *p) { return request >= 0; }
void sysconfig_temp_end(void) {}
int sysconfig_get_int(const char *p, const char *key, int def)
{
    return kstrcmp(key, "perf.profile") ? def : request;
}
int sysconfig_get_str(const char *p, const char *key, char *out, int cap) { return 0; }
u32 link_platform_now(void) { return now; }
int io_clock_us(u32 *lo, u32 *hi) { *lo = link_platform_now() * 10000; *hi = 0; return 0; }
u32 link_platform_lock(void) { return irq_save(); }
void link_platform_unlock(u32 f) { irq_restore(f); }
int link_platform_tick_register(void (*fn)(void)) { return 0; }
int io_register(const struct io_desc *d) { provider = d; return 0; }
void idle_work_run(void) {}
void io_request(u32 id) {}
int io_slice_begin(struct io_slice *s, u32 us, u32 n)
{
    s->units = 0;
    s->max_units = begin_units = n;
    return 0;
}
int io_slice_limit(struct io_slice *s, u32 us, u32 n)
{
    if (s->max_units > n) s->max_units = n;
    return 0;
}
int io_slice_take(struct io_slice *s) { return s->units++ < s->max_units; }
u32 tick_clock_ms(void) { return now * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
void console_printf(u8 attr, const char *fmt, ...) {}
int host_mailbox_put(u32 gen, u16 svc, u16 kind, const void *p, u16 n, int alive) { return 0; }

int lan_module_session_acquire(void) { return !fail; }
void lan_module_session_release(void) {}
int e82557_state(void) { return E82557_RUNNING; }
void e82557_get_mac(u8 *mac) {}
u32 e82557_rx_free(void) { return 8; }
int e82557_send(const void *p, u32 n) { sent++; return 0; }
static int expire_after_device;
int e82557_fg_service(struct io_slice *s)
{
    if (expire_after_device) CHECK(io_slice_take(s));
    return IO_WAIT;
}
int e82557_recv_ready(void *p, u32 cap, u32 *len)
{
    if (deferred) {
        deferred = 0;
        net_unbind();
        CHECK(net_perf().caps == 3 && net_perf().standard);
    }
    CHECK(++frames < 32);
    kmemset(p, 0, 64);
    if (expire_after_device) {
        u8 *f = p;
        kmemcpy(f, link_my_mac, ETH_ALEN);
        f[ETH_TYPE_OFF] = LINK_ETHERTYPE >> 8;
        f[ETH_TYPE_OFF + 1] = LINK_ETHERTYPE & 255;
        f[ETH_HLEN] = LINK_OP_ACK;
    }
    *len = 64;
    return 0;
}
static enum NetRxState lan_rx_state(void) { return NET_RX_READY; }
extern const struct NetAdapter net_e82557_adapter;
static int pc_start(void)
{
    struct { const struct NetAdapter *adapter; } candidate = { &net_e82557_adapter };
    int rc = 0;
#include "pc.inc"
    return rc;
}

static struct gem device;
struct gem *pm_lan_running_gem(u8 *mac) { return fail ? 0 : &device; }
int gem_tx(struct gem *g, const void *p, u32 n) { sent++; return GEM_OK; }
int gem_poll(struct gem *g, unsigned long long t, u32 n) { return GEM_OK; }
int gem_poll_status(struct gem *g, unsigned long long t) { return gem_poll(g, t, 0); }
int gem_tx_reclaim(struct gem *g, unsigned long long t, u32 budget) { return GEM_OK; }
int gem_rx_some(struct gem *g, void *p, u32 cap, u32 *len, u32 *budget) { return GEM_AGAIN; }
int host_mailbox_init(void) { return 0; }
u32 kmalloc_used(void) { return 0; }
void kprintf(u8 attr, const char *fmt, ...) {}
static void off(int r) { CHECK(fail); }
static void pm_start(void)
{
    int r;
#include "pm.inc"
}

static void check_info(unsigned req, unsigned connected, unsigned caps, unsigned why)
{
    struct perf_info s = { .version = PERF_VERSION, .size = sizeof(s) };
    CHECK(!kdebug_call(PERF_QUERY, &s, sizeof(s)));
    CHECK(s.version == 1 && s.size == 40 && s.request == req && s.bound == connected);
    CHECK(s.caps == caps && s.reason == why && s.standard == (why == PERF_STANDARD));
    CHECK(s.scan == (ALTERNATE && s.standard && caps == 3 ? 6 : 8));
    CHECK(s.deadline.unit == PERF_TICKS && s.deadline.value == (ALTERNATE && s.standard ? 7 : 20));
}

static void scans(unsigned n)
{
    struct io_slice s;
    frames = 0;
    CHECK(net_nic_poll_once() == IO_MORE && frames == n && begin_units == n);
    frames = 0;
    net_rx_batch_begin();
    net_rx_batch_demux();
    net_rx_batch_demux();
    net_rx_batch_end();
    CHECK(frames == n);
    frames = 0;
    io_slice_begin(&s, 500, 32);
    provider->step(0, &s);
    CHECK(frames == n && s.max_units == n);
    const struct NetNicOps *ops;
    CHECK(!net_e82557_adapter.acquire(&ops));
    frames = 0;
    net_rx_demux(ops, link_my_mac, 0);
    CHECK(frames == n);
    net_e82557_adapter.release();
}

static int open_request(void)
{
    link_state = LINK_S_UP;
    link_hs_due = 0;
    sent = 0;
    int h = link_host_open("ECHO 1", 6, 1);
    CHECK(h >= 0 && sent == 1 && !link_h[h].req_due);
    return h;
}

static void deadline(int h, unsigned ticks)
{
    struct link_handle *e = &link_h[h];
    CHECK(e->deadline.unit == PERF_TICKS && e->deadline.value == ticks);
    now = e->last_tx_tick + ticks - 1;
    link_timer_step(LINK_ONE);
    CHECK(!e->req_due);
    now++;
    link_timer_step(LINK_ONE);
    CHECK(e->req_due);
    link_tx_kick();
    CHECK(!e->req_due && e->last_tx_tick == now);
    e->req_acked = 1;
    now++;
    sent = 0;
    CHECK(link_host_write(h, "x", 1, 1) == 1 && sent == 1 && !e->w_due);
    now += ticks - 1;
    link_timer_step(LINK_ONE);
    CHECK(!e->w_due);
    now++;
    link_timer_step(LINK_ONE);
    CHECK(e->w_due);
    link_tx_kick();
    CHECK(!e->w_due && e->last_tx_tick == now);
    e->wlen = 0;
}

static void exercise(int gem)
{
    unsigned caps = gem ? 1 : 3;
    kdebug.ops.dbg_call = gem ? diag_call : recovery_call;
    struct perf_info s = {0};
    CHECK(kdebug_call(PERF_QUERY, 0, sizeof(s)) == OS32_ERR_INVAL);
    CHECK(kdebug_call(PERF_QUERY, &s, sizeof(s)-1) == OS32_ERR_INVAL);
    s.size = sizeof(s);
    CHECK(kdebug_call(PERF_QUERY, &s, sizeof(s)) == OS32_ERR_INVAL);
    s.version = PERF_VERSION;
    s.size--;
    CHECK(kdebug_call(PERF_QUERY, &s, sizeof(s)) == OS32_ERR_INVAL);
    for (request = -1; request <= 3; request++) {
        unsigned req = request < 0 || request > 2 ? 0 : request;
        machcfg_begin((struct machcfg_seed){0});
        machcfg_load_root();
        check_info(req, 0, 0, req ? PERF_OFFLINE : PERF_COMPAT);
        fail = 1;
        if (gem) pm_start(); else CHECK(pc_start());
        check_info(req, 0, 0, req ? PERF_OFFLINE : PERF_COMPAT);
        fail = 0;
        if (gem) pm_start(); else CHECK(!pc_start());
        check_info(req, 1, caps, !req ? PERF_COMPAT : req == 1 ? PERF_STANDARD : PERF_AUTO_UNKNOWN);
        if (!gem) scans(req == 1 && ALTERNATE ? 6 : 8);
        if (!gem && req == 1) {
            deferred = 1;
            frames = 0;
            net_nic_poll_once();
            CHECK(!deferred);
        } else net_unbind();
        link_bound = 0;
        check_info(req, 0, 0, req ? PERF_OFFLINE : PERF_COMPAT);
    }
    machcfg_begin((struct machcfg_seed){0});
    if (gem) pm_start(); else CHECK(!pc_start());
    check_info(0, 1, caps, PERF_COMPAT);
    int old = open_request();
    if (!gem) net_rx_batch_begin();
    request = 1;
    machcfg_load_root();
    check_info(1, 1, caps, PERF_STANDARD);
    if (!gem) {
        frames = 0;
        net_rx_batch_demux();
        CHECK(frames == 8);
        net_rx_batch_end();
    }
    deadline(old, 20);
    deadline(open_request(), ALTERNATE ? 7 : 20);
    net_unbind();
}

void _start(void)
{
    CHECK(kdebug_call(PERF_QUERY, 0, 0) == OS32_ERR_NOSYS);
#ifdef PM_KDEBUG
#if PM_LOAD_KDEBUG && KBOOT_LINK
    exercise(1);
#else
    /* Keep the slot populated to isolate the kernel's feature gate. */
    kdebug.ops.dbg_call = diag_call;
    struct perf_info s = { .version = PERF_VERSION, .size = sizeof(s) };
    CHECK(kdebug_call(PERF_QUERY, &s, sizeof(s)) == OS32_ERR_NOSYS);
#endif
#else
    exercise(0);
    CHECK(!net_adapter_register_named("pio", 2, &net_e82557_adapter, 0));
    CHECK(!net_start("pio", 0));
    check_info(1, 1, 0, PERF_NO_DMA);
    /* The device spends the last unit. Even an unrelated ACK must pass
     * through demux and link before expiry, RELEASE retry and both sends. */
    int h = open_request();
    now += LINK_HOST_SILENCE_TICKS + 1;
    link_notify_session(link_sess, link_epoch, 0, 0, 0);
    struct io_slice s = { .max_units = 1 };
    expire_after_device = 1;
    frames = 0;
    u32 received = link_rx_frames;
    provider->step(0, &s);
    CHECK(frames == 1 && link_rx_frames == received + 1 && !net_rx_queued(NET_RX_LINK));
    CHECK(link_h[h].state == LINK_H_STALE && link_h[h].rel_tries == 1 &&
          !link_h[h].rel_due && sent == 3);
    net_unbind();
#endif
    finish(0);
}
