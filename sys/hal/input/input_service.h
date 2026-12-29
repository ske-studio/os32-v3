/* Cooperative input interface. Register a complete resident table at boot,
 * before IRQ publication; no runtime replacement or ownership transfer. */
#ifndef OS32_INPUT_SERVICE_H
#define OS32_INPUT_SERVICE_H

#include "../../include/types.h"
#include "os32_kapi_shared.h"
#include "../../include/kbd.h"
#include "keymap.h"

typedef struct InputOps {
    u32 irq; /* Configured line, supplied by the platform; no hardware probe. */
    int (*terminal_try)(void);
    int (*terminal_peek)(void);
    int (*diag)(KbdDiag *out);
    int (*diag_log)(u32 after_seq, KbdDiagLogEnt *out, int max);
} InputOps;

int input_bridge_boot(u8 machine, const KmBackend *native);
int input_terminal_enabled(void);
u32 input_irq(void);
void input_register(const InputOps *ops);
int input_getkey(void);
int input_trygetchar(void);
int input_trygetkey(void);
int input_peekkey(void);
int input_trygetchar_local(void);
int input_getchar_kapi(void);
int input_getkey_kapi(void);
int input_getkey_wait(int interruptible);
int input_is_pressed(int scancode);
int input_trygetrawkey(void);
u32 input_get_modifiers(void);
u32 input_dropped_count(void);
u8 input_shift_state(void);
void input_set_gui_mode(int on);
void input_discard_stop(void);
int input_diag(KbdDiag *out);
int input_diag_log(u32 after_seq, KbdDiagLogEnt *out, int max);

#endif /* OS32_INPUT_SERVICE_H */
