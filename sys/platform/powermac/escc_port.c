/* ESCC port and emergency output.
 * ESCC protocol: escc.c (NetBSD zs.c:905-923); ordering:
 * sys/arch/ppc/entry.S:86-95. PEM 7.5: real data accesses are cached,
 * so emergency output also requires DR=1 and the I/G aperture. */
#include "arch_io.h"
#include "console_output.h"
#include "ofw.h"
#include "port_service.h"
#include "kstring.h"
#include "con_sink.h"
#include "pm_console.h"
#include "sys/kern/irq/irq.h"
#include "rh_observe.h"
static struct pm_escc serial;
/* The first timeout ends transmission: polling again would cost the full
 * limit per write. Reception keeps the channel. */
static int serial_dead;
static int serial_write(void *ctx, const char *bytes, u32 n)
{
    if (serial_dead) return -1;
    if (pm_escc_write(ctx, bytes, n) == 0) return 0;
    serial_dead = 1;
    return -1;
}
/* Zilog UM0109 §3, BRG time constant with the MacIO 3.6864 MHz RTxC
 * and x16 async clock (NetBSD macppc zs.c:303,321,669-673). */
enum {
    ESCC_RTXC_HZ = 3686400,
    ESCC_BRG_RATE = ESCC_RTXC_HZ / (2 * 16),
    ESCC_WR4 = 4,
    ESCC_WR4_ASYNC_1STOP_X16 = 0x44,
    ESCC_WR11 = 11,
    ESCC_WR11_TX_RX_BRG = 0x50,
    ESCC_WR12 = 12,
    ESCC_WR13 = 13,
    ESCC_WR14 = 14,
    ESCC_WR14_BRG_RTXC = 0x00,
    ESCC_WR14_BRG_ENABLE = 0x01,
};
static u32 escc_baud;

static void escc_write_register(unsigned reg, unsigned value)
{
    ppc_store8(serial.csr, reg);
    ppc_store8(serial.csr, value);
}

static int escc_port_init_vfast(u32 baud)
{
    if (serial_dead || !baud || baud > ESCC_BRG_RATE / 2 || ESCC_BRG_RATE % baud)
        return -2;
    if (baud == escc_baud)
        return -1;

    unsigned time_constant = ESCC_BRG_RATE / baud - 2;
    if (time_constant > 0xffff || pm_escc_drain(&serial))
        return -2;

    escc_write_register(ESCC_WR14, ESCC_WR14_BRG_RTXC);
    escc_write_register(ESCC_WR4, ESCC_WR4_ASYNC_1STOP_X16);
    escc_write_register(ESCC_WR11, ESCC_WR11_TX_RX_BRG);
    escc_write_register(ESCC_WR12, time_constant & 0xff);
    escc_write_register(ESCC_WR13, time_constant >> 8);
    escc_write_register(ESCC_WR14, ESCC_WR14_BRG_RTXC | ESCC_WR14_BRG_ENABLE);
    escc_baud = baud;
    return -1; /* The exact rate runs on ESCC's normal clock path. */
}

static void escc_port_init(u32 baud) { (void)escc_port_init_vfast(baud); }
/* 起動の写しは、端末が開くまで画面にも描く。開いた後は putc が何もしない。
 * 割り込みの中では、停止の理由だけを描く。 */
static int escc_port_putchar(char c)
{
    if (!con_sink_is_enabled() && (!kctx_irq_depth || pm_console_halted)) pm_rh_text_putc(c);
    return serial_write(&serial, &c, 1);
}
static int escc_port_initialized(void) { return escc_baud != 0; }

static int escc_port_status(u32 *mode, u32 *baud, u32 *fifo)
{
    if (mode) *mode = 0;
    if (baud) *baud = escc_baud;
    if (fifo) *fifo = 1; /* ESCC hardware receive FIFO. */
    return escc_baud ? 0 : -1;
}

static void escc_port_puts(const char *str) { (void)serial_write(&serial, str, kstrlen(str)); }

static const PortOps escc_port = {
    .init = escc_port_init, .puts = escc_port_puts,
    .getchar_kapi = pm_escc_getchar_kapi,
    .putchar = escc_port_putchar,
    .putchar_kapi = escc_port_putchar,
    .trygetchar = pm_escc_trygetchar,
    .is_initialized = escc_port_initialized,
    .init_vfast = escc_port_init_vfast,
    .get_status = escc_port_status,
    .diag = pm_escc_diag,
};

int pm_escc_port_init(u32 csr_alias, u32 data_alias)
{
    port_register(&escc_port);
    serial_dead = !csr_alias || !data_alias;
    if (serial_dead) return -1;
    serial.csr = csr_alias;
    serial.data = data_alias;
    pm_escc_rx_bind(&serial);
    return 0;
}

static void emergency_puts(const char *s) { if (serial.csr) escc_port_puts(s); }
static int emergency_gate(void) { return 0; }
const EmergencyOps emergency_output = { emergency_puts, emergency_gate };
