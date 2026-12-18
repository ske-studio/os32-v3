#include "../lib/input/libos32input_policy.h"

/* Initial CUI is already in line edit. An ordinary sh child starts in RUNNING. */
static int sh_enter_prompt(void)
{
    int rc = input_policy_context_set(g_api, KBD_POLICY_CONTEXT_LINE_EDIT,
                                      KBD_POLICY_ISIG | KBD_POLICY_ICANON);
    if (rc && rc != OS32_ERR_NOSYS) {
        g_api->kprintf(ATTR_RED, "sh: input policy error %d\n", rc);
        return SH_STATUS_ERROR;
    }
    return 0;
}

/* A recursive dispatch (time, source, if) belongs to the outer command. */
static int sh_command_active;
static int sh_interrupted;

int exec_cmd_interrupted(void)
{
    KbdPolicyAction action;
    if (sh_command_active && !sh_interrupted && g_api->kbd_policy_action_read &&
        input_policy_action_read(g_api, &action, 1) == 1 &&
        action.action == KBD_POLICY_ACTION_INTERRUPT) sh_interrupted = 1;
    return sh_interrupted;
}

static int sh_run_builtin(int (*handler)(int, char **), int argc, char **argv)
{
    int rc, status;
#ifdef SHELL_AS_APP
    if (sh_terminal_input) return handler(argc, argv);
#endif
    if (sh_command_active && exec_cmd_interrupted()) return SH_STATUS_ABORTED;
#ifndef SHELL_AS_APP
    /* The resident remote prompt dispatches each received command itself. */
    if (str_eq(argv[0], "rshell") && !(argc == 2 && str_eq(argv[1], "lantrace"))) {
        if (!sh_command_active) return handler(argc, argv);
        rc = input_policy_command_end(g_api);
        if (rc) goto policy_error;
        sh_command_active = 0;
        status = handler(argc, argv);
        rc = input_policy_command_begin(g_api);
        if (rc) goto policy_error;
        sh_command_active = 1;
        return status;
    }
#endif
    if (sh_command_active) return handler(argc, argv);
    rc = input_policy_command_begin(g_api);
    if (rc == OS32_ERR_NOSYS) return handler(argc, argv);
    if (!rc) {
        sh_command_active = 1;
        sh_interrupted = 0;
        status = handler(argc, argv);
        if (exec_cmd_interrupted()) {
            sh_exit_flag = 0;
            status = SH_STATUS_ABORTED;
        }
        sh_interrupted = 0;
        if (!sh_command_active) return SH_STATUS_ERROR;
        rc = input_policy_command_end(g_api);
        sh_command_active = 0;
        if (!rc) return status;
        if (sh_exit_flag) sh_exit_code = SH_STATUS_ERROR;
    }
#ifndef SHELL_AS_APP
policy_error:
#endif
    g_api->kprintf(ATTR_RED, "sh: input policy error %d\n", rc);
    return SH_STATUS_ERROR;
}
