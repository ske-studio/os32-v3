#include "sys/hal/input/input_service.h"
#include "sys/hal/input/in2_int.h"
#include "kbd_contract.h"

static int services_public, gui, reads, shifts, toggles, fep_reads;
static int g_ime_reader_owner;
static struct { int mode, key_shift; } g_ime;

static int wait_key(int interruptible) { ++reads; return 100 + interruptible; }
static int poll_key(void) { ++reads; return 0x1234; }
static int poll_char(void) { ++reads; return 'a'; }
static u8 shift(void) { ++shifts; return SHIFT_SHIFT; }
/* Old platform entry points deliberately disagree with the registered table. */
int kbd_trygetkey(void) { return -1; }
volatile u8 kbd_shift_state;
static int con_sink_is_enabled(void) { return gui; }
static int ring3_call_from_user(void) { return 0; }
static int res_owner_get(void) { return 0; }
static void ring3_abort_check(void) {}
static void ime_prepare_cui_input(void) {}
static int ime_take_cancel(void) { return 0; }
static int ime_delivery_take(void) { return -1; }
static int ime_commit_take(void) { return -1; }
static void ime_cancel_input(void) {}
static void ime_publish_state(void) {}
static void ime_toggle(void) { ++toggles; }
static int ime_delivery_process(int key) { return key + 1; }
int fep_read_try(int *key)
{
    ++fep_reads;
    *key = (KEY_SPACE << 8) | ' ';
    return IR_KEY;
}
int fep_read_wait(int intr, int *key, u32 *tick, int resume)
{
    return IR_INTERRUPTED;
}
#include "sys/kern/ime/ime_cui_process.inc"
#include "readers.inc"

int probe(void)
{
    static const InputOps ops = { .getkey_wait = wait_key, .trygetkey = poll_key,
                                  .trygetchar = poll_char, .shift_state = shift };
    input_register(&ops);
    if (ime_trygetkey() != 0x1234) return 1;
    if (ime_getkey() != 100 || ime_getkey_kapi() != 101) return 2;
    services_public = gui = g_ime.mode = 1;
    if (ime_getkey() != 100 || ime_getkey_kapi() != 101 ||
        ime_getchar() != 100 || ime_getchar_kapi() != 101) return 3;
    if (ime_trygetchar() != 'a' || ime_trygetkey() != 0x1234 ||
        reads != 9 || fep_reads || shifts || toggles) return 4;
    gui = 0;
    if (ime_trygetkey() != -1 || fep_reads != 1 || shifts != 1 || toggles != 1) return 5;
    return 0;
}
