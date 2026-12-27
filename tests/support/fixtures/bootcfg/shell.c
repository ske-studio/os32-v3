#include "userland/shell/cmd_sys.c"
static int mouse_saved, mouse_next;
void sh_msg(u8 attr, unsigned long id, const char *en, ...)
{
    if (id == M_GUI_MOUSE_NEXT) mouse_next = mouse_saved;
}
#include "userland/shell/cmd_script.c"

int sh_exit_flag, sh_exit_code, sh_in_sfs;
static int result, refused, marker, status, writes, switched, notice, options;
static int (*command)(int, char **);
static int count;
static char **args;
static const char *key, *value;
static int existing, shown;

static int asked;
static const char *expected_launch;
static int answer(void)
{
    asked++;
    expected_launch = count == 5 ? "/bin/gfxmodes.bin set 800x600 16 60" : "/bin/gfxmodes.bin set 16";
    result = 0;
    return 'y';
}
int sh_exec_result(const char *line, int *kind, int *code)
{
    if (!expected_launch || strcmp(line, expected_launch)) __builtin_trap();
    expected_launch = NULL;
    *kind = EXEC_KIND_EXITED;
    *code = result;
    return 0;
}
int sh_status_from_kind(int kind, int code) { return code; }

int exec_cmd_interrupted(void) { return 0; }
int shell_print_kdebug(int verbose) { return 0; }
void shell_print_help(const char *name) {}
void sh_refuse(const char *name, int limit)
{
    if (limit != SYS_CFG_BYTES - 1) __builtin_trap();
    refused = 1;
}
int sh_refused_take(void)
{
    int flag = refused;
    refused = 0;
    return flag;
}
static void print(u8 attr, const char *fmt, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, fmt);
    if (!strcmp(fmt, "%s%s")) ++options;
    if (!strcmp(fmt, "GUI_MOUSE=%s (system.cfg)\n"))
        mouse_saved = !strcmp(__builtin_va_arg(ap, const char *), value);
    if (!strcmp(fmt, "%s") || !strcmp(fmt, "%s\n")) {
        const char *s = __builtin_va_arg(ap, const char *);
        shown = !strcmp(s, "keys") ? 1 : !strcmp(s, "real") ? 2 : 0;
        notice += !strcmp(s, "With GUI=1, auto-start uses pc98 even with GFX=geforce");
    }
    __builtin_va_end(ap);
}
static int get(const char *k, char *out, u32 cap)
{
    if (result) return -1;
    if (cap < 3) __builtin_trap();
    if (!strcmp(k, "GUI_MOUSE")) {
        if (cap < 5) __builtin_trap();
        memcpy(out, value, 5);
        return 1;
    }
    memcpy(out, "30", 3);
    return 1;
}
static int save(const char *k, const char *v, int only)
{
    ++writes;
    key = k;
    value = v;
    existing = only;
    return result;
}
static int peek(void) { return -1; }
static u32 tick(void) { return 0; }
static int change(const char *path) { ++switched; return 0; }
static void leave(int code) { sh_exit_flag = 1; sh_exit_code = code; }
static KernelAPI api = {
    .kbd_getkey = answer, .bootcfg_get = get, .bootcfg_update = save, .kprintf = print,
    .sys_exit = leave, .sys_switch_shell = change, .kbd_peekkey = peek, .get_tick = tick,
};
KernelAPI *g_api = &api;
KernelAPI *kapi = &api;
int execute_command(const char *line)
{
    if (*line == 'M') { ++marker; return 0; }
    return status = command(count, args);
}

static int run(int (*fn)(int, char **), int n, char **argv, int rc, int want, int stop, int exit)
{
    static char lines[2][SCRIPT_MAX_LINE] = {"command", "Marker"};
    script_lines = lines;
    script_line_count = 2;
    command = fn;
    count = n;
    args = argv;
    result = rc;
    sh_exit_flag = switched = marker = writes = notice = options = 0;
    mouse_saved = mouse_next = 0;
    int last;
    return script_exec(&last) == stop && status == want && marker == (!stop && !exit) &&
           sh_exit_flag == exit && switched == exit && !sh_exit_code && !refused;
}

#define CHECK(expr) do { if (!(expr)) return __LINE__; } while (0)
int main(void)
{
    char *lang[] = {"lang", "ja"};
    CHECK(run(cmd_lang, 2, lang, 0, 0, 0, 0));
    CHECK(!strcmp(key, "LANG") && !strcmp(value, "ja"));
    char *debug[] = {"kdebug", "on"};
    CHECK(run(cmd_kdebug, 2, debug, 0, 0, 0, 0));
    CHECK(run(cmd_kdebug, 1, debug, 1023, 1, 0, 0));
    CHECK(run(cmd_kdebug, 2, debug, 1023, 1, 1, 0));
    CHECK(run(cmd_kdebug, 2, debug, -1, 1, 0, 0));
    int seconds;
    CHECK(bootcfg_read_timeout(&api, &seconds) < 0 && !seconds);
    result = 0;
    CHECK(bootcfg_read_timeout(&api, &seconds) == 1 && seconds == 30);
    char *lan[] = {"sfs", "lan", "peer", "auto"};
    char *mouse[] = {"os32gui", "mouse", "keys"};
    CHECK(run(cmd_os32gui, 3, mouse, 0, 0, 0, 0) && writes == 1 && !existing);
    CHECK(!strcmp(key, "GUI_MOUSE") && !strcmp(value, "KEYS") && mouse_next);
    shown = 0;
    CHECK(run(cmd_os32gui, 2, mouse, 0, 0, 0, 0) && !writes && shown == 1);
    mouse[2] = "real";
    CHECK(run(cmd_os32gui, 3, mouse, 0, 0, 0, 0) && writes == 1 && !strcmp(value, "REAL") && mouse_next);
    shown = 0;
    CHECK(run(cmd_os32gui, 2, mouse, 0, 0, 0, 0) && !writes && shown == 2);
    mouse[2] = "auto";
    CHECK(run(cmd_os32gui, 3, mouse, 0, 2, 0, 0) && !writes);
    char *gui[] = {"os32gui", "on", "extra"};
    char *timed[] = {"os32gui", "-t", "00030"};
    char *gfx[] = {"gfxmode", "diag", "off"};
    CHECK(run(shell_sfs_lan, 4, lan, 0, 0, 0, 0) && !strcmp(key, "SFS_LAN_PEER") && !*value);
    CHECK(run(cmd_os32gui, 3, gui, 0, 2, 0, 0) && !writes);
    CHECK(run(cmd_os32gui, 1, gui, 0, 0, 0, 1) && writes == 1 && existing && !strcmp(value, "0"));
    CHECK(run(cmd_os32gui, 3, timed, 0, 0, 0, 1) && !existing && !strcmp(value, "30"));
    for (int i = 0; i < 2; ++i) {
        int rc = i ? 1023 : -1;
        CHECK(run(shell_sfs_lan, 4, lan, rc, 1, i, 0));
        CHECK(run(cmd_os32gui, 2, gui, rc, i, i, 0));
        CHECK(run(cmd_os32gui, 1, gui, rc, i, i, !i) && writes == 1);
        CHECK(run(cmd_os32gui, 3, timed, rc, 1, i, 0));
        CHECK(run(cmd_gfxmode, 3, gfx, rc, 1, i, 0));
    }
    char *list[] = {"gfxmode", "list", "8"};
    char *test[] = {"gfxmode", "test", "16"};
    expected_launch = "/bin/gfxmodes.bin list";
    CHECK(run(cmd_gfxmode, 2, list, 0, 0, 0, 0) && !expected_launch && !writes);
    expected_launch = "/bin/gfxmodes.bin list 8";
    CHECK(run(cmd_gfxmode, 3, list, 0, 0, 0, 0) && !expected_launch && !writes);
    expected_launch = "/bin/gfxmodes.bin test 16";
    CHECK(run(cmd_gfxmode, 3, test, 1, 1, 0, 0) && !expected_launch && !writes);
    /* gfxmodes checks the arguments and prints the usage. */
    expected_launch = "/bin/gfxmodes.bin test";
    CHECK(run(cmd_gfxmode, 2, test, 2, 2, 0, 0) && !expected_launch && !writes);
    for (int code = 12; code >= 10; code--) {
        expected_launch = "/bin/gfxmodes.bin test 16";
        CHECK(run(cmd_gfxmode, 3, test, code, 0, 0, 0) && !expected_launch && asked == (code == 10));
    }
    char *large[] = {"gfxmode", "test", "800x600", "16", "60"};
    expected_launch = "/bin/gfxmodes.bin test 800x600 16 60";
    CHECK(run(cmd_gfxmode, 5, large, 10, 0, 0, 0) && !expected_launch && asked == 2);
    char *range[] = {"gfxmode", "monitor", "30-81", "56-76", "110"};
    expected_launch = "/bin/gfxmodes.bin monitor 30-81 56-76 110";
    CHECK(run(cmd_gfxmode, 5, range, 0, 0, 0, 0) && !expected_launch);
    gfx[1] = "bogus";
    CHECK(run(cmd_gfxmode, 2, gfx, 0, 2, 0, 0) && !writes);
    CHECK(run(cmd_gfxmode, 1, gfx, 0, 2, 0, 0) && !writes);
#ifdef EXPECT_POWERMAC
    char *names[] = {"auto", "of_fb", "rage128"};
#else
    char *names[] = {"auto", "pc98", "pegc", "cirrus", "geforce", "trident"};
#endif
    int count = sizeof(names) / sizeof(names[0]);
    CHECK(options == count);
    for (int i = 0; i < count; ++i) {
        gfx[1] = names[i];
        CHECK(run(cmd_gfxmode, 2, gfx, 0, 0, 0, 0) && writes && !strcmp(value, names[i]));
        if (!strcmp(names[i], "geforce")) CHECK(notice);
    }
    gfx[1] = "geforce";
    CHECK(run(cmd_gfxmode, 3, gfx, 0, 2, 0, 0) && !writes);
#ifndef EXPECT_POWERMAC
    CHECK(run(cmd_gfxmode, 2, gfx, 1023, 1, 1, 0));
    CHECK(run(cmd_gfxmode, 2, gfx, -1, 1, 0, 0));
#endif
    return 0;
}
