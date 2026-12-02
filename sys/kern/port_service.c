/* Serial service; UART state, gates and hardware pacing stay in the driver. */
#include "port_service.h"
#include "console_output.h"
#include "exec_wait_contract.h"
#include "os32_kapi_shared.h"

static void port_empty_init(u32 baud) { (void)baud; }
static int port_empty_getchar(void) { return -1; }
static int port_empty_putchar(char c) { (void)c; return OS32_ERR_NOSYS; }
static int port_empty_initialized(void) { return 0; }
static int port_empty_vfast(u32 baud) { (void)baud; return OS32_ERR_NOSYS; }
static void port_empty_diag(u32 *oe, u32 *fe, u32 *pe, u32 *overflow)
{
    if (oe) *oe = 0;
    if (fe) *fe = 0;
    if (pe) *pe = 0;
    if (overflow) *overflow = 0;
}
static int port_empty_status(u32 *mode, u32 *baud, u32 *fifo)
{
    port_empty_diag(mode, baud, fifo, 0);
    return OS32_ERR_NOSYS;
}
static const PortOps port_empty_port = {
    .init = port_empty_init,
    .getchar_kapi = port_empty_getchar, .putchar_kapi = port_empty_putchar,
    .trygetchar = port_empty_getchar, .is_initialized = port_empty_initialized,
    .init_vfast = port_empty_vfast, .get_status = port_empty_status, .diag = port_empty_diag,
};
static const PortOps *port_provider = &port_empty_port;
static const ConOutputOps port_empty_output = { .putchar = port_empty_putchar };
static const ConOutputOps *output_provider = &port_empty_output;

void port_puts(const char *str)
{
    if (port_provider->puts) port_provider->puts(str);
}
void port_gate_set(int on)
{
    if (port_provider->gate_set) port_provider->gate_set(on);
}
int port_gate_put(const u8 *buf, u32 n)
{
    return port_provider->gate_put ? port_provider->gate_put(buf, n) : -1;
}
int port_gate_get(void)
{
    return port_provider->gate_get ? port_provider->gate_get() : -1;
}
u32 port_hold_take(u8 *buf, u32 max)
{
    return port_provider->hold_take ? port_provider->hold_take(buf, max) : 0;
}
u32 port_hold_dropped(void)
{
    return port_provider->hold_dropped ? port_provider->hold_dropped() : 0;
}
int port_putchar(char c)
{
    return port_provider->putchar ? port_provider->putchar(c) : -1;
}
void port_register(const PortOps *ops) { port_provider = ops; }
void port_init(u32 baud) { port_provider->init(baud); }
void port_puts_kapi(const char *str)
{
    const PortOps *ops = port_provider;
    unsigned int count = 0;

    if (!ops->putchar) return;
    while (*str) {
        if (ring3_wait_pending()) {
            ring3_abort_check();
            return;
        }
        ops->putchar(*str++);
        if (ops->puts_pace) ops->puts_pace(++count);
    }
}
int port_getchar_kapi(void) { return port_provider->getchar_kapi(); }
int port_putchar_kapi(char c) { return port_provider->putchar_kapi(c); }
int port_trygetchar(void) { return port_provider->trygetchar(); }
int port_is_initialized(void) { return port_provider->is_initialized(); }
int port_init_vfast(u32 baud) { return port_provider->init_vfast(baud); }
int port_get_status(u32 *mode, u32 *baud, u32 *fifo)
{ return port_provider->get_status(mode, baud, fifo); }
void port_diag_get(u32 *oe, u32 *fe, u32 *pe, u32 *overflow)
{ port_provider->diag(oe, fe, pe, overflow); }
void con_output_register(const ConOutputOps *ops) { output_provider = ops; }
int con_output_putchar(char c) { return output_provider->putchar(c); }
