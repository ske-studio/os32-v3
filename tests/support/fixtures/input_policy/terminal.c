#include "../fail.h"
#include "main.c"
#include "cmd_script.c"
#include "cmd_env.c"
#include "cmd_hdprep.c"
#include "cmd_base.c"

static KernelAPI *kapi;
#include "sdk/crt/yield_tick.inc"

static u32 ticks = 1;
static int yields;
static int interrupt_line;
static int result = EXEC_KIND_EXITED << 16;
static int parked;
static int pending, cancels, polls, running, retry, opened, keys, marks;
static int action(KbdPolicyAction *out, u32 max)
{
    if (!pending) return 0;
    pending = 0;
    out->action = KBD_POLICY_ACTION_INTERRUPT;
    return 1;
}
static i32 request(const char *cmd)
{
    if (!strcmp(cmd, "/sbin/t_exit.bin -q 1")) result = (EXEC_KIND_EXITED << 16) | 1;
    running = 1;
    return 7;
}
static i32 yield_cpu(void)
{
    yields++;
    ticks++;
    if (interrupt_line || (running && !polls && retry)) pending = 1;
    return 0;
}
static i32 cancel(i32 token)
{
    FAIL_IF(token != 7, "wrong cancel token");
    ++cancels;
    if (retry == 1) return OS32_ERR_STALE;
    return cancels == 1 ? OS32_ERR_AGAIN : 0;
}
static i32 poll(i32 token, i32 *st)
{
    ++polls;
    if (parked && polls == 1) *st = LAUNCH_ST_RUNNING | 3;
    else if (retry == 2 && polls < 4)
        *st = polls == 1 ? LAUNCH_ST_TAKEN : LAUNCH_ST_PENDING;
    else {
        *st = LAUNCH_ST_DONE | result;
        running = 0;
    }
    return 0;
}
static int key(void)
{
    if (keys < 3) return "yes"[keys++];
    FAIL_IF(keys++ > 3, "continued after ESC");
    pending = 1;
    return 27;
}
static int mark(int argc, char **argv) { ++marks; return 0; }
static int stop(int argc, char **argv) { pending = 1; return 0; }
static int script(int argc, char **argv)
{
    static char lines[][SCRIPT_MAX_LINE] = {"sleep", "mark > file"};
    int status;
    script_lines = lines;
    script_line_count = 2;
    script_exec(&status);
    return status;
}
static int write_error, probes, messages, active;
static int probe_write(int fd, const void *buf, u32 size)
{
    FAIL_IF((fd != 1 && fd != 2) || size || !(active & (1 << fd)), "redirect query");
    probes++;
    return write_error;
}
const char *fs_strerror(int rc)
{
    FAIL_IF(rc != OS32_ERR_ROFS, "redirect reason");
    return "Read-only file system";
}
static int redirect(int fd, const char *path, int mode) {
    ++opened;
    if (mode == FD_REDIR_APPEND || mode == FD_REDIR_WRITE) active |= 1 << fd;
    return 0;
}
static int redirect_buf(int fd, u8 *buf, u32 size, u32 len) { return 0; }
static u32 length(int fd) { return 0; }
static void reset(int fd) { active &= ~(1 << fd); }
static u32 tick(void) { return ticks; }
static int peek(void) { return -1; }
static void print(u8 attr, const char *fmt, ...) {}
static void put(char ch, u8 attr) {}
static void *alloc(u32 size) { static char buf[MAX_PIPE_STAGES * CMD_BUF_SIZE]; return buf; }
static void release(void *ptr) {}

static int first_status, failures, summaries;
static int first(int argc, char **argv) { return first_status; }
static int report(int argc, char **argv)
{
    FAIL_IF(argc < 3 || strcmp(argv[1], "kernel:"), "suite label");
    if (argc == 4 && !strcmp(argv[2], "FAIL") && !strcmp(argv[3], "first")) failures++;
    else if (first_status ? argc == 3 && !strcmp(argv[2], "FAIL")
                          : argc == 4 && !strcmp(argv[2], "PASS") && !strcmp(argv[3], "2"))
        summaries++;
    else FAIL("suite report");
    return 0;
}

static void suite(int code)
{
    static char lines[][SCRIPT_MAX_LINE] = {
#include "suite.inc"
    };
    int status;
    first_status = code;
    marks = failures = summaries = 0;
    script_lines = lines;
    script_line_count = sizeof(lines) / sizeof(lines[0]);
    g_script_depth++;
    script_errexit_set(1);
    script_exec(&status);
    g_script_depth--;
    FAIL_IF(sh_exit_flag || !!status != !!code || marks != 1 ||
            failures != !!code || summaries != 1, "guest suite status");
}

int probe(void)
{
    static KernelAPI api = {
        .kbd_policy_action_read = action, .launch_req = request, .launch_poll = poll,
        .launch_cancel = cancel, .sys_yield = yield_cpu, .get_tick = tick,
        .kbd_getchar = key, .kbd_peekkey = peek, .kprintf = print, .shell_putchar = put,
        .sys_write = probe_write, .sys_redirect_fd = redirect, .sys_redirect_fd_buf = redirect_buf,
        .sys_redirect_get_buf_len = length, .sys_reset_redirect = reset,
        .mem_alloc = alloc, .mem_free = release,
    };
    static const ShellCmd cmds[] = {
        {"stop", stop}, {"mark", mark}, {"script", script}, {"if", cmd_if},
        {"first", first}, {"echo", report}, {"goto", cmd_goto},
        {"set", cmd_set}, {"unset", cmd_unset}, {"time", cmd_time}, {"ask", cmd_ask}, {0}
    };
    g_api = kapi = &api;
    os32_yield_tick();
    os32_yield_tick();
    FAIL_IF(yields != 1, "yield twice in resume tick");
    ticks++;
    os32_yield_tick();
    FAIL_IF(yields != 2, "no yield next tick");
    ticks++;
    sh_terminal_input = 1;
    shell_register_cmds(cmds);
    FAIL_IF(execute_command("stop | mark > file") != 130 || opened || marks, "pipeline continued");
    FAIL_IF(execute_command("mark") || marks != 1, "stale interrupt cancelled next line");
    FAIL_IF(execute_command("if x == x time stop") != 130, "nested interrupt");
    FAIL_IF(execute_command("sleep") || polls != 1 || cancels, "stale external interrupt");
    result = (EXEC_KIND_EXITED << 16) | 9;
    FAIL_IF(execute_command("sleep") != 9 || sh_status_get() != 9, "short exit status");
    suite(0);
    suite(2);
    parked = 1;
    polls = 0;
    result = (EXEC_KIND_EXITED << 16) | 7;
    FAIL_IF(execute_command("sleep") != 7 || sh_status_get() != 7 || polls != 2, "parked exit status");
    parked = polls = 0;
    result = EXEC_KIND_FAULT << 16;
    FAIL_IF(execute_command("sleep") != 139 || sh_status_get() != 139, "fault status");
    result = EXEC_KIND_EXITED << 16;
    interrupt_line = 1;
    FAIL_IF(execute_command("script") != 130 || polls != 1, "script ran after yield");
    interrupt_line = 0;
    retry = 2;
    polls = 0;
    FAIL_IF(execute_command("script") != 130 || marks != 1 || opened ||
            polls != 4 || cancels != 2, "script cancellation retry");
    retry = 1;
    polls = cancels = 0;
    FAIL_IF(execute_command("sleep") != 130 || cancels != 1 || polls != 1, "done before cancel");
    FAIL_IF(execute_command("ask prompt name") != 130 || keys != 4, "ask interrupted");
    keys = 0;
    FAIL_IF(execute_command("mark") || sh_ask_yes(0, "", "") || keys != 4 ||
            !exec_cmd_interrupted(), "yes accepted after cancel");
    first_status = 0;
    write_error = OS32_ERR_ROFS;
    FAIL_IF(execute_command("first >> file") != 1 || messages != 1 || probes != 1,
            "redirect write failure");
    write_error = 0;
    FAIL_IF(execute_command("first >> file") || messages != 1 || probes != 2,
            "redirect success");
    first_status = 2;
    write_error = OS32_ERR_ROFS;
    FAIL_IF(execute_command("first >> file") != 2 || messages != 2 || probes != 3,
            "redirect preserve status");
    first_status = 0;
    FAIL_IF(execute_command("first | first > file 2> file") != 1 ||
            messages != 3 || probes != 5, "redirect duplicate path");
    FAIL_IF(execute_command("stop >> file") != 130 || messages != 3 || active,
            "redirect interrupted");
    return 0;
}

FILE *stdout;
int fflush(FILE *stream) { return 0; }
void sh_msg(u8 attr, unsigned long id, const char *en, ...)
{
    if (!probes) return;
    __builtin_va_list args;
    __builtin_va_start(args, en);
    FAIL_IF(active || attr != ATTR_RED || strcmp(en, "%s: write failed '%s': %s\n") ||
            strcmp(__builtin_va_arg(args, const char *), "redirect") ||
            strcmp(__builtin_va_arg(args, const char *), "file") ||
            strcmp(__builtin_va_arg(args, const char *), "Read-only file system"),
            "redirect message");
    __builtin_va_end(args);
    messages++;
}
const char *os32_msg(unsigned long id, const char *en) { return en; }
void sh_erase_cells(char ch) {}
int os32_ls(const char *path, DirCallback cb, void *ctx) { FAIL("unexpected ls"); }
int os32_help_show(const char *name) { FAIL("unexpected help"); }
int shell_cmd_hw(int argc, char **argv) { FAIL("unexpected hw"); }
char *strncpy(char *d, const char *s, size_t n) { return memcpy(d, s, strlen(s)+1); }
char *strcat(char *d, const char *s) { memcpy(d + strlen(d), s, strlen(s)+1); return d; }
char *strncat(char *d, const char *s, size_t n) { FAIL("unexpected PATH"); }
