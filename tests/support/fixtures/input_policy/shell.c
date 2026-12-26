#include "main.c"
#include "../fail.h"
static const char *reason;
const char *fs_strerror(int rc) { __builtin_trap(); }
const char *os32_msg(unsigned long id, const char *en) { return reason = en; }
static int push(int fd, int src) { return 0; }
static void reset(int fd) {}
static int readonly_redirect(int fd, const char *path, int mode) { return OS32_ERR_ROFS; }
static const char *message;
void sh_msg(u8 attr, unsigned long id, const char *en, ...) { message = en; }
static unsigned long long trace;
static int begin_rc, end_rc, error, context_rc;

#ifdef SHELL_AS_APP
void os32_yield_tick(void) {}
static int at_context, at_run, profile_status, notice, reads, requests, sync_calls, yields;
static char request[LAUNCH_CMDLINE_MAX];
int setvbuf(FILE *stream, char *buffer, int mode, size_t size) { return 0; }
#ifdef SH_NEWLIB_RUNTIME
KernelAPI *sh_runtime_init(KernelAPI *api) { return api; }
#endif
static unsigned groups;
void env_init(void) { groups = 0; }
void shell_cmd_base_init(void) { groups |= 1u << 0; }
void shell_cmd_file_init(void) { groups |= 1u << 1; }
void shell_cmd_dir_init(void) { groups |= 1u << 2; }
void shell_cmd_mnt_init(void) { groups |= 1u << 3; }
void shell_cmd_sys_init(void) { groups |= 1u << 4; }
void shell_cmd_pci_init(void) { groups |= 1u << 5; }
void shell_cmd_hdprep_init(void) { groups |= 1u << 6; }
void shell_cmd_env_init(void) { groups |= 1u << 7; }
void shell_cmd_script_init(void) { groups |= 1u << 8; }
void shell_cmd_filer_init(void) { groups |= 1u << 9; }

void shell_run(const char *msg)
{
    char *args[] = {"help"};
    at_run = sh_terminal_input;
    notice = msg != 0;
    profile_status = run_cmd_internal(1, args);
}
static int read_action(KbdPolicyAction *event, u32 max) { ++reads; return 0; }
static i32 submit(const char *line)
{
    ++requests;
    memcpy(request, line, strlen(line) + 1);
    return 1;
}
static i32 yield_cpu(void) { ++yields; return 0; }
static i32 poll(i32 token, i32 *status)
{
    *status = LAUNCH_ST_DONE | (EXEC_KIND_EXITED << 16);
    return 0;
}
static int sync_run(const char *line) { ++sync_calls; return EXEC_SUCCESS; }
static int result(int *kind, int *code) { *kind = EXEC_KIND_EXITED; *code = 7; return 0; }
#endif

static int context_set(u32 context, u32 flags)
{
    if (context != KBD_POLICY_CONTEXT_LINE_EDIT ||
        flags != (KBD_POLICY_ISIG | KBD_POLICY_ICANON)) return OS32_ERR_INVAL;
#ifdef SHELL_AS_APP
    at_context = sh_terminal_input;
#endif
    return context_rc;
}

static int begin(void) { trace = trace * 10 + 1; return begin_rc; }
static int end(void) { trace = trace * 10 + 3; return end_rc; }
static void diagnostic(u8 attr, const char *format, ...)
{
    va_list ap;
    (void)attr;
    if (format[0] == '%') return;
    va_start(ap, format);
    error = va_arg(ap, int);
    va_end(ap);
}

static KernelAPI api;
int script_source_file(const char *name)
{
    char *line[] = {"help"};
    if (!str_eq(name, "sample.sh") && !str_eq(name, "sample.bat")) return 1;
    if (run_cmd_internal(1, line) != 17) return 1;
    return run_cmd_internal(1, line);
}

static int source(int argc, char **argv)
{
    return argc == 2 ? script_source_file(argv[1]) : 1;
}

static int remote(int argc, char **argv)
{
    char *line[] = {"help"};
    if (argc == 2 && str_eq(argv[1], "lantrace")) return 17;
    if (run_cmd_internal(1, line) != 17) return 1;
    return run_cmd_internal(1, line);
}

static int builtin(int argc, char **argv)
{
    trace = trace * 10 + 2;
    if (exec_cmd_interrupted()) __builtin_trap();
    if (str_eq(argv[0], "exit")) {
        sh_exit_flag = 1;
        return sh_exit_code = 7;
    }
    if (argc == 2) return run_cmd_internal(1, argv + 1);
    return 17;
}

int probe(void)
{
    char *args[] = {"time", "help"};
    static const ShellCmd commands[] = {
        {"time", builtin, "", 0, ""}, {"rshell", remote, "", 0, ""}, {"help", builtin, "", 0, ""},
        {"exit", builtin, "", 0, ""}, {"source", source, "", 0, ""}, {0}
    };
    g_api = &api;
    run_cmd_report(EXEC_KIND_FAULT, 0, "app", 0);
    FAIL_IF(!message || !str_eq(message, "\n[Process crashed]\n") ||
            sh_status_from_kind(EXEC_KIND_FAULT, 0) != 139, "fault report");
    run_cmd_report(EXEC_KIND_ABORTED, 0, "app", 0);
    FAIL_IF(!str_eq(message, "\n[Interrupted]\n") ||
            sh_status_from_kind(EXEC_KIND_ABORTED, 0) != 130, "interrupt report");
    struct sh_redir r = {0};
    api.sys_redirect_push = push;
    api.sys_reset_redirect = reset;
    api.sys_redirect_fd = readonly_redirect;
    char *output[] = {">file"};
    FAIL_IF(apply_redirects(1, output, &r) >= 0 || !reason ||
            !str_eq(reason, "Read-only file system"), "readonly redirect");
    shell_register_cmds(commands);
    api.kbd_policy_command_begin = begin;
    api.kbd_policy_command_end = end;
    api.kprintf = diagnostic;
    api.kbd_policy_context_set = context_set;
#ifdef SHELL_AS_APP
    char *gui[] = {"sh", "--gui-terminal", "--kcg-unavailable"};
    char *plain[] = {"sh"};
    char *child[] = {"sh", "a b"};
    char *quit[] = {"exit"};
    api.kbd_policy_action_read = read_action;
    api.launch_req = submit;
    api.launch_poll = poll;
    api.sys_yield = yield_cpu;
    api.exec_run = sync_run;
    api.exec_last_result = result;
    begin_rc = OS32_ERR_BUSY;
    sh_terminal_input = 0;
    if (main(3, gui, &api) || !at_context || !at_run || !notice ||
        profile_status != 17 || trace != 2) return 15;
    if (groups != (1u << 10) - 1) return 40;
    if (run_cmd_internal(2, args) != 17 || trace != 222 || !reads) return 16;
    if (run_cmd_internal(1, quit) != 7 || !sh_exit_flag || sh_exit_code != 7 ||
        trace != 2222 || !reads) return 17;
    sh_exit_flag = sh_exit_code = 0;
    int kind, code;
    if (try_exec("/bin/Sh.BIN", 2, child, &kind, &code) != EXEC_SUCCESS ||
        !str_eq(request, "/bin/Sh.BIN --gui-terminal \"a b\"") ||
        kind != EXEC_KIND_EXITED || code) return 18;
    if (try_exec("ash.bin", 1, child, 0, 0) != EXEC_SUCCESS ||
        !str_eq(request, "ash.bin")) return 19;
    char arg[LAUNCH_CMDLINE_MAX];
    int n = LAUNCH_CMDLINE_MAX - sizeof("sh.bin --gui-terminal ");
    memset(arg, 'a', n);
    arg[n] = 0;
    child[1] = arg;
    if (try_exec("sh.bin", 2, child, 0, 0) != EXEC_SUCCESS ||
        strlen(request) != LAUNCH_CMDLINE_MAX - 1) return 20;
    arg[n] = 'a';
    arg[n+1] = 0;
    if (try_exec("sh.bin", 2, child, 0, 0) != EXEC_ERR_GENERAL ||
        !sh_refused_take() || requests != 3 || yields != 3 || sync_calls) return 21;
    begin_rc = 0;
    trace = 0;
    sh_terminal_input = 1;
    if (main(1, plain, &api) || at_context || at_run || notice ||
        profile_status != 17 || trace != 123) return 22;
#ifdef SH_LAUNCH_SYNC
    if (try_exec("sh.bin", 1, child, &kind, &code) != EXEC_SUCCESS ||
        sync_calls != 1 || code != 7 || requests != 3) return 23;
#endif
    trace = 0;
#endif
    if (sh_enter_prompt()) return 6;
    context_rc = OS32_ERR_NOSYS;
    if (sh_enter_prompt()) return 7;
    context_rc = OS32_ERR_STALE;
    if (sh_enter_prompt() != SH_STATUS_ERROR || error != context_rc) return 8;
    if (run_cmd_internal(1, args) != 17 || trace != 123) return 1;
    trace = 0;
    if (run_cmd_internal(2, args) != 17 || trace != 1223) return 2;
    trace = 0;
    begin_rc = OS32_ERR_BUSY;
    if (run_cmd_internal(1, args) != SH_STATUS_ERROR ||
        trace != 1 || error != begin_rc) return 3;
    trace = 0;
    begin_rc = OS32_ERR_NOSYS;
    if (run_cmd_internal(1, args) != 17 || trace != 12) return 4;
    trace = 0;
    begin_rc = 0;
    sh_exit_flag = 1;
    end_rc = OS32_ERR_STALE;
    if (run_cmd_internal(1, args) != SH_STATUS_ERROR ||
        trace != 123 || error != end_rc || sh_exit_code != SH_STATUS_ERROR) return 5;
    trace = 0;
    end_rc = 0;
    if (execute_single("hw value") != 23 || trace != 123) return 10;
    for (int i = 0; i < 2; ++i) {
        char *script[] = {"source", i ? "sample.sh" : "sample.bat"};
        trace = 0;
        if (run_cmd_internal(2, script) != 17 || trace != 1223) return 11;
        trace = 0;
        if (run_cmd_internal(1, script + 1) != 17 || trace != 1223) return 12;
    }
#ifndef SHELL_AS_APP
    trace = 0;
    args[0] = "rshell";
    if (run_cmd_internal(1, args) != 17 || trace != 123123) return 9;
    trace = 0;
    args[0] = "time";
    args[1] = "rshell";
    if (run_cmd_internal(2, args) != 17 || trace != 12312312313ULL) return 13;
    trace = 0;
    args[0] = "rshell";
    args[1] = "lantrace";
    if (run_cmd_internal(2, args) != 17 || trace != 13) return 14;
#endif
    return 0;
}

/* The selected commands must never fall through to lookup on PATH. */
int os32_help_show(const char *name) { __builtin_trap(); }
const char *env_get(const char *name) { __builtin_trap(); }
char *strncpy(char *dst, const char *src, size_t n) { __builtin_trap(); }
char *strcat(char *dst, const char *src) { __builtin_trap(); }
char *strncat(char *dst, const char *src, size_t n) { __builtin_trap(); }

int shell_cmd_hw(int argc, char **argv)
{
    trace = trace * 10 + 2;
    return argc == 2 && str_eq(argv[1], "value") ? 23 : 1;
}

FILE *stdout;
int fflush(FILE *stream) { (void)stream; return 0; }
int os32_ls(const char *path, DirCallback cb, void *ctx) { __builtin_trap(); }
