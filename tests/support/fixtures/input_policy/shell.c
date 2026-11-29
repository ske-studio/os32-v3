#include "main.c"
static unsigned long long trace;
static int begin_rc, end_rc, error, context_rc;

static int context_set(u32 context, u32 flags)
{
    if (context != KBD_POLICY_CONTEXT_LINE_EDIT ||
        flags != (KBD_POLICY_ISIG | KBD_POLICY_ICANON)) return OS32_ERR_INVAL;
    return context_rc;
}

static int begin(void) { trace = trace * 10 + 1; return begin_rc; }
static int end(void) { trace = trace * 10 + 3; return end_rc; }
static void diagnostic(u8 attr, const char *format, ...)
{
    va_list ap;
    (void)attr;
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
    if (argc == 2) return run_cmd_internal(1, argv + 1);
    return 17;
}

int probe(void)
{
    char *args[] = {"time", "help"};
    static const ShellCmd commands[] = {
        {"time", builtin, "", ""}, {"rshell", remote, "", ""}, {"help", builtin, "", ""},
        {"source", source, "", ""}, {0}
    };
    g_api = &api;
    shell_register_cmds(commands);
    api.kbd_policy_command_begin = begin;
    api.kbd_policy_command_end = end;
    api.kprintf = diagnostic;
    api.kbd_policy_context_set = context_set;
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
