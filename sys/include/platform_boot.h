#ifndef PLATFORM_BOOT_H
#define PLATFORM_BOOT_H
/* Capture is connected in stage G; IRQ stages preserve IF. */
void platform_boot_capture(void);
void platform_boot_irq_controller(void);
void platform_boot_reserve(void);
int platform_boot_devices(void);
void platform_boot_root_ready(void);
void platform_boot_display(void);
void platform_boot_peripherals(void);
void platform_boot_finish(void);
#endif
