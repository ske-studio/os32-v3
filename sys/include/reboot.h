#ifndef OS32_REBOOT_H
#define OS32_REBOOT_H

/* Caller owns the hook and its context until reboot. Register once at boot. */
struct reboot_hook {
    int (*run)(void *);
    void *context;
    struct reboot_hook *next;
};
void sys_register_reboot(struct reboot_hook *hook);

#endif
