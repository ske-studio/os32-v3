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
    if (!strcmp(cmd, "DEMO.BIN")) result = (EXEC_KIND_EXITED << 16) | 8;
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
static int cut(int argc, char **argv) { return SH_STATUS_ABORTED; }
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
static int depth[3], saved[3][FD_REDIRECT_NEST], dest[3], pushes, resets;
static int fail_buf, buf_calls, lengths, fail_push, fail_file, denied, appends;
static int refusals;
static int observed, seen_out, seen_err, body_calls, pipe_depth;
static const char *failed_path = "file";

static int push(int fd, int src)
{
    if (fail_push) return OS32_ERR_FULL;
    pushes++;
    saved[fd][depth[fd]++] = dest[fd];
    dest[fd] = dest[src];
    return 0;
}
static void reset(int fd)
{
    FAIL_IF(!depth[fd], "unexpected reset");
    resets++;
    dest[fd] = saved[fd][--depth[fd]];
    if (!dest[fd]) active &= ~(1 << fd);
}
static void balanced(void)
{
    FAIL_IF(depth[0] || depth[1] || depth[2], "redirect depth after line");
}
static int observe(int argc, char **argv)
{
    body_calls++;
    seen_out = dest[1];
    seen_err = dest[2];
    observed = depth[1] * 10 + depth[2];
    return 0;
}
static int nested(int argc, char **argv)
{
    static char lines[][SCRIPT_MAX_LINE] = {"first > i", "observe"};
    static char external[][SCRIPT_MAX_LINE] = {"sleep", "sleep"};
    static char broken[][SCRIPT_MAX_LINE] = {"cut", "mark"};
    int status;
    static char empty[][SCRIPT_MAX_LINE] = {"$UNSET", "if $? == 130 mark"};
    static char tail[][SCRIPT_MAX_LINE] = {"DEMO.BIN", "$UNSET"};
    script_lines = argc == 1 ? lines : argc == 2 ? external : argc == 3 ? broken : argc == 4 ? empty : tail;
    script_line_count = 2;
    script_exec(&status);
    return status;
}
static int probe_write(int fd, const void *buf, u32 size)
{
    if (dest[fd] == -1) { lengths++; return 0; }
    FAIL_IF((fd != 1 && fd != 2) || size || dest[fd] <= 0, "redirect query");
    probes++;
    return dest[fd] == failed_path[0] ? write_error : 0;
}
const char *fs_strerror(int rc)
{
    FAIL_IF(rc != OS32_ERR_ROFS, "redirect reason");
    return "Read-only file system";
}
static int redirect(int fd, const char *path, int mode) {
    if (fail_file) return OS32_ERR_FULL;
    ++opened;
    dest[fd] = *path;
    if (fd == 2 && mode == FD_REDIR_APPEND && !strcmp(path, "f")) appends++;
    if (mode == FD_REDIR_APPEND || mode == FD_REDIR_WRITE) active |= 1 << fd;
    return 0;
}
static int redirect_buf(int fd, u8 *buf, u32 size, u32 len)
{
    if (++buf_calls == fail_buf) return fail_buf == 2 ? OS32_ERR_FULL : OS32_ERR_IO;
    dest[fd] = -1;
    return 0;
}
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
        .sys_redirect_push = push, .sys_write = probe_write, .sys_redirect_fd = redirect, .sys_redirect_fd_buf = redirect_buf,
        .sys_reset_redirect = reset,
        .mem_alloc = alloc, .mem_free = release,
    };
    static const ShellCmd cmds[] = {
        {"observe", observe}, {"nested", nested}, {"cut", cut},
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
    FAIL_IF(execute_command("observe") || pushes || resets, "plain command redirected");
    FAIL_IF(execute_command("nested x y") != SH_STATUS_ABORTED || marks,
            "script continued after interrupted command");
    FAIL_IF(execute_command("observe > a > b") || observed != 10 || seen_out != 'b' ||
            opened != 2, "replace output");
    balanced();
    FAIL_IF(execute_command("observe 2>&1 > f") || seen_err || seen_out != 'f' ||
            observed != 11, "duplicate before output");
    FAIL_IF(execute_command("observe 2>>f") || execute_command("observe 2>> f") ||
            appends != 2, "stderr append");
    FAIL_IF(execute_command("nested > o") || seen_out != 'o', "script second line");
    FAIL_IF(execute_command("observe > a | first") || lengths != 1, "pipeline restore");
    FAIL_IF(execute_command("cut | mark") != SH_STATUS_ABORTED || marks,
            "pipe continued after interrupted command");
    for (fail_buf = 1; fail_buf <= 2; fail_buf++) {
        buf_calls = lengths = body_calls = refusals = 0;
        FAIL_IF(execute_command("observe | observe | observe") != 2 ||
                lengths != (fail_buf > 1) || body_calls != lengths, "pipe failure");
        FAIL_IF(refusals != 1, "pipe failure message");
        balanced();
    }
    fail_buf = 0;
    fail_push = 1;
    FAIL_IF(execute_command("observe > a | observe") != 2 || refusals != 2, "push refusal");
    fail_push = 0;
    fail_file = 1;
    FAIL_IF(execute_command("observe > a") != 2 || refusals != 3, "file refusal");
    /* 段の中の命令が断ったら、後の段は走らない。文の時、fd 1 にはパイプの 1 段が残る。 */
    pipe_depth = 1;
    body_calls = refusals = 0;
    FAIL_IF(execute_command("observe > a | observe") != 2 || refusals != 1 || body_calls,
            "pipe continued after refusal");
    pipe_depth = 0;
    fail_file = 0;
    balanced();
    FAIL_IF(execute_command("observe") || sh_refused_peek(), "refusal retained");
    probes = 0;
    execute_command("nested gui > f");
    FAIL_IF(denied != 2 || polls || execute_command("sleep 2>&1") || polls != 1,
            "GUI redirect lifetime");
    polls = opened = probes = 0;
    FAIL_IF(execute_command("stop | mark > file") != 130 || opened || marks, "pipeline continued");
    FAIL_IF(execute_command("mark") || marks != 1, "stale interrupt cancelled next line");
    FAIL_IF(execute_command("if x == x time stop") != 130, "nested interrupt");
    script_errexit_set(1);
    FAIL_IF(execute_command("nested x y z") || marks != 2, "empty expansion reused interrupt or lost $?");
    script_errexit_set(0);
    marks = 1;
    FAIL_IF(execute_command("sleep") || polls != 1 || cancels, "stale external interrupt");
    result = (EXEC_KIND_EXITED << 16) | 9;
    FAIL_IF(execute_command("sleep") != 9 || sh_status_get() != 9, "short exit status");
    FAIL_IF(execute_command("DEMO.BIN") != 8, "binary suffix or spelling changed");
    FAIL_IF(execute_command("nested w x y z") != 8 || sh_status_get() != 8, "empty last line hid failure");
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
    failed_path = "a";
    FAIL_IF(execute_command("observe > a 2>&1 > b") != 1 || messages != 4 ||
            seen_err != 'a' || seen_out != 'b' || observed != 11, "redirect order");
    balanced();
    return 0;
}

FILE *stdout;
int fflush(FILE *stream) { return 0; }
void sh_msg(u8 attr, unsigned long id, const char *en, ...)
{
    if (!strcmp(en, "sh: redirect to external command is not supported\n")) denied++;
    if (fail_push || fail_file || fail_buf) {
        FAIL_IF(depth[0] || depth[1] != pipe_depth || depth[2], "redirect depth at refusal");
        FAIL_IF(attr != ATTR_RED, "redirect failure color");
        if (fail_buf == 1) {
            FAIL_IF(strcmp(en, "pipe: stdout buffer lost\n"), "pipe message");
        } else {
            __builtin_va_list args;
            __builtin_va_start(args, en);
            FAIL_IF(strcmp(en, "%s too long (max %d)\n") ||
                    strcmp(__builtin_va_arg(args, const char *), "sh: redirect nesting") ||
                    __builtin_va_arg(args, int) != FD_REDIRECT_NEST, "nesting message");
            __builtin_va_end(args);
        }
        refusals++;
        return;
    }
    if (!probes) return;
    __builtin_va_list args;
    __builtin_va_start(args, en);
    FAIL_IF(active || attr != ATTR_RED || strcmp(en, "%s: write failed '%s': %s\n") ||
            strcmp(__builtin_va_arg(args, const char *), "redirect") ||
            strcmp(__builtin_va_arg(args, const char *), failed_path) ||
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
