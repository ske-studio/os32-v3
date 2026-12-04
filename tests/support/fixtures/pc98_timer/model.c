/* Model only the two counters, the PIC selection, IF and the pending bit. */
__asm__(".macro rdtsc\n mov model_cycles,%eax\n mov model_cycles+4,%edx\n.endm");
#include "sys/platform/pc98/tsc_clock.c"
#include "sys/platform/pc98/clock_source.c"
#include "sys/platform/pc98/timer.c"
#include "sys/platform/pc98/pic.c"

unsigned long long model_cycles;
unsigned enabled = 1;
int has_tsc = 1;
volatile u32 kctx_irq_depth;
static u32 now_ms, raw = 1, requests;
static unsigned selection[2], port_ops, byte_index;
static int pending, cross_reload, isr_bit;
static unsigned eois, irr_reads;
extern void irq_stub_7(void);
static const struct io_desc *provider;
static const struct pit_setup setup = {
    .valid = 1, .mode = PIT_MODE_TIMER0, .clk_hz = 2000000, .reload = 2000
};

static void require(int ok, const char *why)
{
    if (ok) return;
    unsigned len = 0;
    while (why[len]) ++len;
    __asm__ volatile("int $0x80" :: "a"(4), "b"(2), "c"(why), "d"(len) : "memory");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(1));
    __builtin_unreachable();
}

void outp(unsigned port, unsigned value)
{
    ++port_ops;
    if (value == OCW2_EOI && port == PIC1_CMD) ++eois;
    else if (port == PIC1_CMD || port == PIC2_CMD)
        selection[port == PIC2_CMD] = value;
    if (port == PIT_MODE) byte_index = 0;
}
unsigned inp(unsigned port)
{
    ++port_ops;
    if (port == PIC1_CMD) {
        if (selection[0] == OCW3_ISR) return isr_bit;
        require(selection[0] == OCW3_IRR, "master IRR selection");
        ++irr_reads;
        return cross_reload && !(irr_reads & 1);
    }
    if (port == PIC2_CMD) {
        require(selection[1] == OCW3_ISR, "slave ISR selection");
        return isr_bit;
    }
    require(port == PIT_CNTR0, "unexpected port");
    return (setup.reload >> (8 * byte_index++)) & 255;
}
const struct pit_setup *pit_get_setup(void) { return &setup; }
u32 tick_clock_ms(void) { return now_ms; }
void tick_clock_raw(u32 *lo, u32 *hi) { *lo = raw; *hi = 0; }
int io_register(const struct io_desc *d) { provider = d; return 0; }
void io_request(u32 id)
{
    require(id == IO_SVC_TSC_CALIBRATE, "wrong provider");
    ++requests;
    pending = 1;
}
static void dispatch(void)
{
    if (!pending) return;
    pending = 0;
    if (provider->step(0, 0) == IO_MORE) io_request(provider->id);
}
static void advance(unsigned ms, unsigned pit_ms)
{
    now_ms += ms;
    raw += pit_ms;
    model_cycles += 100000ull * pit_ms;
}
static u32 public_us(void)
{
    u32 lo, hi;
    require(platform_clock_read_us(&lo, &hi) == 0 && !hi, "public clock");
    return lo;
}
void _start(void)
{
    clock_config_rc = 0;
    pic_init();
    for (isr_bit = 0; isr_bit <= 128; isr_bit += 128) {
        irq_stub_7();
        require(selection[0] == OCW3_IRR && eois == !!isr_bit, "master IRR restore");
        require(platform_irq_slave_last_in_service() == !!isr_bit, "IRQ15 decision");
        require(selection[1] == OCW3_IRR, "slave IRR restore");
    }
    port_ops = 0;
    require(public_us() == 1000 && port_ops == 5, "five PIT sample operations");
    cross_reload = 1;
    u32 lo = 42, hi = 7;
    require(platform_clock_read_us(&lo, &hi) == OS32_ERR_AGAIN &&
            lo == 42 && hi == 7, "reload across latch");
    cross_reload = 0;
    /* floor((raw * reload + reload - count) * 1000000 / clk_hz) */
    unsigned int pit_lo, pit_hi;
    time_us_from64(U32_MAX, 0, 15, 1997, SYSCLK_1997, &pit_lo, &pit_hi);
    require(join(pit_lo, pit_hi) == 4295397481018ULL, "PIT conversion across high word");
    time_us_from64(0, 1, 1234, 2458, SYSCLK_2458, &pit_lo, &pit_hi);
    require(join(pit_lo, pit_hi) == 4295666347164ULL, "PIT conversion across high word");
    now_ms = 0u - 200u;
    require(!pc98_tsc_init() && requests == 1, "initial request");
    enabled = 0;
    require(provider->step(0, 0) == IO_MORE && !work_started, "disabled foreground");
    enabled = 1;
    dispatch();
    unsigned first_ops = port_ops;
    for (unsigned i = 0; i < 19; ++i) {
        advance(10, 10);
        dispatch();
    }
    require(port_ops == first_ops, "early calibration sample");
    for (unsigned i = 0; i < 3; ++i) advance(10, 10);
    dispatch();
    require(collected == 1, "220 ms calibration window");
    for (unsigned i = 0; i < 4; ++i) {
        advance(200, i == 0 ? 180 : 200);
        dispatch();
    }
    require(pc98_tsc_ready(), "180 ms calibration window");
    require(!pending, "READY calibration request");
    unsigned ready_requests = requests, ready_ops = port_ops;
    u32 previous = public_us();
    for (unsigned i = 0; i < 1200; ++i) {
        advance(10, 10);
        model_cycles += 1000000; /* Double the running TSC rate. */
        dispatch();
        require(requests == ready_requests, "READY calibration request");
        u32 current = public_us();
        require(current > previous && pc98_tsc_ready(), "READY clock progress");
        previous = current;
    }
    require(port_ops == ready_ops, "READY PIT sample");
    require(!pc98_tsc_init(), "restart");
    dispatch();
    advance(207, 207);
    dispatch();
    advance(1793, 1793);
    unsigned before = port_ops;
    dispatch();
    require(state == TSC_OFF && before == port_ops, "two second boot limit");
    previous = public_us();
    advance(10, 10);
    require(public_us() == previous + 10000 && !pending, "PIT fallback progress");
    has_tsc = 0;
    require(pc98_tsc_init() == OS32_ERR_NOSYS && !pending, "absent TSC");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(0));
    __builtin_unreachable();
}
