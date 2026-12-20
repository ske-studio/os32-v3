/* LAN_BULK_DESIGN H3: staged RFD handoff and expired device work. */
/* LAN_BULK_DESIGN §6 H2: split-RFD links, EL publication, RU restart and DMA lifetime. */
static void desc_access(const volatile void *, unsigned, int);
#define E82557_DESC_ACCESS(p, n, write) desc_access(p, n, write)
#define irq_register lan_module_irq_register
#define irq_unregister lan_module_irq_unregister
#include "sys/dev/net/e82557/e82557.c"
#undef irq_register
#undef irq_unregister
#include "lan_module.h"
#include "sys/dev/net/e82557/nic_e82557.c"
#include "sys/kern/io_clock.h"
#include "sys/kern/io_kapi.h"
#include "sys/kern/io_work.h"
#include "sys/net/link.h"

#include "sys/dev/net/e82557/e82557_desc.c"

unsigned model_if;
volatile u32 tick_count;
/* Guard space lets a linear-VA mutation fail at the address observation. */
static u8 dma[E82557_DMA0_CAP + E82557_DMA1_CAP];
static u8 dma1[E82557_DMA1_CAP];
static irq_handler_fn handler;
static unsigned mask, causes, after_zero, bad_read, ack_count, burst, schedules;
static unsigned restart_causes;
static unsigned accesses, mask_writes, rus, starts, pointer, cmd_busy, refs;

static void require(int ok, int code)
{
    if (!ok) __asm__ volatile("int $0x80" :: "a"(1), "b"(code) : "memory");
}

static int lifetime, fail_second, fail_irq, busy_stop;
static unsigned requests, ee_clocks, ee_address;
static struct dma_pool_state pool;
static unsigned starts_at;
static u8 *old_cmd, *new_cmd;
static unsigned el_writes[2], write_count;

static void desc_access(const volatile void *p, unsigned n, int write)
{
    if (write && old_cmd && (p == old_cmd || p == new_cmd)) {
        require(n == 2 && write_count < 2, 53);
        el_writes[write_count++] = (p == new_cmd ? 2u : 0u) |
                                   (*(const volatile u16 *)p == E82557_RFD_EL);
    }
}

static u8 *model_rfd(unsigned slot)
{
    return slot < 19 ? dma + E82557_RFD_OFF + slot * E82557_RFD_STRIDE :
                       dma1 + (slot - 19) * E82557_RFD_STRIDE;
}

int module_ref_acquire(struct module_handle h, u32 owner, enum module_ref_kind k, u32 fn)
{
    struct module_record *r = module_record_get(h);
    if (lifetime && k == MODULE_REF_DMA) {
        r->dma_refs++;
        return 1;
    }
    if (lifetime && k == MODULE_REF_TICK) {
        r->tick_refs++;
        return 1;
    }
    r->irq_refs++;
    require(!model_if && k == MODULE_REF_IRQ && fn == (u32)e82557_irq, 1);
    refs++;
    return 1;
}
int module_ref_release(struct module_handle h, enum module_ref_kind k)
{
    struct module_record *r = module_record_get(h);
    if (lifetime && k == MODULE_REF_DMA) {
        require(r->dma_refs, 61);
        r->dma_refs--;
        return 1;
    }
    if (lifetime && k == MODULE_REF_TICK) {
        require(r->tick_refs, 61);
        r->tick_refs--;
        return 1;
    }
    r->irq_refs--;
    require(!model_if && refs == 1, 2);
    refs--;
    return 1;
}
int irq_register(unsigned irq, irq_handler_fn fn, void *arg, unsigned flags)
{
    require(!model_if && refs && !handler, 3);
    if (fail_irq) return IRQ_ERR_BUSY;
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
    u8 *rfd = model_rfd(slot);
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
    require((lifetime || !model_if) && port == nic.base + E82557_SCB_STATUS, 5);
    accesses++;
    unsigned status = causes | (rus << E82557_RUS_SHIFT);
    if (!causes && after_zero) {
        causes = after_zero;
        after_zero = 0;
    }
    return status;
}
unsigned inp(unsigned port)
{
    accesses++;
    if (lifetime && port == nic.base + E82557_EE_CTRL) {
        /* Eight address bits: the six-bit fixed read fails its dummy test.
         * AUTO samples the falling dummy on the eighth address clock. */
        unsigned command_bits = E82557_EE_PREFIX_BITS + E82557_EE_WIDTH8;
        if (ee_clocks < command_bits) return E82557_EE_DO;
        if (ee_clocks == command_bits) return 0;
        static const u16 words[] = {0x0002, 0x3412, 0x7856, 0};
        require(ee_address < 4 && ee_clocks <= command_bits + 16, 69);
        return (words[ee_address] >> (command_bits + 16 - ee_clocks)) & 1 ?
               E82557_EE_DO : 0;
    }
    return cmd_busy;
}
void outp(unsigned port, unsigned value)
{
    if (lifetime && port == nic.base + E82557_EE_CTRL) {
        if (!value) ee_clocks = ee_address = 0;
        if (value & E82557_EE_SK) {
            ee_clocks++;
            if (ee_clocks > E82557_EE_PREFIX_BITS &&
                ee_clocks <= E82557_EE_PREFIX_BITS + E82557_EE_WIDTH8)
                ee_address = (ee_address << 1) | !!(value & E82557_EE_DI);
        }
        return;
    }
    require(lifetime || !model_if, 6);
    accesses++;
    if (port == nic.base + E82557_SCB_INTCTL) {
        mask_writes++;
        mask = value;
    } else if (port == nic.base + E82557_SCB_ACK) {
        require((lifetime || (mask && causes)) && value == causes >> E82557_STAT_SHIFT, 7);
        ack_count++;
        causes = burst ? E82557_STAT_FR : bad_read ? 0xff00 : 0;
        if (burst) burst--;
    } else if (port == nic.base + E82557_SCB_COMMAND &&
               value == e82557_scb_cmd(0, E82557_RU_START)) {
        starts_at = pointer;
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
        cmd_busy = mask = 0;
        rus = busy_stop && requests >= 2 ? E82557_RUS_READY : 0;
    }
}
void cpu_delay_us(u32 us) {}
u32 pci_cfg_read32(u32 b,u32 d,u32 f,u32 r) { return 0; }
int pci_cfg_write16(u32 b,u32 d,u32 f,u32 r,u16 v) { return 0; }
struct kdebug kdebug;
void kprintf(u8 attr, const char *fmt, ...) {}
void pci_bind_set_reason(u8 reason) {}
unsigned long inpd(unsigned port) { return 0; }
int platform_lan_phy_vendor(void) { return 0; }
int pool_dma_alloc(u32 size, u32 align, u32 limit, struct dma_buf *out)
{
    requests++;
    if (fail_second && requests == 2) return DMA_POOL_ERR_NOSPC;
    return dma_pool_state_alloc_buf(&pool, size, align, limit, out);
}
int pool_dma_free(const struct dma_buf *b) { return dma_pool_state_free(&pool, b->pa); }
int dma_alloc(u32 size, u32 align, u32 limit, struct dma_buf *out)
{
    return lan_module_dma_alloc(size, align, limit, out);
}
int dma_free(const struct dma_buf *b) { return lan_module_dma_free(b); }
int dma_mark_leaked(const struct dma_buf *b)
{
    return lifetime ? dma_pool_state_mark_leaked(&pool, b->pa) : 0;
}

static int deliver(void)
{
    unsigned flags = irq_save();
    int rc = handler(3, 0);
    irq_restore(flags);
    return rc;
}

static void split_boundaries(void)
{
    u8 frame[ETH_HLEN + 1];
    u32 len;
    for (unsigned i = 0; i < 23; i++) {
        require(e82557_rfd(&nic.ring, i) == model_rfd(i), 50);
    }
    for (unsigned i = 0; i < 2; i++) {
        unsigned slot = i ? 0 : 19;
        unsigned prev = i ? 22 : 18;
        u32 pa = i ? E82557_RFD_OFF : nic.dma1.pa;
        for (unsigned full = 0; full <= 1; full++) {
            e82557_rx_init(&nic.ring, &nic.rx);
            require(e82557_rd32(model_rfd(prev) + E82557_DESC_LINK) == pa, 51);
            for (unsigned j = 0; j < 23; j++)
                e82557_wr16(model_rfd(j) + E82557_DESC_CMD, j == prev ? E82557_RFD_EL : 0);
            unsigned used = full ? 23 : 1;
            nic.rx.dev = nic.rx.cons = slot;
            for (unsigned j = 0; j < used; j++) complete_frame((slot + j) % 23, 93, 1);
            rx_scan();
            old_cmd = model_rfd(prev) + E82557_DESC_CMD;
            new_cmd = model_rfd(slot) + E82557_DESC_CMD;
            write_count = 0;
            require(!e82557_recv(frame, sizeof(frame), &len) && frame[ETH_HLEN] == 93 &&
                    len == sizeof(frame) && !e82557_rd16(model_rfd(slot)) &&
                    !e82557_rd16(model_rfd(slot) + E82557_DESC_COUNT), 52);
            old_cmd = new_cmd = 0;
            require(write_count == 2 && el_writes[0] == (full ? 0 : 3) &&
                    el_writes[1] == (full ? 3 : 0), 53);
            for (unsigned j = 0; j < 23; j++)
                require(e82557_rd16(model_rfd(j) + E82557_DESC_CMD) ==
                        (j == slot ? E82557_RFD_EL : 0), 54);
            if (full) {
                rus = E82557_RUS_NORES;
                unsigned flags = irq_save();
                require(ru_restart(0) == ISSUE_OK && starts_at == pa, i ? 56 : 55);
                irq_restore(flags);
            }
        }
    }
    e82557_rx_init(&nic.ring, &nic.rx);
    struct NetRxCapacity cap = {1, 1};
    require(nic_ops.rx_capacity(&cap) == NET_CAP_SLOTS && !cap.free_pages &&
            cap.free_slots == 23 && net_bulk_slot_capacity(cap.free_slots, 0) == 22, 69);
    for (unsigned j = 0; j < 22; j++) complete_frame(j, 93, 1);
    nic_ops.rx_capacity(&cap);
    require(cap.free_slots == 1 && !net_bulk_slot_capacity(cap.free_slots, 0), 69);
    complete_frame(22, 93, 1);
    nic_ops.rx_capacity(&cap);
    require(!cap.free_slots && !e82557_recv(frame, sizeof(frame), &len), 69);
    nic_ops.rx_capacity(&cap);
    require(cap.free_slots == 1, 69);
    e82557_rx_init(&nic.ring, &nic.rx);
    require(net_bulk_slot_capacity(nic_credit() / E82557_FRAME_MAX, 0) == 22, 57);
    for (unsigned j = 0; j < 6; j++) complete_frame(j, 93, 1);
    require(net_bulk_slot_capacity(nic_credit() / E82557_FRAME_MAX, 0) == 16, 57);
    e82557_rx_init(&nic.ring, &nic.rx);
    starts = rus = accesses = 0;
}

extern void model_attach_tick(void);
extern int model_detach(void);
static void pool_shapes(void)
{
    struct dma_buf pcm, usb[2], prefix, middle;
    dma_pool_state_init(&pool, 0x10000, 16);
    require(!dma_alloc(E82557_DMA0_END, 16, E82557_DMA_LIMIT, &nic.dma) &&
            !dma_alloc(E82557_DMA1_END, 16, E82557_DMA_LIMIT, &nic.dma1) &&
            !pool_dma_alloc(4 * MEM_PAGE_SIZE, 0, E82557_DMA_LIMIT, &pcm), 67);
    for (unsigned i = 0; i < 2; i++)
        require(!pool_dma_alloc(MEM_PAGE_SIZE, 0, E82557_DMA_LIMIT, &usb[i]), 67);
    for (unsigned i = 0; i < 16; i++) require(pool.used[i], 67);
    require(!dma_free(&nic.dma) && !dma_free(&nic.dma1) && !pool_dma_free(&pcm) &&
            !pool_dma_free(&usb[0]) && !pool_dma_free(&usb[1]), 67);
    /* R4 pre=2: the small allocation must use the two-page prefix. */
    require(!pool_dma_alloc(2 * MEM_PAGE_SIZE, 0, E82557_DMA_LIMIT, &prefix) &&
            !pool_dma_alloc(2 * MEM_PAGE_SIZE, 0, E82557_DMA_LIMIT, &middle) &&
            !pool_dma_free(&prefix) &&
            !pool_dma_alloc(4 * MEM_PAGE_SIZE, 0, E82557_DMA_LIMIT, &pcm) &&
            !dma_alloc(E82557_DMA0_END, 16, E82557_DMA_LIMIT, &nic.dma) &&
            !dma_alloc(E82557_DMA1_END, 16, E82557_DMA_LIMIT, &nic.dma1) &&
            nic.dma.pa == pool.base + 8 * MEM_PAGE_SIZE && nic.dma1.pa == pool.base, 67);
    require(!dma_free(&nic.dma1) && !dma_free(&nic.dma) &&
            !pool_dma_free(&pcm) && !pool_dma_free(&middle), 67);
    require(!pool_dma_alloc(5 * MEM_PAGE_SIZE, 0, E82557_DMA_LIMIT, &prefix) &&
            !pool_dma_alloc(6 * MEM_PAGE_SIZE, 0, E82557_DMA_LIMIT, &middle) &&
            !pool_dma_free(&prefix), 68);
    struct pci_dev device = {.command = E82557_COMMAND_IO, .irq_line = 3};
    device.bar[E82557_IO_BAR] = 0x301;
    requests = 0;
    require(e82557_probe(&device) == PCI_PROBE_DECLINE && requests == 1 &&
            !module_record_get((struct module_handle){0})->dma_refs, 68);
    require(!pool_dma_free(&middle), 68);
}

static void dma_lifetime(void)
{
    struct pci_dev device = {.command = E82557_COMMAND_IO, .irq_line = 3};
    device.bar[E82557_IO_BAR] = 0x301;
    struct module_record *record = module_record_get((struct module_handle){0});
    causes = after_zero = burst = bad_read = 0;
    lifetime = fail_irq = 1;
    pool_shapes();
    requests = 0;
    fail_second = 1;
    dma_pool_state_init(&pool, 0x10000, 16);
    require(e82557_probe(&device) == PCI_PROBE_DECLINE && requests == 2 &&
            !record->dma_refs && !pool.bad_free, 60);
    for (unsigned i = 0; i < 16; i++) require(!pool.used[i], 60);
    fail_second = requests = 0;
    require(e82557_probe(&device) == PCI_PROBE_DECLINE && requests == 2 &&
            !record->dma_refs && !pool.bad_free && nic.dma.pa != nic.dma1.pa, 62);
    for (unsigned i = 0; i < 16; i++) require(!pool.used[i], 62);
    for (unsigned mode = 0; mode < 4; mode++) {
        dma_pool_state_init(&pool, (mode + 2) * 0x10000, 16);
        record->dma_refs = requests = 0;
        busy_stop = mode != 0;
        if (mode == 1) {
            require(e82557_probe(&device) == PCI_PROBE_QUARANTINE, 64);
            require(nic.ring.pa[0] == pool.base + E82557_RFD_OFF &&
                    nic.ring.pa[1] == pool.base + 8 * MEM_PAGE_SIZE &&
                    nic.ring.va[0] == P2V(nic.ring.pa[0]) &&
                    nic.ring.va[1] == P2V(nic.ring.pa[1]), 64);
        } else {
            require(!dma_alloc(E82557_DMA0_END, 16, E82557_DMA_LIMIT, &nic.dma) &&
                    !dma_alloc(E82557_DMA1_END, 16, E82557_DMA_LIMIT, &nic.dma1), 63);
            nic.state = E82557_RUNNING;
            if (!mode) {
                fail_irq = 0;
                require(!lan_module_irq_register(3, e82557_irq, 0, 0), 63);
                model_attach_tick();
                require(lan_module_quiet() && model_detach() && lan_module_release() &&
                        !record->dma_refs && !record->irq_refs && !record->tick_refs &&
                        !pool.bad_free, 63);
                for (unsigned i = 0; i < 16; i++) require(!pool.used[i], 63);
                fail_irq = 1;
                continue;
            }
            if (mode == 2) require(!lan_module_quiet(), 65);
            else {
                nic.state = E82557_RECOVER;
                nic.recover_step = E82557_RS_STOP;
                nic.stop_tries = E82557_STOP_ATTEMPTS - 1;
                nic.reset_begin = nic.stop.reset_seq;
                e82557_tick();
                require(nic.state == E82557_FAILED, 65);
            }
        }
        require(record->dma_refs == 2 && pool.leaked == 2 && !pool.bad_free, 66);
        for (unsigned i = 0; i < 16; i++) require(pool.used[i] == (i < 10), 66);
    }
}

int exercise(void)
{
    u8 frame[ETH_HLEN + 1] = {0};
    u32 len;
    model_if = 1;
    nic.dma.va = dma;
    nic.dma1.va = dma1;
    nic.dma1.pa = 0x40000;
    bind_rx_ring();
    nic.state = E82557_RUNNING;
    e82557_rx_init(&nic.ring, &nic.rx);
    split_boundaries();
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
        u8 *rfd = model_rfd(i);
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
    /* LAN_BULK_DESIGN H3: expired clock with two confirmed frames. */
    for (unsigned i = 0; i < 3; i++)
        complete_frame((nic.rx.dev + i) % E82557_RFD_COUNT, 10 + i, 1);
    require(!io_slice_begin(&slice, IO_PASS_US, 2) &&
            nic_ops.fg_service(&slice) == IO_MORE && nic.rx.ready == 2, 64);
    require(!io_slice_begin(&slice, 1, 10), 64);
    unsigned dev = nic.rx.dev;
    require(!net_bind(&nic_ops), 65);
    require(net_rx_service_slice(&slice) == 1 && slice.units == 0 &&
            nic.rx.ready == 1 && net_rx_queued(NET_RX_LINK) == 1 &&
            !net_rx_take(NET_RX_LINK, frame, sizeof(frame), &len) &&
            frame[ETH_HLEN] == 10, 65);
    require(!nic_ops.rx(frame, sizeof(frame), &len) && frame[ETH_HLEN] == 11, 65);
    nic_ops.fg_service(&slice);
    require(!nic.rx.ready && nic.rx.dev == dev, 66);
    require(!io_slice_begin(&slice, IO_PASS_US, 1) &&
            nic_ops.fg_service(&slice) == IO_MORE &&
            !nic_ops.rx(frame, sizeof(frame), &len) && frame[ETH_HLEN] == 12, 66);
    nic.rnr_pending = 1;
    rus = E82557_RUS_NORES;
    before = starts;
    require(!io_slice_begin(&slice, 1, 10) && nic_ops.fg_service(&slice) == IO_MORE &&
            starts == before && nic.rnr_pending, 67);
    nic.rnr_pending = 0;
    rus = E82557_RUS_READY;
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
    require(kapi_io_pump(IO_PASS_US) >= 0, 32);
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
    dma_lifetime();
    return 0;
}
__asm__(".global _start\n_start:\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
