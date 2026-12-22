#include "sys/kern/idle_work.h"
#include "sys/kern/io_work.h"
#include "sys/kern/io_policy.h"
/* Shared NIC lifetime and dispatch; NET_HOSTSVC_DESIGN §2, addenda #1/#2. */
#include "nic.h"
#include "machcfg_contract.h"
#include "rx_work.h"
#include "../hal/net/link_platform.h"
#include "platform_link_inline.h"
#include "clock_source.h"
#include "sys/hal/time/tick_clock.h"
#include "irq.h"
#include "nic_rx.h"
#include "link.h"
#include "io.h"
#include "kprintf.h"
#include "sys/kern/irq/tick.h"
#include "os32_kapi_shared.h"
#include "kstring.h"

static struct net_registration {
    const char *name;
    const struct NetAdapter *adapter;
    enum NetRxState (*rx_state)(void);
    u32 caps;
} adapters[NET_NIC_LIMIT];
static const struct net_registration *owner;
static const struct NetNicOps *bound;
static u32 bound_caps;

static struct perf_info perf_select(unsigned request, unsigned connected, unsigned caps)
{
    static const struct {
        unsigned scan;
        struct perf_deadline deadline;
    } profiles[] = {
        { NET_RX_SCAN_MAX, { PERF_TICKS, LINK_RTO_TICKS } }, /* compatible */
        { NET_RX_SCAN_MAX, { PERF_TICKS, LINK_RTO_TICKS } }, /* standard */
    };
    enum perf_reason reason = !request ? PERF_COMPAT :
                              !connected ? PERF_OFFLINE :
                              !(caps & PERF_DMA) ? PERF_NO_DMA :
                              request == 1 ? PERF_STANDARD : PERF_AUTO_UNKNOWN;
    unsigned standard = reason == PERF_STANDARD;
    return (struct perf_info){
        .version = PERF_VERSION, .size = sizeof(struct perf_info),
        .request = request, .bound = connected, .caps = caps,
        .standard = standard, .reason = reason,
        .scan = profiles[standard && (caps & PERF_RFD_RECYCLE)].scan,
        .deadline = profiles[standard].deadline
    };
}

struct perf_info net_perf(void)
{
    return perf_select(machcfg_get()->perf_request, bound != 0, bound_caps);
}

static u8 local_mac[6], peer_mac[6];
static int fixed_peer, ticking, tick_registered;
static int pending, idle_registered, unbind_due, link_due, poll_due;
static u32 reset_due, batch_depth;
static struct rx_work_budget batch_budget;
static u32 last_rx_ms;
static int rx_ms_valid, link_backlog;
static u32 last_idle_ms;
static int idle_ms_valid;
static int net_rx_idle(void *state, struct io_slice *slice);
static const struct io_desc rx_desc = {
    .id = IO_SVC_NET_RX, .default_budget_us = NET_RX_WORK_LIMIT_US,
    .budget_min_us = 1, .budget_max_us = IO_PASS_US,
    .max_unit_us = NET_RX_WORK_LIMIT_US, .default_tier = 2, .step = net_rx_idle
};
#ifdef TICK_PROBE
u32 net_link_deferred, net_link_deferred_max_us;
static u32 link_due_start;
static int link_due_clock_valid;
#endif

int net_adapter_register(enum NetNicId id, const struct NetAdapter *adapter)
{
    return net_adapter_register_named(0, id, adapter, 0);
}

int net_adapter_register_named(const char *name, unsigned priority, const struct NetAdapter *adapter,
                               enum NetRxState (*rx_state)(void))
{
    return net_adapter_register_caps(name, priority, adapter, rx_state, 0);
}

int net_adapter_register_caps(const char *name, unsigned priority, const struct NetAdapter *adapter,
                              enum NetRxState (*rx_state)(void), u32 caps)
{
    if (!priority || priority >= NET_NIC_LIMIT ||
        !adapter || !adapter->acquire || !adapter->release)
        return OS32_ERR_INVAL;
    struct net_registration *r = &adapters[priority];
    if (r->adapter && (r->adapter != adapter || r->rx_state != rx_state || r->caps != caps))
        return OS32_ERR_BUSY;
    if (name) {
        for (unsigned i = 1; i < NET_NIC_LIMIT; i++)
            if (i != priority && adapters[i].name && !kstrcmp(adapters[i].name, name))
                return OS32_ERR_BUSY;
        if (r->name && kstrcmp(r->name, name)) return OS32_ERR_BUSY;
        r->name = name;
    }
    r->caps = caps;
    r->adapter = adapter;
    r->rx_state = rx_state;
    return 0;
}

static int bind_caps(const struct NetNicOps *ops, u32 caps)
{
    unsigned int flags = link_platform_lock();
    int rc = 0;

    if (bound) rc = OS32_ERR_BUSY;
    else if (!ops || !ops->tx || !ops->rx || !ops->mac ||
             !ops->rx_credit_bytes) rc = OS32_ERR_INVAL;
    else {
        if (!idle_registered) {
            rc = io_register(&rx_desc);
            if (!rc) idle_registered = 1;
        }
        /* Register once; unbind leaves the resident callback gated by bound. */
        if (!rc && !tick_registered) {
            rc = link_platform_tick_register(net_jiffy);
            if (rc) {
                console_printf(ATTR_YELLOW, "[nic] tick registration failed: %d\n", rc);
                rc = OS32_ERR_BUSY;
            } else tick_registered = 1;
        }
        if (!rc) {
            ops->mac(local_mac);
            net_rx_reset(NET_RX_SFS);
            net_rx_reset(NET_RX_LINK);
            fixed_peer = 0;
            link_init(local_mac);
            pending = link_due = poll_due = unbind_due = 0;
            link_backlog = 0;
            idle_ms_valid = 0;
            rx_ms_valid = 0;
            bound_caps = caps;
            bound = ops;
            io_request(IO_SVC_NET_RX); /* bind */
        }
    }
    link_platform_unlock(flags);
    return rc;
}

int net_bind(const struct NetNicOps *ops)
{
    return bind_caps(ops, 0);
}

int net_start(const char *name, const u8 peer[6])
{
    const struct net_registration *choice = 0;
    const struct NetNicOps *ops = 0;
    int rc;

    for (unsigned i = 1; i < NET_NIC_LIMIT; i++) {
        const struct net_registration *r = &adapters[i];
        if (!r->adapter) continue;
        if (name && (!r->name || kstrcmp(r->name, name))) continue;
        choice = r;
        break;
    }
    if (bound) {
        if (!choice || owner != choice) return OS32_ERR_BUSY;
        if (!fixed_peer && peer) {
            if (link_hello_ok)
                for (u32 i = 0; i < sizeof(peer_mac); i++)
                    if (link_peer_mac[i] != peer[i]) return OS32_ERR_BUSY;
            for (u32 i = 0; i < sizeof(peer_mac); i++) peer_mac[i] = peer[i];
            fixed_peer = 1; /* Pin AUTO without restarting the link. */
        }
        if (fixed_peer != (peer != 0)) return OS32_ERR_BUSY;
        if (peer)
            for (u32 i = 0; i < sizeof(peer_mac); i++)
                if (peer_mac[i] != peer[i]) return OS32_ERR_BUSY;
        return 0; /* Same NIC/peer: preserve the handshake and its nonce. */
    }
    if (!choice) return OS32_ERR_NOSYS;
    rc = choice->adapter->acquire(&ops);
    if (rc) return rc;
    /* Hold IF through publication of the reference and peer selection. */
    unsigned int flags = link_platform_lock();
    rc = bind_caps(ops, choice->caps);
    if (!rc) {
        owner = choice;
        fixed_peer = peer != 0;
        if (peer)
            for (u32 i = 0; i < sizeof(peer_mac); i++) peer_mac[i] = peer[i];
    }
    link_platform_unlock(flags);
    if (rc) choice->adapter->release();
    return rc;
}

const char *net_nic_name(void)
{
    return owner && owner->name ? owner->name : "?";
}

void net_unbind(void)
{
    unsigned int flags = link_platform_lock();
    const struct net_registration *previous = owner;
    if (ticking) {
        unbind_due = 1;
        io_request(IO_SVC_NET_RX); /* deferred unbind */
        link_platform_unlock(flags);
        return;
    }
    io_request(IO_SVC_NET_RX); /* unbind */
    unbind_due = pending = link_due = poll_due = 0;
    bound_caps = 0;
    bound = 0; /* Gates the permanently registered tick before releasing ops. */
    rx_ms_valid = 0;
    owner = 0;
    fixed_peer = 0;
    net_rx_reset(NET_RX_SFS);
    net_rx_reset(NET_RX_LINK);
    link_platform_unlock(flags);
    if (previous) previous->adapter->release();
}

int net_tx(const void *frame, u32 len)
{
    unsigned int flags = link_platform_lock();
    int rc = bound ? bound->tx(frame, len) : OS32_ERR_HOSTDOWN;
    link_platform_unlock(flags);
    io_request(IO_SVC_NET_RX); /* TX completion/cooperative point */
    if (kctx_irq_depth == 0) idle_work_run();
    return rc;
}

int net_mac(u8 out[6])
{
    unsigned int flags = link_platform_lock();
    int rc = OS32_ERR_HOSTDOWN;
    if (bound) {
        rc = out ? 0 : OS32_ERR_INVAL;
        if (out)
            for (u32 i = 0; i < sizeof(local_mac); i++) out[i] = local_mac[i];
    }
    link_platform_unlock(flags);
    return rc;
}

enum NetRxState net_rx_state(void)
{
    return owner && owner->rx_state ? owner->rx_state() : NET_RX_DOWN;
}

u32 net_rx_credit_bytes(void)
{
    unsigned int flags = link_platform_lock();
    u32 credit = bound ? bound->rx_credit_bytes() : 0;
    link_platform_unlock(flags);
    return credit;
}

enum NetRxCapacityKind net_rx_capacity(struct NetRxCapacity *out)
{
    unsigned int flags = link_platform_lock();
    *out = (struct NetRxCapacity){0};
    enum NetRxCapacityKind kind = bound && bound->rx_capacity ?
        bound->rx_capacity(out) : NET_CAP_LEGACY;
    link_platform_unlock(flags);
    return kind;
}

void net_rx_schedule(void)
{
    unsigned int flags = link_platform_lock();
    pending = 1;
    io_request(IO_SVC_NET_RX); /* IRQ mark or exhausted receive scan */
    link_platform_unlock(flags);
}

int net_rx_defer_reset(u16 protocol)
{
    if (!ticking) return 0;
    reset_due |= 1u << protocol;
    return 1;
}

void net_rx_batch_begin(void)
{
    if (!batch_depth++) rx_work_begin(&batch_budget, net_perf().scan);
}
int net_rx_batch_begin_slice(struct io_slice *slice)
{
    if (batch_depth) return 0;
    batch_depth = 1;
    rx_work_from_slice_capped(&batch_budget, slice);
    return 1;
}

void net_rx_batch_end(void)
{
    if (batch_depth) batch_depth--;
}

/* IF=0, still owning the NIC guard. */
static void rx_finish(void)
{
    if (poll_due && bound && bound->poll) {
        poll_due = 0;
        bound->poll();
        net_rx_schedule();
    }
    ticking = 0;
    u32 resets = reset_due;
    reset_due = 0;
    if (resets & (1u << NET_RX_SFS)) net_rx_reset(NET_RX_SFS);
    if (resets & (1u << NET_RX_LINK)) net_rx_reset(NET_RX_LINK);
}

int net_rx_recent(u32 window_ms)
{
    unsigned int flags = irq_save();
    int recent = rx_ms_valid && (u32)(tick_clock_ms() - last_rx_ms) < window_ms;
    irq_restore(flags);
    return recent;
}

int net_link_backlog(void)
{
    unsigned int flags = irq_save();
    int backlog = bound && link_backlog;
    irq_restore(flags);
    return backlog;
}

/* Called by the common demux after accepting an OS32 link/SFS frame. */
void net_rx_note(void)
{
    last_rx_ms = tick_clock_ms();
    rx_ms_valid = 1;
}

void net_rx_batch_demux(void)
{
    if (!_irq_enabled() || kctx_irq_depth != 0) {
        net_rx_schedule();
        return;
    }
    unsigned int flags = link_platform_lock();
    if (!bound || ticking || unbind_due || !batch_depth) {
        if (bound && ticking) net_rx_schedule();
        link_platform_unlock(flags);
        return;
    }
    ticking = 1;
    link_platform_unlock(flags);
    net_rx_demux_budget(bound, local_mac, fixed_peer ? peer_mac : 0, &batch_budget);
    flags = link_platform_lock();
    rx_finish();
    link_platform_unlock(flags);
    if (unbind_due) net_unbind();
}

static int fixed_round(struct io_slice *slice, int direct)
{
    int poll_now = 1, device_result = IO_WAIT;
    if (!direct && bound->poll) {
        u32 ms = tick_clock_ms();
        poll_now = !idle_ms_valid || ms != last_idle_ms || net_rx_recent(NET_RX_ACTIVE_MS);
        last_idle_ms = ms;
        idle_ms_valid = 1;
    }
    if (poll_now && bound->fg_service) {
        u32 limit = slice->max_units;
        if (!direct && slice->units < limit) slice->max_units = slice->units + 1;
        device_result = bound->fg_service(slice);
        slice->max_units = limit;
    } else if (poll_now && bound->poll) {
        unsigned int flags = link_platform_lock();
        bound->poll();
        link_platform_unlock(flags);
    }

    struct rx_work_budget b;
    if (direct) rx_work_begin(&b, net_perf().scan);
    else rx_work_from_slice(&b, slice);
    u32 count = net_rx_demux_budget(bound, local_mac, fixed_peer ? peer_mac : 0, &b);
    link_backlog = link_dispatch_fg(direct && count ? count : 1) == IO_MORE;
    return device_result == IO_MORE || link_backlog;
}

int progress_fg(struct io_slice *provider_slice)
{
    struct io_slice local;
    if (!_irq_enabled() || kctx_irq_depth != 0) {
        net_rx_schedule();
        return IO_MORE;
    }
    unsigned int flags = link_platform_lock();
    if (ticking || batch_depth) {
        if (!provider_slice) net_rx_schedule();
        link_platform_unlock(flags);
        return IO_MORE;
    }
    if (unbind_due || !bound) {
        link_platform_unlock(flags);
        if (unbind_due) net_unbind();
        return IO_DONE;
    }
    ticking = 1;
    link_platform_unlock(flags);
    int rc = provider_slice ?
        io_slice_limit(provider_slice, NET_RX_WORK_LIMIT_US, net_perf().scan) :
        io_slice_begin(&local, NET_RX_WORK_LIMIT_US, net_perf().scan);
    int more;
    if (rc < 0) {
        if (!provider_slice) net_rx_clock_failures++;
        more = link_backlog = 1;
    } else {
        flags = link_platform_lock();
#ifdef TICK_PROBE
        if (link_due && link_due_clock_valid) {
            u32 now, hi;
            if (!platform_clock_read_us(&now, &hi) &&
                now - link_due_start > net_link_deferred_max_us)
                net_link_deferred_max_us = now - link_due_start;
        }
#endif
        pending = link_due = 0;
        link_platform_unlock(flags);
        more = fixed_round(provider_slice ? provider_slice : &local, !provider_slice);
    }
    flags = link_platform_lock();
    more |= pending || link_due;
    if (more) io_request(IO_SVC_NET_RX);
    rx_finish();
    more |= pending || link_due;
    link_platform_unlock(flags);
    if (unbind_due) net_unbind();
    if (!bound) return IO_DONE;
    return bound->poll || more ? IO_MORE : IO_WAIT;
}

int net_nic_poll_once(void) { return progress_fg(0); }

static int net_rx_idle(void *state, struct io_slice *slice)
{
    (void)state;
    return progress_fg(slice);
}

void net_tick(void)
{
    unsigned int flags = link_platform_lock();
    if (!bound || !bound->poll) {
        link_platform_unlock(flags);
        return;
    }
    if (ticking) {
        if (!bound->fg_service) poll_due = 1;
        io_request(IO_SVC_NET_RX);
    } else {
        ticking = 1;
        poll_due = 0;
        bound->poll();
        net_rx_schedule();
        rx_finish();
    }
    link_platform_unlock(flags);
}

void net_jiffy(void)
{
    unsigned int flags = link_platform_lock();
    net_tick();
    if (bound) {
#ifdef TICK_PROBE
        u32 hi;
        if (ticking) net_link_deferred++;
        if (!link_due)
            link_due_clock_valid = !platform_clock_read_us(&link_due_start, &hi);
#endif
        link_due = 1;
        io_request(IO_SVC_NET_RX);
    }
    link_platform_unlock(flags);
}
