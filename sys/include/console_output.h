#ifndef OS32_CONSOLE_OUTPUT_H
#define OS32_CONSOLE_OUTPUT_H

/* Link-time fixed provider, callable before registration and with IF=0.
 * No allocation, locks, console, hlt or calibrated waits in these operations. */
typedef struct EmergencyOps {
    void (*puts_polled)(const char *str);
    int (*gate_active)(void);
} EmergencyOps;
extern const EmergencyOps emergency_output;
#endif
