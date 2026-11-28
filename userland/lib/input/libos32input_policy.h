#ifndef LIBOS32INPUT_POLICY_H
#define LIBOS32INPUT_POLICY_H

#include "os32_kapi_shared.h"

/* Pass the caller's v92 table directly. Argument validation, queue state
 * and the result (including get's needed on FULL) belong to the provider. */

static __inline__ int input_policy_set(const KernelAPI *api, const void *wire, u32 length)
{
    return api->kbd_policy_set(wire, length);
}

static __inline__ int input_policy_get(const KernelAPI *api, void *wire, u32 capacity, u32 *needed)
{
    return api->kbd_policy_get(wire, capacity, needed);
}

static __inline__ int input_policy_reset(const KernelAPI *api)
{
    return api->kbd_policy_reset();
}

static __inline__ int input_policy_context_set(const KernelAPI *api, u32 context, u32 flags)
{
    return api->kbd_policy_context_set(context, flags);
}

static __inline__ int input_policy_command_begin(const KernelAPI *api)
{
    return api->kbd_policy_command_begin();
}

static __inline__ int input_policy_command_end(const KernelAPI *api)
{
    return api->kbd_policy_command_end();
}

static __inline__ int input_policy_delivery_set(const KernelAPI *api, u32 mode)
{
    return api->kbd_policy_delivery_set(mode);
}

static __inline__ int input_policy_action_read(const KernelAPI *api, KbdPolicyAction *out, u32 max)
{
    return api->kbd_policy_action_read(out, max);
}

static __inline__ int input_policy_key_read(const KernelAPI *api, KbdPolicyKey *out, u32 max)
{
    return api->kbd_policy_key_read(out, max);
}

#endif
