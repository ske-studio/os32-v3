#include <stdarg.h>
#include "../fail.h"
#include "shell.h"
#include "kbd_contract.h"
#include "sys/input/input_delivery.h"
#include "sys/hal/input/in2_int.h"

#define ACTION(id) (0x10000 + KBD_POLICY_ACTION_##id)
enum { IDLE = -100, STOP = -101 };
void *__os32_aux; /* crt0 の代役: 常駐シェルに内部の表を渡さない */
static const int *input;
static int overflow_keys, cleared;
static int empty_commands, commands, waits, error, polls, byte_failure;
static void *landing[5];
static KernelAPI api;
KernelAPI *g_api = &api;
const char *cmd_names[] = {0};
int sh_exit_flag, sh_exit_code;
static int deliveries, busy, profile_exit;
#ifdef SHELL_AS_APP
int sh_terminal_input;
static int injected, prompts;
static int terminal_key(void)
{
    const char *keys = "tick\rexit\r";
    if (!keys[injected]) __builtin_trap();
    return keys[injected++];
}
#endif

static int delivery(u32 next)
{
    ++deliveries;
    if (busy) return OS32_ERR_BUSY;
    if (byte_failure && !next) return OS32_ERR_BUSY;
    return input_context_delivery_set(1, 1, next);
}

unsigned input_test_irq;
static KbdPolicySnapshot foreground;
static void discard_interrupt(void) {}
void input_work_invalidate_locked(void) {}
int in2_excl_keyboard(void) { return 0; }
static unsigned queued;

/* Fill both rings before polling, including input beyond Enter. */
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
    }
}

static int action(KbdPolicyAction *event, u32 max)
{
    if (!input_context_action_mode(1, 1) || ++polls > 10000) __builtin_trap();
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

static void wait_for_input(void)
{
    if (queued || *input != IDLE || (waits && !cleared)) __builtin_trap();
    ++input;
    ++waits;
}

static i32 yield(void)
{
#ifdef SHELL_AS_APP
    wait_for_input();
#else
    __builtin_trap();
#endif
    return 0;
}

#ifdef __PPC__
#include "arch_exec_kapi.h"
#include "arch_io.h"
#include "ppc_oea.h"
#include "io_work.h"
#include "sys/net/nic.h"
volatile u32 kctx_irq_depth;
u32 ppc_irq_save(void)
{
    unsigned previous = input_test_irq;
    input_test_irq = 1;
    return previous;
}
void ppc_irq_restore(u32 saved) { input_test_irq = saved; }
int ppc_irq_enabled(void) { return !input_test_irq; }
void ppc_enable(void) { input_test_irq = 0; }
int io_dispatch(u32 budget) { return 0; }
int net_rx_recent(u32 window_ms) { return 0; }
int net_link_backlog(void) { return 0; }
u32 ppc_read_pvr(void) { return PPC_PVR_7400 << 16; }
void ppc_7400_stream_stop(void) {}
void ppc_cpu_nap(void) { wait_for_input(); }
#endif

static void halt(void)
{
#ifdef SHELL_AS_APP
    __builtin_trap();
#elif defined(__PPC__)
    if (arch_kapi_wait_once()) __builtin_trap();
#else
    wait_for_input();
#endif
}
int execute_command(const char *line)
{
    if (input_context_action_mode(1, 1)) __builtin_trap();
#ifdef SHELL_AS_APP
    if (sh_terminal_input) {
        if (!str_eq(line, commands ? "exit" : "tick")) __builtin_trap();
        sh_exit_flag = ++commands == 2;
        return 0;
    }
#endif
    if (!line[0]) {
        ++empty_commands;
        return 0;
    }
    FAIL_IF(!str_eq(line, "zo"), "path_partial");
    if (input_context_owner_begin(1, 1) || legacy_cooked_peek() != -1) __builtin_trap();
    legacy_cooked_push('b');
    if (legacy_cooked_take() != 'b' || input_context_owner_end(1, 1)) __builtin_trap();
    ++commands;
    return 0;
}

static void print(u8 color, const char *fmt, ...)
{
    if (waits == 1 && !queued && *input == IDLE) cleared = 1;
#ifdef SHELL_AS_APP
    if (color == ATTR_WHITE && str_eq(fmt, "%s")) {
        va_list ap;
        va_start(ap, fmt);
        if (str_eq(va_arg(ap, const char *), "sh> ")) ++prompts;
        va_end(ap);
    }
#endif
    if (color == ATTR_RED) {
        va_list ap;
        va_start(ap, fmt);
        error = va_arg(ap, int);
        va_end(ap);
    }
}
static void put(char ch, u8 color)
{
    /* 常駐は行の取消時に入力部分を空白で消し、プロンプトを再出力しない。 */
    if (ch == ' ' && waits == 1 && !queued && *input == IDLE) cleared = 1;
}
static void utf8(const char *s, u8 color) {}
static void screen_size(int *w, int *h) { *w = 80; *h = 25; }
static int cursor(void) { return 0; }
static void move(int x, int y) {}
static const char *cwd(void) { return "/"; }
static const char *devname(const char *prefix) { return "hd0"; }
static int open_file(const char *s, int mode)
{
    return profile_exit && str_eq(s, "/etc/profile") ? 1 : -1;
}
static void close_file(int fd) {}
static int serial(u32 *a, u32 *b, u32 *c) { return OS32_ERR_NOSYS; }
static int no_setting(const char *key, char *out, u32 cap) { return 0; }
const char *env_get(const char *name) { return "/"; }
const char *shell_get_path(void) { return "/first:/cd0:/last"; }
void shell_usr_notice(void) {}
void script_source_profile(const char *path) { sh_exit_flag = 1; }
void sh_refuse(const char *what, int limit) { __builtin_trap(); }
int sh_refused_take(void) { __builtin_trap(); }
void sh_status_set(int status) { __builtin_trap(); }
int os32_ls(const char *path, DirCallback cb, void *ctx)
{
    if (str_eq(path, "/first")) cb(&(DirEntry_Ext){.name = "zoom.bin"}, ctx);
    else if (str_eq(path, "/last")) cb(&(DirEntry_Ext){.name = "zone.bin"}, ctx);
    else {
        cb(&(DirEntry_Ext){.name = "zap.bin"}, ctx);
        return OS32_ERR_NOMEDIUM;
    }
    return 0;
}

/* A command leaves two accepted bytes behind a full unread editor batch.
 * The switch back to ACTION must keep the confirming Enter at the tail. */
static int queued_byte_tail(void)
{
    KbdPolicyAction cancel = {.action = KBD_POLICY_ACTION_CANCEL_LINE}, out;
    if (delivery(KBD_POLICY_DELIVERY_ACTION)) return 1;
    for (unsigned i = 0; i < KBD_BUF_SIZE; ++i) legacy_cooked_push('x');
    if (!input_delivery_action(&foreground, &cancel) || delivery(KBD_POLICY_DELIVERY_BYTE))
        return 1;
    legacy_cooked_push('z');
    legacy_cooked_push(13);
    if (delivery(KBD_POLICY_DELIVERY_ACTION)) return 1;
    for (unsigned i = 0; i < KBD_BUF_SIZE; ++i)
        if (legacy_cooked_take() != 'x') return 1;
    return legacy_cooked_take() != -1 || input_delivery_read_actions(&out, 1) != 1 ||
           out.action != cancel.action || legacy_cooked_take() != 'z' ||
           legacy_cooked_take() != 13 || legacy_cooked_take() != -1;
}

int probe(void)
{
    static const int edited[] = {
        ACTION(CANCEL_LINE), 'x', ACTION(EOF_INPUT), 'y', 27, 'x',
        'X', IDLE, ACTION(CANCEL_LINE), IDLE, 'z', 9, ACTION(EOF_INPUT),
#ifdef __PPC__
        27,
#else
        27, 'z', 9,
#endif
        13,
#ifndef __PPC__
        ACTION(EOF_INPUT), 'x', ACTION(CANCEL_LINE),
#endif
        13, ACTION(EOF_INPUT),
#ifndef __PPC__
        13,
#endif
        STOP
    };
    if (input_context_first_shell(1) || input_context_snapshot(&foreground)) return 4;
    input_context_discard_register(discard_interrupt);
    api.kbd_policy_delivery_set = delivery;
    api.kbd_policy_action_read = action;
#ifdef SHELL_AS_APP
    api.kbd_trygetkey = key;
#else
    api.ime_trygetkey = key;
#endif
    api.sys_yield = yield;
    api.sys_halt = halt;
    api.kprintf = print;
    api.shell_putchar = put;
    api.shell_print_utf8 = utf8;
    api.console_get_size = screen_size;
    api.console_get_cursor_x = cursor;
    api.console_get_cursor_y = cursor;
    api.console_set_cursor = move;
    api.sys_getcwd = cwd;
    api.vfs_devname = devname;
    api.sys_open = open_file;
    api.serial_get_status = serial;
    api.bootcfg_get = no_setting;
    /* After the idle wait, both rings receive the full batch before input is read. */
#ifdef __PPC__
    input = (const int[]){IDLE, 13, 'x', ACTION(CANCEL_LINE), 13, ACTION(EOF_INPUT), STOP};
    const int expected_empty = 2;
#else
    input = (const int[]){IDLE, 13, ACTION(EOF_INPUT), 13, STOP};
    const int expected_empty = 1;
#endif
    if (!__builtin_setjmp(landing)) shell_run(0);
    if (commands || empty_commands != expected_empty || waits != 1 || queued || *input != STOP) return 5;
#ifdef SHELL_AS_APP
    if (input_context_action_mode(1, 1)) return 6;
#endif
    if (queued_byte_tail()) return 7;
    waits = 0;
    input = edited;
    if (!__builtin_setjmp(landing)) shell_run(0);
#ifdef SHELL_AS_APP
    if (input_context_action_mode(1, 1)) return 1;
#else
    if (!input_context_action_mode(1, 1)) return 1;
#endif
    if (*input != STOP || commands != 1 || waits != 2 || error) return 2;
    input = (const int[]){OS32_ERR_STALE};
    shell_run(0);
    if (input_context_action_mode(1, 1) || error != OS32_ERR_STALE || sh_exit_code != SH_STATUS_ERROR) return 3;
    input = (const int[]){'z', 13};
    byte_failure = 1;
    shell_run(0);
    if (error != OS32_ERR_BUSY || commands != 1) return 8;
#ifdef SHELL_AS_APP
    byte_failure = 0;
    if (delivery(KBD_POLICY_DELIVERY_BYTE)) return 12;
    api.sys_close = close_file;
    api.kbd_getkey = terminal_key;
    busy = 1;
    prompts = error = sh_exit_code = deliveries = polls = commands = 0;
    shell_run(0);
    if (prompts || deliveries != 1 || error != OS32_ERR_BUSY || sh_exit_code != 1 || polls) return 9;
    sh_terminal_input = profile_exit = 1;
    deliveries = sh_exit_code = 0;
    shell_run(0);
    if (!sh_exit_flag || prompts || injected || deliveries || polls) return 10;
    profile_exit = sh_exit_flag = 0;
    shell_run(0);
    if (!sh_exit_flag || commands != 2 || prompts != 2 || injected != 10 || deliveries || polls) return 11;
#endif
    return 0;
}
