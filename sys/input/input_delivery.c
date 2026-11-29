#include "sys/hal/input/input_work.h"
#include "input_delivery.h"
#include "input_policy.h"
#include "io.h"
#include "../hal/input/in2_int.h"

enum { CAPACITY = 128 };

static KbdPolicyAction actions[CAPACITY];
static u32 after_cooked[CAPACITY];
static int ordered, suspended;
static KbdPolicyKey keys[CAPACITY];
static unsigned action_head, action_count, key_head, key_count;

static void flush_keys(void)
{
    input_work_invalidate_locked();
    key_head = key_count = 0;
}

void input_delivery_discard_edit(void)
{
    if (!ordered || !action_count) return;
    legacy_cooked_discard_edit();
    action_head = action_count = ordered = suspended = 0;
}

void input_delivery_flush(void)
{
    input_delivery_discard_edit();
    action_head = action_count = ordered = suspended = 0;
    flush_keys();
}

void input_delivery_mode_change(u32 mode, u32 context)
{
    if (!ordered || !action_count || context != INPUT_CONTEXT_LINE_EDIT) {
        input_delivery_flush();
        return;
    }
    flush_keys();
    suspended = mode == KBD_POLICY_DELIVERY_BYTE;
    if (suspended) {
        legacy_cooked_park();
    } else {
        legacy_cooked_resume();
    }
}

void input_delivery_command_change(void)
{
    if (suspended && !actions[action_head].command_gen) flush_keys();
    else input_delivery_flush();
}

static int current(const KbdPolicySnapshot *dst)
{
    KbdPolicySnapshot now;
    return dst && !in2_excl_keyboard() && !input_context_snapshot(&now) && dst->owner == now.owner &&
           dst->exec_gen == now.exec_gen && dst->command_gen == now.command_gen;
}

int input_delivery_action(const KbdPolicySnapshot *dst, const KbdPolicyAction *action)
{
    unsigned irq = irq_save();
    int ok = action && current(dst) && action->command_gen == dst->command_gen &&
             input_context_action_mode(dst->owner, dst->exec_gen) && action_count < CAPACITY;
    if (ok) {
        unsigned slot = (action_head + action_count) % CAPACITY;
        ordered = dst->context == INPUT_CONTEXT_LINE_EDIT;
        if (ordered) after_cooked[slot] = legacy_cooked_pushed();
        actions[slot] = *action;
        ++action_count;
    }
    irq_restore(irq);
    return ok;
}

/* Keep the relative order of all surviving transitions, including across wrap. */
static int key_room(const KbdPolicyKey *key)
{
    if (key_count < CAPACITY) return 1;
    if (key->sc_down_repeat & KBD_POLICY_SC_REPEAT) return 0;
    for (unsigned i = 0; i < key_count; ++i) {
        if (!(keys[(key_head + i) % CAPACITY].sc_down_repeat & KBD_POLICY_SC_REPEAT))
            continue;
        while (i > 0) {
            keys[(key_head + i) % CAPACITY] = keys[(key_head + i - 1) % CAPACITY];
            --i;
        }
        key_head = (key_head + 1) % CAPACITY;
        --key_count;
        return 1;
    }
    input_gui_key_lost();
    return 0;
}

int input_delivery_key(const KbdPolicySnapshot *dst, const KbdPolicyKey *key)
{
    unsigned irq = irq_save();
    int ok = key && current(dst) && key->map_generation == ikm_policy_generation() &&
             key_room(key);
    if (ok) {
        keys[(key_head + key_count) % CAPACITY] = *key;
        ++key_count;
    }
    irq_restore(irq);
    return ok;
}

/* Called under IRQ exclusion by the cooked and Action readers. */
int input_delivery_action_due(void)
{
    return !suspended && ordered && action_count &&
           (i32)(legacy_cooked_popped() - after_cooked[action_head]) >= 0;
}

/* Private provider consumers hold IRQ exclusion from authorization to pop. */
u32 input_delivery_read_actions(KbdPolicyAction *out, u32 max)
{
    u32 n = 0;
    while (n < max && action_count && (!ordered || input_delivery_action_due())) {
        out[n++] = actions[action_head];
        action_head = (action_head + 1) % CAPACITY;
        --action_count;
    }
    return n;
}

u32 input_delivery_read_keys(KbdPolicyKey *out, u32 max)
{
    u32 n = 0;
    while (n < max && key_count) {
        out[n++] = keys[key_head];
        key_head = (key_head + 1) % CAPACITY;
        --key_count;
    }
    return n;
}
