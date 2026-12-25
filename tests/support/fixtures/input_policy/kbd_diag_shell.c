/* Run both commands with the shared shell and a writable system.cfg fixture. */
#if defined(__PPC__) && defined(SHELL_AS_APP)
#include "userland/ppc/sh/profile.h"
#endif
#include "platform_mem_stat.h"
#include "userland/shell/bootcfg.c"
#include "userland/shell/cmd_sys.c"
#include "userland/shell/cmd_base.c"
#include "userland/shell/kbd_watch.c"

static char contents[128] = "{\"GUI\":0}";
static int no_usb;
static int reads, state, showed_state, unavailable;
static int get_config(const char *key, char *out, u32 cap)
{
    if (strcmp(key, "KDEBUG") || cap < 2) __builtin_trap();
    if (strlen(contents) < 10) return 0;
    out[0] = contents[strlen(contents) - 2];
    out[1] = 0;
    return 1;
}
static int set_config(const char *key, const char *value, int existing)
{
    if (strcmp(key, "KDEBUG") || existing) __builtin_trap();
    const char json[] = "{\"GUI\":0,\"KDEBUG\":0}";
    memcpy(contents, json, sizeof(json));
    contents[sizeof(json) - 3] = *value;
    return 0;
}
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
/* KAPI_SPEC §4 mem_stat, bit 16: a system query says whether the machine has
 * the PC-98 low map. An address-space query never carries the bit. */
struct kdebug kdebug;
u32 ledger_owner_pages(u32 owner) { return owner; }
#ifndef __PPC__
u32 memmap_audit_runs, as_audit_runs, v86_return_audit_runs, boot_pages_audit_runs;
u32 memmap_audit_fail, as_audit_fail, v86_return_audit_fail, boot_pages_audit_fail;
int kselftest_pass, kselftest_fail;
#define EXPECT_LOW MEMSTAT_LEGACY_LOW
#else
#define EXPECT_LOW 0
#endif
static int low_map_flag(void)
{
    MemStat system = {0}, app = {.flags = MEMSTAT_HAS_AS};
    platform_mem_stat_diag(&system);
    platform_mem_stat_diag(&app);
    return system.flags == EXPECT_LOW && app.flags == MEMSTAT_HAS_AS;
}
static int no_keyboard(KbdDiag *out) { reads++; return OS32_ERR_NOSYS; }
/* KAPI_TRIM_DESIGN S2: only 1 indicates NP21/W. */
static int emu_result, absent, detected;
static i32 host_emu(u32 op, void *buf, u32 size)
{
    if (op != KDEBUG_OP_HOST_EMU || size < 2) __builtin_trap();
    memcpy(buf, "v", 2);
    return emu_result;
}
static void print(u8 attr, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    if (!strcmp(fmt, "%s")) {
        const char *s = __builtin_va_arg(args, const char *);
        absent += !strcmp(s, "Not NP21/W.\n");
        detected += !strcmp(s, "NP21/W detected!\n");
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
    .bootcfg_get = get_config, .bootcfg_update = set_config, .mem_stat = memstat,
};
KernelAPI *g_api = &sh_api;
int probe(void)
{
    if (!low_map_flag()) return 8;
    char *cmd[] = {"kbdstat", "-w"};
    if (cmd_kbdstat(1, cmd) != SH_STATUS_ERROR || cmd_kbdstat(2, cmd) != SH_STATUS_ERROR ||
        reads != 2 || unavailable != 2) return 1;
    cmd[0] = "usbstat";
    if (cmd_usbstat(1, cmd) != SH_STATUS_ERROR || no_usb != 1) return 7;
    cmd[0] = "np2";
    sh_api.kdebug_call = host_emu;
    emu_result = OS32_ERR_NOSYS;
    if (cmd_np2(1, cmd) || absent != 1 || detected) return 9;
    emu_result = 0;
    if (cmd_np2(1, cmd) || absent != 2 || detected) return 10;
    emu_result = 1;
    if (cmd_np2(1, cmd) || absent != 2 || detected != 1) return 11;
    cmd[0] = "kdebug";
    cmd[1] = "on";
    if (cmd_kdebug(1, cmd) || showed_state != 1 || cmd_kdebug(2, cmd) ||
        strcmp(contents, "{\"GUI\":0,\"KDEBUG\":1}")) return 2;
    state = 1;
    if (cmd_kdebug(1, cmd) || showed_state != 2) return 3;
    state = 4;
    if (cmd_kdebug(1, cmd) || showed_state != 3) return 4;
    state = 15;
    if (cmd_kdebug(1, cmd) || showed_state != 4) return 6;
    cmd[1] = "off";
    if (cmd_kdebug(2, cmd) || strcmp(contents, "{\"GUI\":0,\"KDEBUG\":0}")) return 5;
    return 0;
}
