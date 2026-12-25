#include "../fail.h"
#include "main.c"
#include "cmd_script.c"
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
static i32 request(const char *cmd) { running = 1; return 7; }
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
static int redirect(int fd, const char *path, int mode) { ++opened; return 0; }
static int redirect_buf(int fd, u8 *buf, u32 size, u32 len) { return 0; }
static u32 length(int fd) { return 0; }
static void reset(int fd) {}
static u32 tick(void) { return ticks; }
static int peek(void) { return -1; }
static void print(u8 attr, const char *fmt, ...) {}
static void put(char ch, u8 attr) {}
static void *alloc(u32 size) { static char buf[MAX_PIPE_STAGES * CMD_BUF_SIZE]; return buf; }
static void release(void *ptr) {}

int probe(void)
{
    static KernelAPI api = {
        .kbd_policy_action_read = action, .launch_req = request, .launch_poll = poll,
        .launch_cancel = cancel, .sys_yield = yield_cpu, .get_tick = tick,
        .kbd_getchar = key, .kbd_peekkey = peek, .kprintf = print, .shell_putchar = put,
        .sys_redirect_fd = redirect, .sys_redirect_fd_buf = redirect_buf,
        .sys_redirect_get_buf_len = length, .sys_reset_redirect = reset,
        .mem_alloc = alloc, .mem_free = release,
    };
    static const ShellCmd cmds[] = {
        {"stop", stop}, {"mark", mark}, {"script", script}, {"if", cmd_if},
        {"time", cmd_time}, {"ask", cmd_ask}, {0}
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
    return 0;
}

FILE *stdout;
int fflush(FILE *stream) { return 0; }
void sh_msg(u8 attr, unsigned long id, const char *en, ...) {}
const char *os32_msg(unsigned long id, const char *en) { return en; }
int env_expand(const char *src, char *dst, int max) { memcpy(dst, src, strlen(src)+1); return 0; }
const char *env_get(const char *key) { return 0; }
void env_set(const char *key, const char *value) { FAIL("ask set variable"); }
void sh_erase_cells(char ch) {}
int os32_ls(const char *path, DirCallback cb, void *ctx) { FAIL("unexpected ls"); }
int os32_help_show(const char *name) { FAIL("unexpected help"); }
int shell_cmd_hw(int argc, char **argv) { FAIL("unexpected hw"); }
char *strncpy(char *d, const char *s, size_t n) { return memcpy(d, s, strlen(s)+1); }
char *strcat(char *d, const char *s) { memcpy(d + strlen(d), s, strlen(s)+1); return d; }
char *strncat(char *d, const char *s, size_t n) { FAIL("unexpected PATH"); }
