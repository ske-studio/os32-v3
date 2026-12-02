/* x86 V86 service adapter; native frames and session state stay here. */
#include "legacy_guest.h"
#include "av_contract.h"
#include "kapi_call.h"
#include "os32_kapi_slots.h"
#include "v86.h"
#include "v86_mem.h"
#include "v86_module.h"
#include "v86_kbd.h"
#include "v86_mouse.h"
#include "v86_call.h"
#include "x86_flags.h"

int legacy_init(void) { return v86_module_load(); }
int legacy_active(void) { return v86_is_active() || v86_session.soft_input; }
void legacy_mouse_move(i16 dx, i16 dy)
{
    if (v86_session.mouse_started && legacy_active()) v86_mouse_move(dx, dy);
}
void legacy_mouse_buttons(u8 mask)
{
    if (v86_session.mouse_started && legacy_active()) v86_mouse_buttons(mask);
}
int legacy_pinned(void) { return v86_call_pinned(); }
int legacy_session_open(void) { return v86_session.open; }
int legacy_closing(void) { return v86_session.closing; }
void legacy_abort_begin(void) { v86_session.aborting = 1; }
void legacy_end(void) { v86_session_end(); }
void legacy_cleanup(void) { v86_call_cleanup(); }
#include "v86_sound.h"
int legacy_consume_stop(void) { return v86_sound_stop(); }
void legacy_request_exit(void) { v86_request_exit(); }
int legacy_kbd_push(u8 scancode) { return v86_kbd_push(scancode); }
int legacy_trap(void *native_frame)
{
    u32 *frame = native_frame;
    if (!(frame[V86I_EFLAGS] & EFLAGS_VM)) return 0;
    v86_int80(frame);
    return 1;
}
int legacy_call_dispatch(u32 slot, void *fn, struct kapi_arg_source *src, unsigned count,
                         u32 *result)
{
    if ((slot >= KAPI_SLOT_V86S_BEGIN && slot <= KAPI_SLOT_V86S_RUN) ||
        slot == KAPI_SLOT_V86S_RUN_BATCH) {
        struct kapi_values args;
        if (!arch_kapi_read_block(src, 0, count, &args)) return -1;
        int rc = kapi_v86s_check(slot, args.value);
        if (rc) {
            *result = (u32)rc;
            return 1;
        }
    }
    return v86_call_dispatch(slot, fn, src, count, result);
}
