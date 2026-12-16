#include "os32_kapi_slots.h"
#include "libos32input_policy.h"

/* KernelAPI starts with magic and version, followed by 32-bit slots. */
#define CHECK_SLOT(member, number) \
    typedef char offset_##member[__builtin_offsetof(KernelAPI, kbd_policy_##member) \
                                 == (2 + (number)) * 4 ? 1 : -1]
CHECK_SLOT(set, KAPI_SLOT_KBD_POLICY_SET);
CHECK_SLOT(get, KAPI_SLOT_KBD_POLICY_GET);
CHECK_SLOT(reset, KAPI_SLOT_KBD_POLICY_RESET);
CHECK_SLOT(context_set, KAPI_SLOT_KBD_POLICY_CONTEXT_SET);
CHECK_SLOT(command_begin, KAPI_SLOT_KBD_POLICY_COMMAND_BEGIN);
CHECK_SLOT(command_end, KAPI_SLOT_KBD_POLICY_COMMAND_END);
CHECK_SLOT(delivery_set, KAPI_SLOT_KBD_POLICY_DELIVERY_SET);
CHECK_SLOT(action_read, KAPI_SLOT_KBD_POLICY_ACTION_READ);
CHECK_SLOT(key_read, KAPI_SLOT_KBD_POLICY_KEY_READ);

static int calls, slot, reply;
static u32 first, second, third;

static int record(int number, u32 a, u32 b, u32 c)
{
    ++calls;
    slot = number;
    first = a;
    second = b;
    third = c;
    return reply;
}

static int mock_set(const void *wire, u32 length)
{
    return record(KAPI_SLOT_KBD_POLICY_SET, (u32)wire, length, 0);
}

static int mock_get(void *wire, u32 capacity, u32 *needed)
{
    return record(KAPI_SLOT_KBD_POLICY_GET, (u32)wire, capacity, (u32)needed);
}

static int mock_reset(void)
{
    return record(KAPI_SLOT_KBD_POLICY_RESET, 0, 0, 0);
}

static int mock_context_set(u32 context, u32 flags)
{
    return record(KAPI_SLOT_KBD_POLICY_CONTEXT_SET, context, flags, 0);
}

static int mock_command_begin(void)
{
    return record(KAPI_SLOT_KBD_POLICY_COMMAND_BEGIN, 0, 0, 0);
}

static int mock_command_end(void)
{
    return record(KAPI_SLOT_KBD_POLICY_COMMAND_END, 0, 0, 0);
}

static int mock_delivery_set(u32 mode)
{
    return record(KAPI_SLOT_KBD_POLICY_DELIVERY_SET, mode, 0, 0);
}

static int mock_action_read(KbdPolicyAction *out, u32 max)
{
    return record(KAPI_SLOT_KBD_POLICY_ACTION_READ, (u32)out, max, 0);
}

static int mock_key_read(KbdPolicyKey *out, u32 max)
{
    return record(KAPI_SLOT_KBD_POLICY_KEY_READ, (u32)out, max, 0);
}

#define CHECK(call, number, a, b, c) do { \
    calls = 0; \
    if ((call) != reply || calls != 1 || slot != (number) || \
        first != (u32)(a) || second != (u32)(b) || third != (u32)(c)) \
        return __LINE__; \
} while (0)

int probe(void)
{
    static KernelAPI api;
    static KbdPolicyAction actions[128];
    static KbdPolicyKey keys[128];
    static u32 wire[4], needed;
    static const int results[] = {
        0, OS32_ERR_INVAL, OS32_ERR_NOSYS, OS32_ERR_STALE,
        OS32_ERR_BUSY, OS32_ERR_FULL, OS32_ERR_NOTFOUND
    };
    unsigned i;

    api.kbd_policy_set = mock_set;
    api.kbd_policy_get = mock_get;
    api.kbd_policy_reset = mock_reset;
    api.kbd_policy_context_set = mock_context_set;
    api.kbd_policy_command_begin = mock_command_begin;
    api.kbd_policy_command_end = mock_command_end;
    api.kbd_policy_delivery_set = mock_delivery_set;
    api.kbd_policy_action_read = mock_action_read;
    api.kbd_policy_key_read = mock_key_read;

    for (i = 0; i < sizeof(results) / sizeof(results[0]); ++i) {
        reply = results[i];
        CHECK(input_policy_set(&api, wire, 16), KAPI_SLOT_KBD_POLICY_SET, wire, 16, 0);
        CHECK(input_policy_set(&api, 0, 15), KAPI_SLOT_KBD_POLICY_SET, 0, 15, 0);
        CHECK(input_policy_get(&api, wire, 16, &needed), KAPI_SLOT_KBD_POLICY_GET, wire, 16, &needed);
        CHECK(input_policy_get(&api, 0, 0, &needed), KAPI_SLOT_KBD_POLICY_GET, 0, 0, &needed);
        CHECK(input_policy_get(&api, wire, 16401, wire), KAPI_SLOT_KBD_POLICY_GET, wire, 16401, wire);
        CHECK(input_policy_reset(&api), KAPI_SLOT_KBD_POLICY_RESET, 0, 0, 0);
        CHECK(input_policy_context_set(&api, 1, 2), KAPI_SLOT_KBD_POLICY_CONTEXT_SET, 1, 2, 0);
        CHECK(input_policy_context_set(&api, 91, 83), KAPI_SLOT_KBD_POLICY_CONTEXT_SET, 91, 83, 0);
        CHECK(input_policy_command_begin(&api), KAPI_SLOT_KBD_POLICY_COMMAND_BEGIN, 0, 0, 0);
        CHECK(input_policy_command_end(&api), KAPI_SLOT_KBD_POLICY_COMMAND_END, 0, 0, 0);
        CHECK(input_policy_delivery_set(&api, 1), KAPI_SLOT_KBD_POLICY_DELIVERY_SET, 1, 0, 0);
        CHECK(input_policy_delivery_set(&api, 9), KAPI_SLOT_KBD_POLICY_DELIVERY_SET, 9, 0, 0);
        CHECK(input_policy_action_read(&api, 0, 129), KAPI_SLOT_KBD_POLICY_ACTION_READ, 0, 129, 0);
        CHECK(input_policy_key_read(&api, 0, 129), KAPI_SLOT_KBD_POLICY_KEY_READ, 0, 129, 0);
        CHECK(input_policy_action_read(&api, actions, 0), KAPI_SLOT_KBD_POLICY_ACTION_READ, actions, 0, 0);
        CHECK(input_policy_key_read(&api, keys, 0), KAPI_SLOT_KBD_POLICY_KEY_READ, keys, 0, 0);
        CHECK(input_policy_action_read(&api, actions, 128), KAPI_SLOT_KBD_POLICY_ACTION_READ, actions, 128, 0);
        CHECK(input_policy_key_read(&api, keys, 128), KAPI_SLOT_KBD_POLICY_KEY_READ, keys, 128, 0);
    }
    reply = 37;
    CHECK(input_policy_action_read(&api, actions, 128), KAPI_SLOT_KBD_POLICY_ACTION_READ, actions, 128, 0);
    CHECK(input_policy_key_read(&api, keys, 128), KAPI_SLOT_KBD_POLICY_KEY_READ, keys, 128, 0);
    return 0;
}
