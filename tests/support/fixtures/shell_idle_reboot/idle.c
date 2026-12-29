/* SHELL_IDLE_REBOOT (docs/07_shell.md §7-7): drive the product line editor
 * with a scripted clock.  One sys_halt is one tick, so the 6000 ticks of a
 * minute pass without waiting. */
#ifdef SHELL_AS_APP
/* run_shell_probe also builds the sh role; sh.bin never reads the setting. */
int probe(void) { return 0; }
#else
#include <stdarg.h>
#include "ui.c"

#define MINUTE    (60u * OS32_TICK_HZ)
#define BOOT_TICK 500000u       /* boot and the automatic rshell took a while */
#define GIVE_UP   (3u * MINUTE)

void *__os32_aux; /* crt0 の代役: 常駐シェルに内部の表を渡さない */
static KernelAPI api;
KernelAPI *g_api = &api;
const char *cmd_names[] = {0};
int sh_exit_flag, sh_exit_code;

static void *landing[5];
static u32 tick, key_tick, reboot_tick;
static int key_code, reboots, notices, commands;

static void screen_size(int *w, int *h) { *w = 80; *h = 25; }
static int cursor(void) { return 0; }
static u32 now(void) { return tick; }
static void halt(void)
{
    if (++tick - BOOT_TICK > GIVE_UP) __builtin_longjmp(landing, 1);
}
static void reboot(void)
{
    ++reboots;
    reboot_tick = tick;
    __builtin_longjmp(landing, 1);
}
static int setting(const char *key, char *out, u32 cap)
{
    if (!str_eq(key, "SHELL_IDLE_REBOOT") || cap < 2) __builtin_trap();
    out[0] = '1';
    out[1] = 0;
    return 1;
}
static int next_key(void)
{
    int key = key_code;
    if (!key || tick != key_tick) return -1;
    key_code = 0;
    return key;
}
static int delivery(u32 mode) { return 0; }
static int no_action(KbdPolicyAction *event, u32 max) { return 0; }
static void print(u8 color, const char *fmt, ...)
{
    va_list ap;
    if (color != ATTR_YELLOW || !str_eq(fmt, "sh: idle %u min, rebooting\n")) return;
    va_start(ap, fmt);
    if (va_arg(ap, unsigned) == 1) ++notices;
    va_end(ap);
}
static void put(char ch, u8 color) {}
static const char *cwd(void) { return "/"; }
static const char *devname(const char *prefix) { return "hd0"; }
static int no_file(const char *path, int mode) { return OS32_ERR_NOTFOUND; }
static int no_serial(u32 *mode, u32 *baud, u32 *fifo) { return OS32_ERR_NOSYS; }
const char *env_get(const char *name) { return "/"; }
const char *shell_get_path(void) { __builtin_trap(); }
void shell_usr_notice(void) {}
void script_source_profile(const char *path) { __builtin_trap(); }
void sh_refuse(const char *what, int limit) { __builtin_trap(); }
int sh_refused_take(void) { __builtin_trap(); }
void sh_status_set(int status) { __builtin_trap(); }
int os32_ls(const char *path, DirCallback cb, void *ctx) { __builtin_trap(); }
int execute_command(const char *line)
{
    if (line[0]) __builtin_trap();
    ++commands;
    return 0;
}

/* Start the shell at BOOT_TICK, hand it one key key_at ticks later (0 = no
 * key) and return how long after the start it rebooted (0 = it did not). */
static u32 rebooted_after(u32 key_at, int code)
{
    tick = BOOT_TICK;
    key_tick = BOOT_TICK + key_at;
    key_code = code;
    reboots = notices = commands = 0;
    if (!__builtin_setjmp(landing)) shell_run(0);
    return reboots == 1 && notices == 1 ? reboot_tick - BOOT_TICK : 0;
}

int probe(void)
{
    api.get_tick = now;
    api.sys_halt = halt;
    api.sys_reboot = reboot;
    api.bootcfg_get = setting;
    api.ime_trygetkey = next_key;
    api.kbd_policy_delivery_set = delivery;
    api.kbd_policy_action_read = no_action;
    api.kprintf = print;
    api.shell_putchar = put;
    api.console_get_size = screen_size;
    api.console_get_cursor_x = cursor;
    api.console_get_cursor_y = cursor;
    api.sys_getcwd = cwd;
    api.vfs_devname = devname;
    api.sys_open = no_file;
    api.serial_get_status = no_serial;
    /* A2: one notice and one reboot at the first empty read of minute 1. */
    if (rebooted_after(0, 0) != MINUTE) return 1;
    /* A3: an empty Enter one tick before the limit starts the count again. */
    if (rebooted_after(MINUTE - 1, 13) != 2 * MINUTE - 1 || commands != 1) return 2;
    /* F1: so does a key without Enter. */
    if (rebooted_after(MINUTE - 1, 'a') != 2 * MINUTE - 1 || commands) return 3;
    return 0;
}
#endif
