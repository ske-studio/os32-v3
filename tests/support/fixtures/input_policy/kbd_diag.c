/* Exercise the actual provider's slots through the KAPI-facing input service. */
#include "input_service.h"
#ifdef KDEBUG_MEASURE
#include "kdebug_resident_contract.h"
struct kdebug kdebug;
#endif
#ifdef __PPC__
#include "sys/platform/powermac/input_boot.c"
#else
#include "sys/platform/pc98/input/kbd.c"
#include "sys/platform/pc98/d2_bind.c"
#include "sys/dev/input/kbd_status.c"
#include "sys/dev/input/kbd_dlog.c"

static u8 status, data, written, captured;
static unsigned reads, status_reads, writes, captures, irq_enabled, guest, guest_bytes;
unsigned input_test_irq;
u8 kbd_host_bios_shift;
volatile u8 kbd_shift_state;

static inline unsigned inp(unsigned port)
{
    if (port == KBD_CMD) {
        status_reads++;
        return status;
    }
    if (port != KBD_DATA) __builtin_trap();
    reads++;
    status &= ~KBD_STAT_RXRDY;
    return data;
}
static inline void outp(unsigned port, unsigned value)
{
    if (port != KBD_CMD || value != 0x16) __builtin_trap();
    written = value;
    writes++;
}

#include "sys/hal/input/usb_input.c"

static unsigned checked[3];
void __real_input_stop_check(int, u8, int, int, int (*)(void));
void __wrap_input_stop_check(int origin, u8 code, int down, int repeat, int (*consume)(void))
{
    checked[origin]++;
    __real_input_stop_check(origin, code, down, repeat, consume);
}
static int native_held, usb_held;
int kbd_hal_capture(u8 code)
{
    captured = code;
    captures++;
    kbd_shift_state = SHIFT_KANA;
    return native_held;
}
u8 input_held_key(u8 src, u16 code) { return usb_held; }
int input_capture_key(const KmKey *key) { return 0; }
int legacy_active(void) { return guest; }
int legacy_kbd_push(u8 code) { if (code != data) __builtin_trap(); guest_bytes++; return 1; }
static unsigned ctrl, registered_stop, stops, aborts;
int legacy_consume_stop(void)
{
    if (!registered_stop) return 0;
    ++stops;
    return 1;
}
void legacy_request_exit(void) { guest = 0; }
int input_key_pressed(u8 sc) { return ctrl && sc == KEY_CTRL; }
void ring3_abort_request(void) { ++aborts; }
void input_legacy_register(const struct InputLegacyProvider *provider) {}
void legacy_cooked_flush(void) {}
void legacy_cooked_reset_dropped(void) {}
void legacy_raw_flush(void) {}
void kbd_hal_init(u8 locks) { kbd_shift_state = locks; }
void irq_enable(unsigned irq) { if (irq != 1) __builtin_trap(); irq_enabled++; }
void __cdecl kprintf(u8 attr, const char *fmt, ...) {}
#endif

static int all_bytes(const void *ptr, unsigned size, u8 expected)
{
    const u8 *bytes = ptr;
    for (unsigned i = 0; i < size; ++i)
        if (bytes[i] != expected) return 0;
    return 1;
}

static int unavailable(KbdDiag *snap, KbdDiagLogEnt *log)
{
    return input_diag(snap) == OS32_ERR_NOSYS &&
           input_diag_log(0, log, 1) == OS32_ERR_NOSYS &&
           all_bytes(snap, sizeof(*snap), 0xa5) &&
           all_bytes(log, sizeof(*log) * KBD_DLOG_CAP, 0x5a);
}

int probe(void)
{
    KbdDiag snap;
    KbdDiagLogEnt log[KBD_DLOG_CAP];
    __builtin_memset(&snap, 0xa5, sizeof(snap));
    __builtin_memset(log, 0x5a, sizeof(log));
#ifdef __PPC__
    const InputOps diag_ops = { .diag = ops.diag, .diag_log = ops.diag_log };
    input_register(&diag_ops);
    if (input_diag(NULL) != OS32_ERR_NOSYS || input_diag_log(0, NULL, 0) != OS32_ERR_NOSYS) return 1;
#else
    const InputOps diag_ops = { .diag = pc98_input.diag, .diag_log = pc98_input.diag_log };
    input_register(&diag_ops);
    if (input_diag(NULL) != OS32_ERR_INVAL || input_diag_log(0, NULL, 1) != OS32_ERR_INVAL ||
        input_diag_log(0, log, 0) != OS32_ERR_INVAL) return 1;
    status = KBD_STAT_RXRDY;
    kbd_host_bios_shift = BIOS_KB_SHIFT_CAPS;
    kbd_init();
    if (kbd_shift_state != SHIFT_CAPS || !irq_enabled || reads != 1 || writes != 1) return 2;
#ifdef KDEBUG_MEASURE
    if (status_reads != 4) return 3;
#else
    if (status_reads != 2) return 3;
#endif
    if (kbd_irq_handler() || reads != 1 || captures) return 4;
    status = KBD_STAT_PE | KBD_STAT_RXRDY;
    if (kbd_irq_handler() || reads != 2 || captures || writes != 2) return 5;
    status = KBD_STAT_OE | KBD_STAT_RXRDY;
    data = 0x72;
    guest = 1;
    kbd_gui_mode = 1;
    if (!kbd_irq_handler() || captured != data || captures != 1 ||
        writes != 3 || reads != 3 || guest_bytes != 1) return 6;
    status = KBD_STAT_RXRDY;
    data = 0xf2;
    if (!kbd_irq_handler() || captured != data || captures != 2 || reads != 4 || writes != 3) return 7;
    unsigned before = status_reads;
#endif
    if (!unavailable(&snap, log)) return 8;
#ifdef KDEBUG_MEASURE
    kdebug.state = KDEBUG_INIT_FAILED;
    if (!unavailable(&snap, log)) return 13;
#ifdef __PPC__
    if (input_diag(NULL) != OS32_ERR_NOSYS || input_diag_log(0, NULL, 0) != OS32_ERR_NOSYS) return 14;
    kdebug.state = KDEBUG_RUNNING;
    if (!unavailable(&snap, log) || input_diag(NULL) != OS32_ERR_NOSYS ||
        input_diag_log(0, NULL, 0) != OS32_ERR_NOSYS) return 15;
#endif
#endif
#ifndef __PPC__
    if (status_reads != before) return 9;
#ifdef KDEBUG_MEASURE
    kdebug.state = KDEBUG_RUNNING;
    status = 0x85;
    if (input_diag(&snap) || snap.irq_count != 4 || snap.empty_count != 1 || snap.err_count != 1 ||
        snap.overrun_count != 1 || snap.flushed != 1 || snap.cmd != written ||
        snap.init_st_before != KBD_STAT_RXRDY || snap.init_st_after != 0 || snap.now_st != 0x85 ||
        snap.last_st != KBD_STAT_RXRDY || snap.last_code != data || status_reads != before + 1) return 10;
    if (input_diag_log(0, log, KBD_DLOG_CAP) != 2 || log[0].seq != 1 || log[0].code != 0x72 ||
        log[0].mods != SHIFT_KANA || log[0].flags != (KBD_DLOG_F_V86|KBD_DLOG_F_OVERRUN|KBD_DLOG_F_GUI) ||
        log[1].seq != 2 || log[1].code != 0xf2 || log[1].flags != KBD_DLOG_F_GUI) return 11;
    for (unsigned i = 0; i < 65536; i++) {
        status = KBD_STAT_OE | KBD_STAT_RXRDY;
        kbd_irq_handler();
    }
    if (input_diag(&snap) || snap.overrun_count != 65535 ||
        input_diag_log(0, log, KBD_DLOG_CAP) != KBD_DLOG_CAP ||
        log[0].seq != 65539 - KBD_DLOG_CAP || log[KBD_DLOG_CAP - 1].seq != 65538 ||
        input_test_irq) return 12;
#endif
    checked[INPUT_ORIGIN_NATIVE] = 0;
    ctrl = registered_stop = 1;
    kbd_deliver(KEY_STOP);
    kbd_deliver(KEY_STOP | SCANCODE_BREAK);
    if (stops != 1 || aborts) return 16;
    registered_stop = 0;
    kbd_deliver(KEY_STOP);
    if (stops != 1 || aborts != 1) return 17;
    if (!checked[INPUT_ORIGIN_NATIVE]) return 18;
    slots[USBP_INPUT_KBD][0] = (struct usb_source){1, 1};
    usb_input_usage(1, 0x48, 1, 0);
    if (!checked[INPUT_ORIGIN_USB] || aborts != 2) return 19;
    usb_input_usage(1, 0x48, 0, 0);
    usb_input_usage(1, 0x48, 1, 1);
    usb_input_usage(1, KEY_STOP, 1, 0);
    native_held = usb_held = 1;
    usb_input_usage(1, 0x48, 1, 0);
    kbd_deliver(KEY_STOP);
    native_held = usb_held = 0;
    kbd_gui_mode = kbd_stop_suppressed = 1;
    kbd_deliver(KEY_STOP);
    usb_input_usage(1, 0x48, 1, 0);
    ctrl = kbd_gui_mode = 0;
    kbd_deliver(KEY_STOP);
    usb_input_usage(1, 0x48, 1, 0);
    if (aborts != 2) return 20;
#endif
    return 0;
}
