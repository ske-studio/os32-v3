#ifndef LIBOS32INPUT_PROMPT_H
#define LIBOS32INPUT_PROMPT_H

#include "libos32input_policy.h"
#include "platform_input_caps.h"

/* A terminal profile can require the next cooked byte to confirm EOF. */
#define INPUT_POLICY_ACTION_KEY 0x10000
static __inline__ int input_policy_prompt_key(const KernelAPI *api, int (*trykey)(void),
                                              int empty)
{
    int confirm = 0;
    for (;;) {
        KbdPolicyAction event;
        int key = trykey();
        if (key == -1) {
            int rc = input_policy_action_read(api, &event, 1);
            if (rc < 0) return rc;
            if (!rc) {
                rc = api->sys_yield();
                if (rc == OS32_ERR_NOSYS) api->sys_halt();
                else if (rc < 0) return rc;
                continue;
            }
            confirm = 0;
            if (event.action == KBD_POLICY_ACTION_EOF_INPUT && event.value) {
                if (empty) confirm = event.value;
                continue;
            }
            return INPUT_POLICY_ACTION_KEY + (int)event.action;
        }
        int eof = key >= 0 && confirm && (key & 255) == confirm;
        confirm = 0;
        if (eof) return INPUT_POLICY_ACTION_KEY + KBD_POLICY_ACTION_EOF_INPUT;
        /* A byte-only terminal can supply ESC without a physical binding. */
        if (key >= 0 && (key & 255) == 0x1b) {
            if (PLATFORM_TERMINAL_ESC_CANCELS) return INPUT_POLICY_ACTION_KEY + KBD_POLICY_ACTION_CANCEL_LINE;
            continue;
        }
        return key;
    }
}

#endif
