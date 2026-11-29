#include <stdarg.h>
#include "shell.h"
#include "sys/input/input_delivery.h"
#include "sys/hal/input/in2_int.h"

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
    if (byte_failure && !next) return OS32_ERR_BUSY;
    mode = next;
    return 0;
}

unsigned input_test_irq;
static const KbdPolicySnapshot foreground = {.owner = 1, .exec_gen = 1,
                                             .context = INPUT_CONTEXT_LINE_EDIT};
int input_context_snapshot(KbdPolicySnapshot *out) { *out = foreground; return 0; }
int input_context_action_mode(u32 owner, u32 gen) { return mode; }
int in2_excl_keyboard(void) { return 0; }
static unsigned queued;

/* Fill both product rings before either reader polls. IDLE models a gap in
 * arrival, and Enter lets the shell dispatch before the next batch arrives. */
static void supply(void)
{
    if (queued) return;
    while (*input >= 0 && queued < 64) {
        int token = *input;
        if (token == 'X') {
            legacy_cooked_push('x');
            if (++overflow_keys > CMD_BUF_SIZE) ++input;
        } else {
            ++input;
            if (token >= 0x10000) {
                KbdPolicyAction event = {.action = token - 0x10000};
#ifndef __PPC__
                if (event.action == KBD_POLICY_ACTION_EOF_INPUT) event.value = 13;
#endif
                if (!input_delivery_action(&foreground, &event)) __builtin_trap();
            } else legacy_cooked_push(token);
        }
        ++queued;
        if (token == 13) break;
    }
}

static int action(KbdPolicyAction *event, u32 max)
{
    if (!mode || ++polls > 10000) __builtin_trap();
    supply();
    if (!queued && *input == STOP) __builtin_longjmp(landing, 1);
    if (!queued && *input == OS32_ERR_STALE) return *input;
    unsigned n = input_delivery_read_actions(event, max);
    queued -= n;
    return n;
}

static int key(void)
{
    supply();
    int result = legacy_cooked_take();
    if (result >= 0) --queued;
    return result;
}

static i32 yield(void)
{
    if (queued || *input != IDLE || (waits && !cleared)) __builtin_trap();
    ++input;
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
    if (waits == 1 && !queued && *input == IDLE) cleared = 1;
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
        ACTION(CANCEL_LINE), 'x', ACTION(EOF_INPUT), 'y', 27, 'x',
        'X', IDLE, ACTION(CANCEL_LINE), IDLE, 'z', ACTION(EOF_INPUT),
#ifdef __PPC__
        27,
#else
        27, 'z',
#endif
        13,
        ACTION(EOF_INPUT),
#ifndef __PPC__
        'x', ACTION(CANCEL_LINE), ACTION(EOF_INPUT), 13,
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
    if (*input != STOP || commands != 1 || waits != 2 || error) return 2;
    mode = 0;
    input = (const int[]){OS32_ERR_STALE};
    shell_run(0);
    if (mode || error != OS32_ERR_STALE || sh_exit_code != SH_STATUS_ERROR) return 3;
    input = (const int[]){'z', 13};
    byte_failure = 1;
    shell_run(0);
    return error != OS32_ERR_BUSY || commands != 1;
}
