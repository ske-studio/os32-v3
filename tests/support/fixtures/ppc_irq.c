/* 期待の出所: PPC_IRQ_DESIGN §3・§4・§9 N11-1、共有の再走査は §1-1。 */
#include "mpic.h"
#include "irq.h"
#include "kprintf.h"
#include "tests/support/fixtures/fm_control/check.h"

volatile u32 tick_count, kctx_irq_depth;
u32 ppc_irq_save(void) { return 0; }
void ppc_irq_restore(u32 saved) {}
void arch_cpu_stop(void) { check(0, "invalid topology"); __builtin_unreachable(); }
void ppc_trap_set_handler(u32 vector, void (*handler)(struct ppc_frame *)) {}

static unsigned token = 255, reports[128], recording;
static u32 vectors[128];
static const char *events;

static void event(char c)
{
    if (recording) check(*events++ == c, "MPIC delivery order");
}

u32 pm_mpic_bus_read(u32 address, int little)
{
    if (address == 0x1000) return 127u << 16;
    if (address == 0x200a0) {
        event('I');
        return token;
    }
    if (address >= 0x10000 && address < 0x11000)
        return vectors[(address - 0x10000) / 32];
    return 0;
}

void pm_mpic_bus_write(u32 address, u32 value, int little)
{
    if (address == 0x200b0) {
        check(value == 0, "EOI value");
        event('E');
    } else if (address >= 0x10000 && address < 0x11000 && !(address & 31)) {
        unsigned line = (address - 0x10000) / 32;
        if (recording) {
            check((value & 0x7fffffff) == (0x410000 | line), "level priority vector");
            event(value >> 31 ? 'M' : 'U');
        }
        vectors[line] = value;
    }
}

void kprintf(u8 attr, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    int line = __builtin_va_arg(args, int);
    __builtin_va_end(args);
    check(line == 40 || line == 100 || line == 56 || line == 88, "unexpected IRQ diagnostic");
    reports[line]++;
}

static int handle(unsigned line, void *arg)
{
    check(line == token, "MPIC line");
    event(*(char *)arg);
    return IRQ_HANDLED;
}

static void ipi(struct ppc_frame *frame) { event('P'); }

static void deliver(unsigned vector, const char *expected)
{
    events = expected;
    token = vector;
    pm_mpic_external(0);
    check(!*events, "missing MPIC event");
}

void _start(void)
{
    check(pm_mpic_init(0, PM_MPIC_WINDOW_MIN, PM_MPIC_MMIO_LE) == 0, "init");
    irq_topology_check();
    check(!platform_irq_topology()->dynamic_count && pm_mpic_line_add(128) < 0, "bounds");
    char a = 'A', b = 'B', c = 'C';
    recording = 1;
    events = "MUMUU";
    check(!pm_mpic_line_add(40) && !irq_register(40, handle, &a, 0), "line 40");
    check(!pm_mpic_line_add(100) && !irq_register(100, handle, &b, IRQ_F_SHARED) &&
          !pm_mpic_line_add(100) && !irq_register(100, handle, &c, IRQ_F_SHARED), "shared");
    check(!*events && vectors[40] == 0x410028 && vectors[100] == 0x410064, "unmask");
    deliver(40, "IAE");
    deliver(100, "IBCBCE" /* two passes */);
    pm_mpic_set_ipi_handler(ipi);
    deliver(254, "IPE");
    deliver(255, "I");
    deliver(128, "IE");
    events = "MUM";
    check(!irq_unregister(40, handle, &a) && !irq_unregister(100, handle, &b) &&
          !irq_unregister(100, handle, &c) && !*events, "last mask");
    for (unsigned i = 0; i < 2; ++i) {
        deliver(40, "IE");
        deliver(100, "IE");
        deliver(56, "IE");
        deliver(88, "IE");
    }
    check(reports[40] == 1 && reports[100] == 1 &&
          reports[56] == 1 && reports[88] == 1, "MPIC report once");
    events = "MMMMMM";
    for (unsigned i = 0; i < 6; ++i) check(!pm_mpic_line_add(i), "append");
    check(!pm_mpic_line_add(40) && pm_mpic_line_add(6) < 0 && !*events, "capacity");
    passed();
}
