/* Cooperative serial service. Register a complete resident table at boot. */
#ifndef OS32_PORT_SERVICE_H
#define OS32_PORT_SERVICE_H
#include "types.h"

typedef struct PortOps {
    void (*init)(u32 baud);
    /* String TX uses a raw byte sender and optional pacing after each
     * attempted byte (count starts at one). */
    int (*putchar)(char c);
    void (*puts_pace)(unsigned int count);
    int (*getchar_kapi)(void);
    int (*putchar_kapi)(char c);
    int (*trygetchar)(void);
    int (*is_initialized)(void);
    int (*init_vfast)(u32 baud);
    int (*get_status)(u32 *mode, u32 *baud, u32 *fifo);
    void (*diag)(u32 *oe, u32 *fe, u32 *pe, u32 *overflow);
    void (*puts)(const char *str);
    void (*gate_set)(int on);
    int (*gate_put)(const u8 *buf, u32 n);
    int (*gate_get)(void);
    u32 (*hold_take)(u8 *buf, u32 max);
    u32 (*hold_dropped)(void);
} PortOps;

void port_puts(const char *str);
void port_gate_set(int on);
int port_gate_put(const u8 *buf, u32 n);
int port_gate_get(void);
u32 port_hold_take(u8 *buf, u32 max);
u32 port_hold_dropped(void);
int port_putchar(char c);
void port_register(const PortOps *ops);
void port_init(u32 baud);
void port_puts_kapi(const char *str);
int port_getchar_kapi(void);
int port_putchar_kapi(char c);
int port_trygetchar(void);
int port_is_initialized(void);
int port_init_vfast(u32 baud);
int port_get_status(u32 *mode, u32 *baud, u32 *fifo);
void port_diag_get(u32 *oe, u32 *fe, u32 *pe, u32 *overflow);
#endif
