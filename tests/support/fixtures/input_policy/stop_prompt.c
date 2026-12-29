/* Observe the line accepted by the product editor after the HW command returns. */
#define execute_command stop_prompt_dispatch
#include "ui.c"

void *__os32_aux; /* crt0 の代役: 常駐シェルに内部の表を渡さない */
static void *landing[5];
static int accepted;
extern int legacy_cooked_take(void);
extern void legacy_cooked_push(u16 entry);

extern int run_echo(char *line);

int stop_prompt_dispatch(const char *line)
{
    char copy[CMD_BUF_SIZE];
    memcpy(copy, line, strlen(line) + 1);
    accepted = run_echo(copy);
    __builtin_longjmp(landing, 1);
}

static void screen_size(int *w, int *h) { *w = 80; *h = 25; }
static int cursor(void) { return 0; }
static int next_key(void)
{
    int key = legacy_cooked_take();
    if (key < 0) __builtin_longjmp(landing, 1);
    return key;
}
extern int set_delivery(u32 mode);
static int no_file(const char *path, int mode) { return OS32_ERR_NOTFOUND; }
static int no_serial(u32 *mode, u32 *baud, u32 *fifo) { return OS32_ERR_NOSYS; }
static int no_setting(const char *key, char *out, u32 cap) { return 0; }
static const char *cwd(void) { return "/"; }
static const char *devname(const char *prefix) { return "hd0"; }
const char *env_get(const char *name) { return "/"; }
void shell_usr_notice(void) {}
void script_source_profile(const char *path) { __builtin_trap(); }

int stop_prompt(void)
{
    const char *tail = "cho ok\r";
    while (*tail) legacy_cooked_push(*tail++);
    KernelAPI saved = *g_api;
    g_api->ime_getkey = next_key;
    g_api->kbd_policy_delivery_set = set_delivery;
    g_api->ime_trygetkey = next_key;
    g_api->kbd_trygetkey = next_key;
    g_api->console_get_size = screen_size;
    g_api->console_get_cursor_x = cursor;
    g_api->console_get_cursor_y = cursor;
    g_api->sys_open = no_file;
    g_api->sys_getcwd = cwd;
    g_api->vfs_devname = devname;
    g_api->serial_get_status = no_serial;
    g_api->bootcfg_get = no_setting;
    accepted = 0;
    if (!__builtin_setjmp(landing)) shell_run(0);
    *g_api = saved;
    return accepted && legacy_cooked_take() == -1;
}
