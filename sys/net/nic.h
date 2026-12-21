/* Shared NIC contract: NET_HOSTSVC_DESIGN §2. */
#ifndef OS32_NET_NIC_H
#define OS32_NET_NIC_H

#include "types.h"
#include "perf_contract.h"

/* 0/negative; empty rx returns AGAIN. Adapters own IRQ registration/lifetime.
 * rx preserves IF and only scans/copies/recycles a bounded number of frames:
 * no wait/yield. poll is optional for interrupt-driven adapters and must not repeat the E82557 recovery tick.
 * Credit is in bytes, including for LGY's page-based hardware. */
enum NetRxState { NET_RX_DOWN, NET_RX_FULL, NET_RX_STARTING, NET_RX_READY };
enum NetRxState net_rx_state(void);
enum NetRxCapacityKind { NET_CAP_LEGACY, NET_CAP_SLOTS, NET_CAP_PAGES_SLOTS };
struct NetRxCapacity {
    u32 free_pages; /* NE2K 256-byte pages */
    u32 free_slots;
};
/* Raw space before control and unarrived DATA reservations. Missing op: LEGACY,
 * both fields zero. Hold IF=0 across NIC/SW observation and reservation. */
enum NetRxCapacityKind net_rx_capacity(struct NetRxCapacity *out);
struct io_slice;
struct NetNicOps {
    int (*tx)(const void *, u32);
    int (*rx)(void *, u32, u32 *);
    void (*mac)(u8 *);
    void (*poll)(void);
    u32 (*rx_credit_bytes)(void);
    /* Optional shared-FG entry. Innermost owner takes slice before each
     * unit, including the first. Do not reenter via ordinary poll/recv. */
    int (*fg_service)(struct io_slice *slice);
    enum NetRxCapacityKind (*rx_capacity)(struct NetRxCapacity *out);
};

/* W2 additional grant. Free space excludes occupied entries; reservations
 * count all granted but unarrived DATA (legacy and bulk) in the same units.
 * NE2K: control/legacy need 6 pages, fixed bulk DATA needs 5 pages. */
static inline u32 net_bulk_page_capacity(u32 free_pages, u32 reserved_pages)
{
    if (free_pages <= reserved_pages)
        return 0;
    u32 pages = free_pages - reserved_pages;
    return pages > 6u ? (pages - 6u) / 5u : 0;
}

/* One control slot in the NE2K RXQ, 82557 RFDs, GEM FIFO and link SW queue. */
static inline u32 net_bulk_slot_capacity(u32 free_slots, u32 reserved_slots)
{
    if (free_slots <= reserved_slots)
        return 0;
    return free_slots - reserved_slots - 1u;
}

/* NE2K grants the smaller of the ring page capacity and RXQ slot capacity. */
static inline u32 net_bulk_ne2k_capacity(u32 free_pages, u32 reserved_pages,
                                         u32 free_slots, u32 reserved_slots)
{
    u32 ring = net_bulk_page_capacity(free_pages, reserved_pages);
    u32 rxq = net_bulk_slot_capacity(free_slots, reserved_slots);
    return ring < rxq ? ring : rxq;
}

static inline u32 net_bulk_capacity(u32 nic, u32 sw, u32 save)
{
    u32 frames = 32u;
    if (nic < frames) frames = nic;
    if (sw < frames) frames = sw;
    if (save < frames) frames = save;
    return frames;
}

/* Bind once at boot. Shared users must not drain the NIC directly. */
int net_bind(const struct NetNicOps *ops);
struct rx_work_budget;
void net_rx_schedule(void);
int net_rx_service(void);
int net_rx_service_slice(struct io_slice *slice);
/* Keep foreground RX active for this long after an accepted OS32 frame. */
#define NET_RX_ACTIVE_MS 5u
int net_rx_recent(u32 window_ms);
/* Nonzero while the last foreground round left link work that can run now
 * (link_dispatch_fg returned IO_MORE, including a slice with no time left).
 * A foreground wait must take another round instead of sleeping. Zero when
 * only frames the NIC cannot take yet are left: that wait may sleep until
 * the device request or the next tick. */
int net_link_backlog(void);
void net_rx_batch_begin(void);
/* Returns zero if another batch already owns the receive budget. */
int net_rx_batch_begin_slice(struct io_slice *slice);
void net_rx_batch_end(void);
/* Queue reset is deferred while demux owns a reserved tail. */
int net_rx_defer_reset(u16 protocol);
u32 net_rx_demux_budget(const struct NetNicOps *ops, const u8 local[6],
                         const u8 peer[6], struct rx_work_budget *budget);
/* Service in cooperative context; otherwise schedule only. */
int net_nic_poll_once(void);
/* Separate fixed SFS/link queues (4 and 23 frames respectively). If empty, request service
 * before locking; then take a frame and restore IF.
 * SFS reset discards only its own queue. */
int net_rx_take(u16 protocol, void *out, u32 cap, u32 *len);
/* Link only. Scan queued frames oldest first under IF=0, without polling. */
int net_rx_take_match(u16 protocol, int (*match)(const u8 *frame, u32 len),
                      void *out, u32 cap, u32 *len);
/* Queued frames only; caller holds IF=0. */
u32 net_link_free_slots(void);
u32 net_rx_queued(u16 protocol);

/* A resident name identifies each adapter. AUTO uses the lowest priority number. */
enum NetNicId { NET_NIC_AUTO, NET_NIC_LIMIT = 4 };
struct NetAdapter { int (*acquire)(const struct NetNicOps **out); void (*release)(void); };
/* Numeric registration is an existing lan.mod import. */
int net_adapter_register(enum NetNicId id, const struct NetAdapter *adapter);
int net_adapter_register_named(const char *name, unsigned priority, const struct NetAdapter *adapter,
                            enum NetRxState (*rx_state)(void));
int net_adapter_register_caps(const char *name, unsigned priority, const struct NetAdapter *adapter,
                              enum NetRxState (*rx_state)(void), u32 caps);
struct perf_info net_perf(void);
int net_start(const char *name, const u8 peer[6]); void net_unbind(void);
const char *net_nic_name(void); /* Registered owner name, or "?" if unavailable. */
int net_tx(const void *frame, u32 len); int net_mac(u8 out[6]); u32 net_rx_credit_bytes(void);

#define NET_RX_SCAN_MAX 8u
/* Logical protocols, not EtherTypes. Empty AGAIN; insufficient cap NOSPC
 * sets required length without consuming; unknown protocol INVAL. */
enum NetRxProtocol { NET_RX_SFS = 1, NET_RX_LINK = 2 };
void net_rx_reset(u16 protocol); void net_tick(void); void net_jiffy(void);
/* Missing explicit adapter: NOSYS; double start: BUSY.
 * task acquire owns the module reference; unbind stops tick/queues with IF
 * saved, then releases in task context. Borrowed ops live until release.
 * tx accepts the whole Ethernet frame without FCS, never waits (0/AGAIN/
 * HOSTDOWN). peer=NULL leaves peer selection to each protocol. */

#endif /* OS32_NET_NIC_H */
