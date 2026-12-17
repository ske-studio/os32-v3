/* Run both commands with the shared shell and a writable system.cfg fixture. */
#if defined(__PPC__) && defined(SHELL_AS_APP)
#include "userland/ppc/sh/profile.h"
#endif
#include "userland/shell/cmd_sys.c"
#include "userland/shell/cmd_base.c"
#include "userland/shell/kbd_watch.c"

static char contents[128] = "GUI=0\n";
static int no_usb;
static int reads, state, showed_state, unavailable;
static int open_config(const char *name, int mode)
{
    return !strcmp(name, SYS_SYSTEM_CFG) ? 3 : OS32_ERR_NOTFOUND;
}
static int read_config(int fd, void *buf, u32 size)
{
    int n = strlen(contents);
    if (fd != 3 || size < (u32)n) __builtin_trap();
    for (int i = 0; i < n; i++) ((char *)buf)[i] = contents[i];
    return n;
}
static int write_config(int fd, const void *buf, u32 size)
{
    if (fd != 3 || size >= sizeof(contents)) __builtin_trap();
    for (u32 i = 0; i < size; i++) contents[i] = ((const char *)buf)[i];
    contents[size] = 0;
    return size;
}
static void close_config(int fd) { if (fd != 3) __builtin_trap(); }
static i32 memstat(i32 id, void *buf, u32 size)
{
    if (id || size != sizeof(MemStat)) __builtin_trap();
    MemStat *out = buf;
    out->kdebug_state = state;
    out->kdebug_owner_pages = state == 1 ? 2 : 0;
    out->kdebug_pages = state == 1 ? 2 : 0;
    out->kdebug_open_count = state != 0;
    out->kdebug_pair_crc = 0xaa;
    return size;
}
static int no_keyboard(KbdDiag *out) { reads++; return OS32_ERR_NOSYS; }
static void print(u8 attr, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    if (!strcmp(fmt, "%s")) {
        const char *s = __builtin_va_arg(args, const char *);
        no_usb += !strcmp(s, "usbstat: この版には USB 統計の診断機能がありません\n");
        unavailable += !strcmp(s,
            "kbdstat: unavailable (requires diagnostic image and supported keyboard)\n");
        if (!strcmp(s, "kdebug: off\n")) showed_state = 1;
    }
    if (!strcmp(fmt, "kdebug: on (pair %08x, body %u pages, owner %u pages)\n")) showed_state = 2;
    if (!strcmp(fmt, "kdebug: rejected (%u %s, file pair %08x)\n")) {
        u32 rejected = __builtin_va_arg(args, u32);
        const char *name = __builtin_va_arg(args, const char *);
        if (rejected == 4 && !strcmp(name, "PAIR_MISMATCH")) showed_state = 3;
        if (rejected == 15 && !strcmp(name, "BUSY")) showed_state = 4;
    }
    __builtin_va_end(args);
}
void shell_print_help(const char *name) { __builtin_trap(); }
void sh_refuse(const char *name, int max) { __builtin_trap(); }
int exec_cmd_interrupted(void) { return 0; }
static KernelAPI sh_api = {
    .version = KAPI_VERSION, .kbd_diag = no_keyboard, .kprintf = print,
    .sys_open = open_config, .sys_read = read_config, .sys_write = write_config,
    .sys_close = close_config, .mem_stat = memstat,
};
KernelAPI *g_api = &sh_api;
int probe(void)
{
    char *cmd[] = {"kbdstat", "-w"};
    if (cmd_kbdstat(1, cmd) != SH_STATUS_ERROR || cmd_kbdstat(2, cmd) != SH_STATUS_ERROR ||
        reads != 2 || unavailable != 2) return 1;
    cmd[0] = "usbstat";
    if (cmd_usbstat(1, cmd) != SH_STATUS_ERROR || no_usb != 1) return 7;
    cmd[0] = "kdebug";
    cmd[1] = "on";
    if (cmd_kdebug(1, cmd) || showed_state != 1 || cmd_kdebug(2, cmd) ||
        strcmp(contents, "GUI=0\nKDEBUG=1\n")) return 2;
    state = 1;
    if (cmd_kdebug(1, cmd) || showed_state != 2) return 3;
    state = 4;
    if (cmd_kdebug(1, cmd) || showed_state != 3) return 4;
    state = 15;
    if (cmd_kdebug(1, cmd) || showed_state != 4) return 6;
    cmd[1] = "off";
    if (cmd_kdebug(2, cmd) || strcmp(contents, "GUI=0\nKDEBUG=0\n")) return 5;
    return 0;
}
