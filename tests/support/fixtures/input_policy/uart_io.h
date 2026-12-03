/* Substitute PC-98 I/O for the USART and PIC in the policy host check. */
unsigned uart_in(unsigned port);
void uart_out(unsigned port, unsigned value);
static inline unsigned inp(unsigned port) { return uart_in(port); }
static inline void outp(unsigned port, unsigned value) { uart_out(port, value); }
static inline unsigned inpw(unsigned port) { return uart_in(port); }
static inline void io_wait(void) {}
