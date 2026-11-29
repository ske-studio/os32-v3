#include <stdarg.h>
#include "shell.h"

#define ACTION(id) (0x10000 + KBD_POLICY_ACTION_##id)
enum { IDLE = -100, STOP = -101 };
static const int *input;
static int overflow_keys, cleared;
static int mode, commands, waits, error, polls, byte_failure;
static void *landing[5];
static KernelAPI api;
KernelAPI *g_api = &api;
const char *cmd_names[] = {0};
int sh_exit_flag, sh_exit_code;

static int delivery(u32 next)
{
    if (mode == (int)next) __builtin_trap();
    if (byte_failure && !next) return OS32_ERR_BUSY;
    mode = next;
    return 0;
}

static int action(KbdPolicyAction *event, u32 max)
{
    if (!mode || max != 1 || ++polls > 10000) __builtin_longjmp(landing, 1);
    if (*input == STOP) __builtin_longjmp(landing, 1);
    if (*input == OS32_ERR_STALE) return *input;
    if (*input < 0x10000) return 0;
    event->action = *input++ - 0x10000;
    return 1;
}

static int key(void)
{
    if (*input == 'X') {
        if (++overflow_keys > CMD_BUF_SIZE) ++input;
        return 'x';
    }
    if (*input == 'z' && !cleared) __builtin_trap();
    return *input >= 0 && *input < 0x10000 ? *input++ : -1;
}
static i32 yield(void)
{
    if (*input++ != IDLE) __builtin_longjmp(landing, 1);
    ++waits;
    return 0;
}
int execute_command(const char *line)
{
    if (mode || line[0] != 'z' || line[1]) __builtin_trap();
    ++commands;
    return 0;
}

static void print(u8 color, const char *fmt, ...)
{
    if (overflow_keys > CMD_BUF_SIZE && *input == 'z') cleared = 1;
    if (color == ATTR_RED) {
        va_list ap;
        va_start(ap, fmt);
        error = va_arg(ap, int);
        va_end(ap);
    }
}
static void put(char ch, u8 color) {}
static void utf8(const char *s, u8 color) {}
static int cursor(void) { return 0; }
static void move(int x, int y) {}
static const char *cwd(void) { return "/"; }
static int open_file(const char *s, int mode) { return -1; }
static int serial(u32 *a, u32 *b, u32 *c) { return OS32_ERR_NOSYS; }
const char *env_get(const char *name) { return "/"; }
const char *shell_get_path(void) { __builtin_trap(); }
void script_source_profile(const char *path) { __builtin_trap(); }
void sh_refuse(const char *what, int limit) { __builtin_trap(); }
int sh_refused_take(void) { __builtin_trap(); }
void sh_status_set(int status) { __builtin_trap(); }
int os32_ls(const char *path, DirCallback cb, void *ctx) { __builtin_trap(); }

int probe(void)
{
    static const int edited[] = {
        IDLE, ACTION(CANCEL_LINE), 'x', ACTION(EOF_INPUT), 'y', 27, 'x',
        'X', ACTION(CANCEL_LINE), 'z', ACTION(EOF_INPUT),
#ifdef __PPC__
        27,
#else
        27, 'z',
#endif
        13,
        ACTION(EOF_INPUT),
#ifndef __PPC__
        'x', 27, ACTION(EOF_INPUT), 13,
#endif
        STOP
    };
    api.kbd_policy_delivery_set = delivery;
    api.kbd_policy_action_read = action;
#ifdef SHELL_AS_APP
    api.kbd_trygetkey = key;
#else
    api.ime_trygetkey = key;
#endif
    api.sys_yield = yield;
    api.kprintf = print;
    api.shell_putchar = put;
    api.shell_print_utf8 = utf8;
    api.console_get_cursor_y = cursor;
    api.console_set_cursor = move;
    api.sys_getcwd = cwd;
    api.sys_open = open_file;
    api.serial_get_status = serial;
    input = edited;
    if (!__builtin_setjmp(landing)) shell_run(0);
#ifdef SHELL_AS_APP
    if (mode) return 1;
#else
    if (!mode) return 1;
#endif
    if (*input != STOP || commands != 1 || waits != 1 || error) return 2;
    mode = 0;
    input = (const int[]){OS32_ERR_STALE};
    shell_run(0);
    if (mode || error != OS32_ERR_STALE || sh_exit_code != SH_STATUS_ERROR) return 3;
    input = (const int[]){'z', 13};
    byte_failure = 1;
    shell_run(0);
    return error != OS32_ERR_BUSY || commands != 1;
}
