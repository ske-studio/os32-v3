/* Nonblocking character-terminal selection; providers remain resident. */
#include "../hal/input/in2_int.h"
#include "exec/exec.h"
#include "exec_wait_contract.h"
#include "kernel_tick.h"
#if OS32_HOOK_IME
#include "../input/input_context.h"
#endif
#include "io.h"

static const struct InputLegacyProvider *legacy;

void input_legacy_register(const struct InputLegacyProvider *provider)
{
    legacy = provider;
}

const struct InputLegacyProvider *input_legacy_provider(void) { return legacy; }

/* The producer has already evaluated terminal input. Keep the pending check
 * and the terminal pop under the same IRQ exclusion. */
enum InputReadStep input_legacy_byte(enum InputByteSource source, int peek, int interruptible,
                                    int cancel, int *key)
{
    int gui = source == IL_GUI_EVALUATED;
    int (*read_byte)(void) = gui
        ? (peek ? legacy->inject_peek : legacy->inject_try)
        : (peek ? legacy->terminal_peek : legacy->terminal_try);
    if (!read_byte) return IR_EMPTY;
    if (gui || peek) {
        *key = read_byte();
        return *key < 0 ? IR_EMPTY : IR_KEY;
    }
    unsigned flags = irq_save();
    if (interruptible && ring3_wait_pending()) {
        irq_restore(flags);
        return IR_INTERRUPTED;
    }
#if OS32_HOOK_IME
    if (cancel && input_ime_cancel_pending()) {
        irq_restore(flags);
        return IR_RECHECK;
    }
#else
    (void)cancel;
#endif
    *key = read_byte();
    irq_restore(flags);
    return *key < 0 ? IR_EMPTY : IR_KEY;
}

static int legacy_read(int mode, int peek, int cancel, int *recheck)
{
    const struct InputLegacyProvider *p = legacy;
    int (*read_key)(void);
    int key;

    if (!p) return -1;
    if (p->gui_active && p->gui_active()) {
        if (mode == IL_LOCAL_CHAR) return -1;
        if (input_legacy_byte(IL_GUI_EVALUATED, peek, 0, 0, &key) == IR_KEY) return key;
        if (!peek) (void)exec_park_poll(tick_count);
        return -1;
    }
    if (mode != IL_LOCAL_CHAR && p->terminal_enabled && p->terminal_enabled()) {
        enum InputReadStep step = input_legacy_byte(IL_TERMINAL, peek, 1, cancel, &key);
        if (step == IR_KEY) return key;
        if (step == IR_INTERRUPTED) return -1;
        if (step == IR_RECHECK) {
            if (cancel) *recheck = 1;
            return -1;
        }
    }
    if (!peek && p->read_cooked) {
        enum InputReadStep step;
        do {
            step = p->read_cooked(cancel, 1, &key);
        } while (step == IR_RECHECK && !cancel);
        if (step == IR_RECHECK) *recheck = 1;
        if (step != IR_KEY) return -1;
        return mode == IL_KEY ? key : key & 0xff;
    }
    read_key = peek ? p->peek_key : p->try_key;
    key = read_key ? read_key() : -1;
    return key < 0 || mode == IL_KEY ? key : key & 0xff;
}

int input_legacy_try(int mode) { return legacy_read(mode, 0, 0, 0); }
int input_legacy_peek(int mode) { return legacy_read(mode, 1, 0, 0); }

int fep_read_try(int *key)
{
    int recheck = 0;
    if (legacy && legacy->wait_prepare) legacy->wait_prepare();
    *key = legacy_read(IL_KEY, 0, 1, &recheck);
    return recheck ? IR_RECHECK : *key >= 0 ? IR_KEY : IR_EMPTY;
}
