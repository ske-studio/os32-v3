#include "sys/dev/net/e82557/e82557.c"
#include "lan_module.h"
#include "sys/dev/net/e82557/nic_e82557.c"
#include "sys/kern/io_clock.h"
#include "sys/kern/io_kapi.h"
#include "sys/kern/io_work.h"
#include "sys/net/link.h"

unsigned model_if;
volatile u32 tick_count;
static u8 dma[E82557_DMA_SIZE];
static irq_handler_fn handler;
static unsigned mask, causes, after_zero, bad_read, ack_count, burst, schedules;
static unsigned restart_causes;
static unsigned accesses, mask_writes, rus, starts, pointer, cmd_busy, refs;

static void require(int ok, int code)
{
    if (!ok) __asm__ volatile("int $0x80" :: "a"(1), "b"(code) : "memory");
}

int module_ref_acquire(struct module_handle h, u32 owner, enum module_ref_kind k, u32 fn)
{
    require(!model_if && k == MODULE_REF_IRQ && fn == (u32)e82557_irq, 1);
    refs++;
    return 1;
}
int module_ref_release(struct module_handle h, enum module_ref_kind k)
{
    require(!model_if && refs == 1, 2);
    refs--;
    return 1;
}
int irq_register(unsigned irq, irq_handler_fn fn, void *arg, unsigned flags)
{
    require(!model_if && refs && !handler, 3);
    handler = fn;
    return 0;
}
int irq_unregister(unsigned irq, irq_handler_fn fn, void *arg)
{
    require(!model_if && refs && handler == fn, 4);
    handler = 0;
    return 0;
}
void __real_net_rx_schedule(void);
void __wrap_net_rx_schedule(void)
{
    schedules++;
    __real_net_rx_schedule();
}
volatile u32 kctx_irq_depth, kctx_exc_depth;
u32 link_hello_ok;
u8 link_peer_mac[6];
void link_init(const u8 *mac) {}
int link_dispatch_fg(struct io_slice *s) { return IO_WAIT; }
int link_irq_rescue_due(u32 now) { return 0; }
void link_irq_rescue_tick(void) {}
void console_printf(u8 attr, const char *fmt, ...) {}
int tick_register(unsigned slot, void (*fn)(void)) { return 0; }
u32 tick_clock_ms(void) { return tick_count * 10; }
u32 tick_budget_cnt(u32 us) { return us; }
int tick_budget_take(u32 share, u32 tail) { return 1; }
int tick_budget_peek(u32 share, u32 tail) { return 1; }
static int clock_us(u32 *lo, u32 *hi)
{
    static u32 now;
    *lo = now++;
    *hi = 0;
    return 0;
}
static int clock_read(u32 *count, u32 *source, u32 *gen)
{
    *source = 1;
    return clock_us(count, gen);
}
static int clock_convert(u32 us, u32 source, u32 gen, u32 *count)
{
    *count = us;
    return 0;
}
static void complete_frame(unsigned slot, u8 tag, int good)
{
    u8 *rfd = e82557_rfd(rx_ring(), slot);
    u8 *frame = rfd + E82557_RFD_HEADER;
    frame[ETH_TYPE_OFF] = OS32_ETHERTYPE >> 8;
    frame[ETH_TYPE_OFF + 1] = OS32_ETHERTYPE & 255;
    frame[ETH_HLEN] = tag;
    e82557_wr16(rfd + E82557_DESC_COUNT, ETH_HLEN + 1);
    e82557_wr16(rfd, E82557_RFD_C | (good ? E82557_RFD_OK : 0));
}
static void expect_frame(u8 tag, int code)
{
    u8 frame[ETH_HLEN + 1];
    u32 len;
    require(kapi_io_pump(IO_PASS_US) >= 0, code);
    /* Check before take: its empty-queue fallback would poll the NIC. */
    require(net_rx_queued(NET_RX_LINK) == 1, code);
    require(!net_rx_take(NET_RX_LINK, frame, sizeof(frame), &len) &&
            len == sizeof(frame) && frame[ETH_HLEN] == tag, code);
}
unsigned inpw(unsigned port)
{
    require(!model_if && port == nic.base + E82557_SCB_STATUS, 5);
    accesses++;
    unsigned status = causes | (rus << E82557_RUS_SHIFT);
    if (!causes && after_zero) {
        causes = after_zero;
        after_zero = 0;
    }
    return status;
}
unsigned inp(unsigned port) { accesses++; return cmd_busy; }
void outp(unsigned port, unsigned value)
{
    require(!model_if, 6);
    accesses++;
    if (port == nic.base + E82557_SCB_INTCTL) {
        mask_writes++;
        mask = value;
    } else if (port == nic.base + E82557_SCB_ACK) {
        require(mask && causes && value == causes >> E82557_STAT_SHIFT, 7);
        ack_count++;
        causes = burst ? E82557_STAT_FR : bad_read ? 0xff00 : 0;
        if (burst) burst--;
    } else if (port == nic.base + E82557_SCB_COMMAND &&
               value == e82557_scb_cmd(0, E82557_RU_START)) {
        starts++;
        rus = E82557_RUS_READY;
        causes |= restart_causes;
    }
}
void outpd(unsigned port, unsigned long value)
{
    accesses++;
    if (port == nic.base + E82557_SCB_POINTER) pointer = value;
    if (port == nic.base + E82557_PORT && value == E82557_PORT_SELECTIVE) {
        cmd_busy = rus = mask = 0;
    }
}
void cpu_delay_us(u32 us) {}
u32 pci_cfg_read32(u32 b,u32 d,u32 f,u32 r) { return 0; }
int pci_cfg_write16(u32 b,u32 d,u32 f,u32 r,u16 v) { return 0; }
int dma_mark_leaked(const struct dma_buf *b) { return 0; }

static int deliver(void)
{
    unsigned flags = irq_save();
    int rc = handler(3, 0);
    irq_restore(flags);
    return rc;
}

int exercise(void)
{
    u8 frame[ETH_HLEN + 1] = {0};
    u32 len;
    model_if = 1;
    nic.dma.va = dma;
    nic.state = E82557_RUNNING;
    e82557_rx_init(rx_ring(), E82557_RFD_OFF, &nic.rx);
    require(!lan_module_irq_register(3, e82557_irq, 0, 0), 8);
    require(deliver() == IRQ_NONE && !schedules && !mask && mask_writes == 2, 9);
    causes = E82557_STAT_FR;
    burst = 2;
    after_zero = E82557_STAT_SWI;
    require(deliver() == IRQ_HANDLED && ack_count == 3 && schedules == 1 &&
            !mask && causes == E82557_STAT_SWI, 10);
    require(deliver() == IRQ_HANDLED && nic.stats[E82557_ST_SWI] == 1, 11);
    bad_read = 1;
    causes = E82557_STAT_FR;
    require(deliver() == IRQ_HANDLED && !mask && nic.stats[E82557_ST_OTHER] == 1, 12);
    require(deliver() == IRQ_NONE && !mask && nic.stats[E82557_ST_OTHER] == 2, 13);
    bad_read = causes = 0;

    require(!e82557_send(frame, sizeof(frame)), 14);
    require(e82557_rd16(dma + E82557_TCB_OFF + 2) & E82557_CB_I, 15);
    unsigned before = accesses;
    causes = E82557_STAT_SWI;
    for (tick_count = 1; tick_count <= 100; tick_count++) {
        unsigned flags = irq_save();
        e82557_tick();
        irq_restore(flags);
    }
    require(accesses == before && nic.state == E82557_RUNNING && nic.tx == TX_ISSUED, 16);
    require(causes == E82557_STAT_SWI && nic.stats[E82557_ST_SWI] == 1, 28);
    deliver();
    e82557_wr16(dma + E82557_TCB_OFF, E82557_CB_C | E82557_CB_OK);
    causes = E82557_STAT_CX;
    require(deliver() == IRQ_HANDLED && nic.tx == TX_IDLE, 17);
    for (unsigned i = 0; i < E82557_RFD_COUNT; i++) {
        u8 *rfd = e82557_rfd(rx_ring(), i);
        e82557_wr16(rfd, E82557_RFD_C | (i == 1 ? 0 : E82557_RFD_OK));
        e82557_wr16(rfd + E82557_DESC_COUNT, ETH_HLEN);
    }
    causes = E82557_STAT_RNR;
    require(deliver() == IRQ_HANDLED && nic.rnr_pending, 18);
    require(e82557_recv(frame, 1, &len) == OS32_ERR_NOSPC && !starts, 19);
    require(!e82557_recv(frame, sizeof(frame), &len) && starts == 1 &&
            pointer == E82557_RFD_OFF && len == ETH_HLEN, 20);
    causes = E82557_STAT_RNR;
    rus = E82557_RUS_NORES;
    deliver();
    require(e82557_recv(frame, sizeof(frame), &len) == OS32_ERR_AGAIN && starts == 2, 21);
    while (nic.rx.ready) require(!e82557_recv(frame, sizeof(frame), &len), 22);
    causes = E82557_STAT_RNR;
    rus = E82557_RUS_NORES;
    deliver();
    require(e82557_recv(frame, sizeof(frame), &len) == OS32_ERR_AGAIN && starts == 3, 23);
    causes = E82557_STAT_RNR;
    rus = E82557_RUS_NORES;
    cmd_busy = 1;
    deliver();
    e82557_recv(frame, sizeof(frame), &len);
    require(nic.state == E82557_RECOVER && mask, 24);
    before = mask_writes;
    causes = E82557_STAT_FR;
    require(deliver() == IRQ_HANDLED && mask_writes == before && mask, 25);
    unsigned flags = irq_save();
    causes = E82557_STAT_SWI;
    unsigned swi = nic.stats[E82557_ST_SWI];
    e82557_tick(); /* reset and final scan */
    require(nic.state == E82557_RECOVER && mask && !causes &&
            nic.stats[E82557_ST_SWI] == swi, 26);
    e82557_tick(); /* reown */
    e82557_tick(); /* restart */
    require(nic.state == E82557_RUNNING && !mask && starts == 4, 27);
    irq_restore(flags);
    static const struct io_clock_ops clock = {clock_read, clock_convert, clock_us};
    io_clock_set_ops(&clock);
    /* LAN_BULK_DESIGN §5 G1: a refused first take preserves both RFDs;
     * one successful device take publishes exactly one for common RX. */
    struct io_slice slice;
    complete_frame(nic.rx.dev, 9, 1);
    complete_frame((nic.rx.dev + 1) % E82557_RFD_COUNT, 10, 1);
    require(!io_slice_begin(&slice, IO_PASS_US, 0) &&
            nic_ops.fg_service(&slice) == IO_MORE && !nic.rx.ready, 39);
    require(!io_slice_begin(&slice, IO_PASS_US, 1) &&
            nic_ops.fg_service(&slice) == IO_MORE && nic.rx.ready == 1, 40);
    require(!nic_ops.rx(frame, sizeof(frame), &len) && !nic.rx.ready, 41);
    require(!io_slice_begin(&slice, IO_PASS_US, 1) &&
            nic_ops.fg_service(&slice) == IO_MORE &&
            !nic_ops.rx(frame, sizeof(frame), &len), 42);
    complete_frame(nic.rx.dev, 2, 0);
    complete_frame((nic.rx.dev + 1) % E82557_RFD_COUNT, 3, 1);
    require(!io_slice_begin(&slice, IO_PASS_US, 2) &&
            nic_ops.fg_service(&slice) == IO_MORE && nic.rx.ready == 2, 43);
    before = schedules;
    require(nic_ops.rx(frame, sizeof(frame), &len) == OS32_ERR_AGAIN &&
            schedules == before + 1, 34);
    require(!nic_ops.rx(frame, sizeof(frame), &len), 34);
    require(!net_bind(&nic_ops) && kapi_io_pump(IO_PASS_US) >= 0, 32);
    complete_frame(nic.rx.dev, 1, 1);
    causes = E82557_STAT_FR;
    deliver();
    expect_frame(1, 33);
    complete_frame(nic.rx.dev, 2, 0);
    complete_frame((nic.rx.dev + 1) % E82557_RFD_COUNT, 3, 1);
    causes = E82557_STAT_FR;
    deliver();
    require(kapi_io_pump(IO_PASS_US) >= 0, 34);
    expect_frame(3, 34);

    complete_frame(nic.rx.dev, 4, 1);
    cmd_busy = 1;
    require(e82557_send(frame, sizeof(frame)) == OS32_ERR_AGAIN, 35);
    causes = E82557_STAT_FR;
    deliver();
    flags = irq_save();
    e82557_tick(); /* stop, preserving the completed descriptor */
    irq_restore(flags);
    require(kapi_io_pump(IO_PASS_US) >= 0 && !net_rx_queued(NET_RX_LINK), 35);
    flags = irq_save();
    e82557_tick();
    restart_causes = E82557_STAT_RNR;
    e82557_tick();
    irq_restore(flags);
    expect_frame(4, 36);
    require(causes == E82557_STAT_RNR && deliver() == IRQ_HANDLED &&
            nic.rnr_pending, 37);
    restart_causes = 0;
    require(kapi_io_pump(IO_PASS_US) >= 0, 37);

    for (unsigned i = 0; i < E82557_RFD_COUNT; ++i)
        complete_frame(i, 5, 1);
    cmd_busy = 1;
    require(e82557_send(frame, sizeof(frame)) == OS32_ERR_AGAIN, 38);
    flags = irq_save();
    e82557_tick();
    e82557_tick();
    e82557_tick();
    irq_restore(flags);
    require(nic.state == E82557_RX_WAIT && kapi_io_pump(IO_PASS_US) >= 0 &&
            net_rx_queued(NET_RX_LINK) && nic.rx.ready < E82557_RFD_COUNT, 38);
    flags = irq_save();
    e82557_tick();
    irq_restore(flags);
    require(nic.state == E82557_RUNNING, 38);
    flags = irq_save();
    nic.tx = TX_RESERVED;
    nic.recover_pending = 1;
    e82557_tick();
    irq_restore(flags);
    require(nic.state == E82557_RUNNING && nic.recover_pending && nic.tx == TX_RESERVED, 29);
    nic.state = E82557_STOPPING;
    before = mask_writes;
    require(deliver() == IRQ_NONE && mask_writes == before, 30);
    require(!lan_module_irq_unregister(3, e82557_irq, 0) && !refs && !handler, 31);
    return 0;
}
__asm__(".global _start\n_start:\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
