/* LAN_BULK_DESIGN H3: staged RX handoff on an expired shared slice. */
#include "sys/net/rx_work.h"
/* DP8390D register model for the shared IRQ and cooperative receive pass. */
#include "sys/dev/net/ne2000/ne2000.c"

static u8 command, status, curr, boundary, ack_boundary, inject;
static u8 ovw_on_boundary;
static unsigned int accesses, requests, limits, curr_reads;
unsigned int model_if = 1;
volatile u32 kctx_irq_depth, tick_count;

unsigned int inp(unsigned int port)
{
    accesses++;
    if (port == NE2K_CR) return command;
    if (port == NE2K_P0_ISR) {
        if (command & NE2K_CR_PS0) {
            curr_reads++;
            return curr;
        }
        return status;
    }
    return 0;
}

void outp(unsigned int port, unsigned int value)
{
    accesses++;
    if (port == NE2K_CR) command = value;
    if (port == NE2K_P0_BNRY) {
        boundary = value;
        status |= ovw_on_boundary;
        ovw_on_boundary = 0;
    }
    if (port == NE2K_P0_ISR) {
        if (value & NE2K_ISR_OVW) ack_boundary = boundary;
        status &= ~value;
        status |= inject;
        inject = 0;
    }
}

void ne2k_pio_read(unsigned int port, void *buf, unsigned int n)
{
    u8 *bytes = buf;
    if (n == NE2K_RX_HDR_LEN) {
        bytes[0] = 1;
        bytes[1] = nic.rx_next + 1;
        bytes[2] = 68;
        bytes[3] = 0;
    }
    status |= NE2K_ISR_RDC;
}
void ne2k_pio_write(unsigned int port, const void *buf, unsigned int n) { status |= NE2K_ISR_RDC; }
void io_request(u32 id) { requests++; }
int io_slice_limit(struct io_slice *s, u32 us, u32 n) { limits++; return 0; }
/* LAN_BULK_DESIGN H3: expiration precedes the next BH descriptor. */
static int expired;
int io_slice_take(struct io_slice *s)
{
    if (expired || s->units >= s->max_units) return 0;
    s->units++;
    return 1;
}
int net_rx_batch_begin_slice(struct io_slice *s) { return 1; }
void net_rx_batch_end(void) {}
void net_rx_schedule(void) {}
int net_rx_service(void) { return 0; }
void cpu_delay_us(u32 us) {}

static int init_model(const struct ne2k_config *cfg)
{
    nic.state = NE2K_STATE_RUNNING;
    return 0;
}
#define ne2k_init init_model
#include "sys/dev/net/ne2000/lgy98.c"
#undef ne2k_init

static int registered, published, register_rc, start_rc, timer_registered;
#include "sys/dev/net/ne2000/nic_lgy98.c"
int np2_detect(void) { return 0; }
int tick_register(unsigned int slot, tick_fn fn)
{
    if (slot == PC98_TICK_NE2K) timer_registered++;
    return 0;
}
int io_register(const struct io_desc *desc) { return 0; }
int irq_register(unsigned int irq, irq_handler_fn fn, void *arg, unsigned int flags)
{
    if (nic.imr_written || fn != ne2k_irq_shared || flags != IRQ_F_SHARED) return -1;
    registered = !register_rc;
    return register_rc;
}
int irq_unregister(unsigned int irq, irq_handler_fn fn, void *arg)
{
    registered = 0;
    return 0;
}
int net_adapter_register_named(const char *name, unsigned priority, const struct NetAdapter *ops, enum NetRxState (*rx_state)(void))
{
    published++;
    return registered && nic.imr_written ? 0 : -1;
}
int net_start(const char *name, const u8 peer[6]) { return start_rc; }
void kprintf(u8 attr, const char *fmt, ...) {}
void link_selftest(int rounds) {}
void link_l1_bulk(unsigned int n, unsigned int len) {}
void link_l2_stream(unsigned int n, unsigned int len, unsigned int drop) {}
void link_l3_service(void) {}

static int raw_capacity(unsigned pages, unsigned slots, unsigned grant)
{
    struct NetRxCapacity cap;
    return lgy_ops.rx_capacity(&cap) == NET_CAP_PAGES_SLOTS &&
        cap.free_pages == pages && cap.free_slots == slots &&
        net_bulk_ne2k_capacity(cap.free_pages, 0, cap.free_slots, 0) == grant;
}

/* LAN_BULK_DESIGN §6 H2n: separate ring pages and host queue slots,
 * reserve six pages and one slot for control before counting bulk frames. */
static int capacity_matches(u8 ram_pages, unsigned int empty_pages,
                            unsigned int queued, unsigned int expected)
{
    unsigned int pages, slots, ring_bulk, queue_bulk;
    nic.cfg.ram_page_first = LGY98_RAM_PAGE_FIRST;
    nic.ram_pages = ram_pages;
    configure_ring_bounds();
    program_ring();
    nic.rxq_count = queued;
    pages = ne2k_rx_ring_free_pages();
    slots = ne2k_rx_queue_free();
    ring_bulk = (pages - 6) / 5;
    queue_bulk = slots ? slots - 1 : 0;
    if (!raw_capacity(empty_pages, 23 - queued, expected)) return 0;
    if (!queued) {
        struct NetRxCapacity cap;
        lgy_ops.rx_capacity(&cap);
        if (ram_pages == 64 && net_bulk_capacity(
                net_bulk_ne2k_capacity(cap.free_pages, 16, cap.free_slots, 3),
                net_bulk_slot_capacity(23, 3), 32) != 7) return 0;
        nic.last_curr = nic.rx_start;
        nic.rx_next = nic.rx_start + 17;
        if (!raw_capacity(16, 23, 2)) return 0;
        nic.rx_next = nic.rx_start + 1;
        nic.last_curr = nic.rx_stop - 11;
        if (!raw_capacity(11, 23, 1)) return 0;
        nic.last_curr = nic.rx_start;
        if (!raw_capacity(0, 23, 0)) return 0;
    }
    return pages == empty_pages && (ring_bulk < queue_bulk ? ring_bulk : queue_bulk) == expected;
}

int exercise(void)
{
    struct io_slice slice = {.max_units = 100};
    struct ne2k_config probe = {.reg_base = 1, .data_port = 2, .ram_page_first = 0x40,
                                .ram_pages_max = NE2K_RAM_PAGES_16K};
    ne2k_init(&probe);
    if (timer_registered) return 10;
    nic.cfg.reg_base = 0;
    register_rc = -1;
    if (!lgy98_attach(LGY98_BASE_LOW, 5, 0) || published || nic.state != NE2K_STATE_STOPPED)
        return 1;
    register_rc = 0;
    start_rc = -1;
    if (!lgy98_attach(LGY98_BASE_LOW, 5, 0) || registered || nic.imr_written) return 2;
    start_rc = OS32_ERR_BUSY;
    if (lgy98_attach(LGY98_BASE_LOW, 5, 0) || !registered) return 2;
    nic.rx_start = 0x46;
    nic.rx_stop = 0x80;
    nic.rx_next = 0x47;
    curr = nic.rx_next + 2;
    nic.tx_busy = nic.txq_count = 1;
    accesses = limits = 0;
    if (ne2k_bh(NULL, &slice) != IO_DONE || accesses || limits) return 3;
    ne2k_enter();
    accesses = 0;
    if (ne2k_irq_shared(5, NULL) != IRQ_DEFERRED || accesses) return 4;
    ne2k_leave();
    if (curr_reads) return 9;
    if (ne2k_irq_shared(5, NULL) != IRQ_NONE) return 4;
    status = NE2K_ISR_PRX;
    inject = NE2K_ISR_CNT;
    if (ne2k_irq_shared(5, NULL) != IRQ_HANDLED || !(status & nic.imr_written)) return 5;
    if (ne2k_irq_shared(5, NULL) != IRQ_HANDLED) return 5;
#ifdef LGY_SHARED_FG_TEST
    /* LAN_BULK_DESIGN §5 G1: failed first take preserves the IRQ mark,
     * then each shared call admits just one device unit from the same slice. */
    slice.units = slice.max_units = 0;
    if (ne2k_fg_service(&slice) != IO_MORE || !nic.need_rx || nic.rxq_count) return 31;
    slice.units = 0;
    slice.max_units = 100;
    if (ne2k_fg_service(&slice) != IO_MORE || !nic.rx_backlog || nic.rxq_count) return 32;
    if (ne2k_fg_service(&slice) != IO_MORE || nic.rxq_count != 1) return 33;
    if (ne2k_fg_service(&slice) != IO_DONE || nic.rxq_count != 2 || nic.rx_next != curr) return 34;
#else
    slice.max_units = 1;
    if (ne2k_bh(NULL, &slice) != IO_MORE || !nic.rx_backlog) return 6;
    slice.max_units = 100;
    if (ne2k_bh(NULL, &slice) != IO_DONE || nic.rxq_count != 2 || nic.rx_next != curr) return 6;
#endif
    /* H3: two staged frames and one uninspected descriptor. */
    nic.rxq_buf[nic.rxq_head][0] = 17;
    nic.rxq_buf[(nic.rxq_head + 1) % NE2K_RXQ_SLOTS][0] = 18;
    curr++;
    nic.rx_backlog = 1;
    expired = 1;
    if (ne2k_fg_service(&slice) != IO_MORE || nic.rx_next != curr - 1) return 35;
    struct rx_work_budget demux;
    rx_work_from_slice(&demux, &slice);
    u8 frame[NE2K_RXQ_SLOT_BYTES];
    unsigned len;
    if (!rx_work_take(&demux) || ne2k_recv(frame, sizeof(frame), &len) ||
        frame[0] != 17 || rx_work_take(&demux) || nic.rxq_count != 1 ||
        nic.rxq_buf[nic.rxq_head][0] != 18) return 36;
    expired = 0;
    ne2k_fg_service(&slice);
    curr += 2;
    status = NE2K_ISR_PRX;
    ne2k_irq_shared(5, NULL);
    ovw_on_boundary = NE2K_ISR_OVW;
    ne2k_bh(NULL, &slice);
    if (nic.state != NE2K_STATE_OVW_WAIT || nic.rx_next != curr - 1) return 11;
    if (!(status & NE2K_ISR_OVW)) return 7;
    tick_count += NE2K_OVW_WAIT_TICKS;
    ne2k_bh(NULL, &slice);
    if (nic.rx_next != curr || ack_boundary != curr - 1) return 11;
    nic.rxq_count = NE2K_RXQ_SLOTS;
    curr++;
    status = NE2K_ISR_OVW;
    ack_boundary = 0;
    ne2k_irq_shared(5, NULL);
    ne2k_bh(NULL, &slice);
    tick_count += NE2K_OVW_WAIT_TICKS;
    if (ne2k_bh(NULL, &slice) != IO_DONE || ack_boundary || !(status & NE2K_ISR_OVW)) return 7;
    requests = 0;
    lgy98_reflect_on = 1;
    nic.txq_count = 0;
    lgy98_tick();
    if (!requests || !lgy98_reflected || nic.rxq_count == NE2K_RXQ_SLOTS) return 7;
    if (ne2k_bh(NULL, &slice) != IO_DONE || ack_boundary != curr - 1 ||
        (status & NE2K_ISR_OVW) || nic.state != NE2K_STATE_RUNNING) return 7;
    nic.tx_busy = nic.txq_count = 1;
    status = NE2K_ISR_PTX;
    ne2k_irq_shared(5, NULL);
    ne2k_bh(NULL, &slice);
    if (nic.txq_count || !nic.tx_busy) return 8;
    if (!capacity_matches(64, 57, 0, 10) || !capacity_matches(128, 121, 0, 22) ||
        !capacity_matches(64, 57, 12, 10) || !capacity_matches(64, 57, 13, 9) ||
        !capacity_matches(128, 121, 20, 2) || !capacity_matches(128, 121, 6, 16) || !capacity_matches(128, 121, 22, 0))
        return 12;
    return 0;
}
#ifdef LGY_SHARED_FG_TEST
int main(void) { return exercise(); }
#else
__asm__(".global _start\n_start:\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
#endif
