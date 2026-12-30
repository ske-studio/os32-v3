#include <stdio.h>

/* These commands report to the terminal. Keep newlib streams out of the fixture. */
#undef stdout
#define stdout ((FILE *)0)
#define fflush(s) ((void)(s))
#define snprintf(...) (__builtin_trap(), 0)
#include "userland/shell/cmd_file.c"
#include "userland/shell/cmd_mnt.c"
#include "userland/shell/cmd_fs_shared.c"
#include "userland/lib/msg/os32_msg.c"

static KernelAPI api;
KernelAPI *g_api = &api;
int exec_cmd_interrupted(void) { return 0; }
KernelAPI *kapi = &api;

/* KAPI_TRIM_DESIGN S2: discover the medium before sizing the read. */
static int probes, allocations, transfers;
static int no_media, discover, swapped;
static u32 sector_size;
static u8 sector[2048];

static void *dd_alloc(u32 size)
{
    allocations++;
    return sector_size && size == sizeof(sector) ? sector : NULL;
}

static void dd_free(void *ptr) { if (ptr != sector) __builtin_trap(); }
static int dd_count(void) { return 2; }
static int dd_info(int idx, OS32_DevInfo *info, u32 size)
{
    if (size != sizeof(*info)) return OS32_ERR_INVAL;
    *info = (OS32_DevInfo){.size = size, .type = 1, .sect_size = idx ? sector_size : 512};
    strcpy(info->name, idx ? "ud0" : "cd0");
    return 0;
}

static int dd_read(const char *name, u32 lba, int count, void *buf)
{
    if (!count && !buf) {
        probes++;
        if (strcmp(name, "ud0")) return OS32_ERR_INVAL;
        if (no_media) return OS32_ERR_IO;
        if (discover && probes == 1) {
            sector_size = sizeof(sector);
            return OS32_ERR_STALE;
        }
        return 0;
    }
    if (count != (swapped ? 2 : 1) || buf != sector) return OS32_ERR_INVAL;
    transfers++;
    if (swapped) return OS32_ERR_STALE;
    if (lba) return OS32_ERR_INVAL;
    return 0;
}

static int tty(int fd) { return 1; }
static int sync_errors;
static void record_sync(u8 attr, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    if (!strcmp(fmt, "%s") &&
        !strcmp(__builtin_va_arg(args, const char *), fs_strerror(OS32_ERR_IO)))
        sync_errors++;
    __builtin_va_end(args);
}

int shell_sync_retry(void)
{
    char *args[] = {"sync", 0};
    api.sys_isatty = tty;
    api.kprintf = record_sync;
    return cmd_sync(1, args) == SH_STATUS_ERROR && sync_errors == 1 &&
           cmd_sync(1, args) == 0 && sync_errors == 1;
}

int shell_dd_sector_size(void)
{
    char *args[] = {"dd", "ud0", "lba=0", "count=1", "noerr"};
    api.sys_isatty = tty;
    api.kprintf = record_sync;
    api.mem_alloc = dd_alloc;
    api.mem_free = dd_free;
    api.dev_blk_read = dd_read;
    api.dev_count = dd_count;
    api.dev_info = dd_info;
    no_media = 1;
    if (cmd_dd(4, args) != SH_STATUS_ERROR || allocations || probes != 1) return 0;
    no_media = 0;
    if (cmd_dd(4, args) != SH_STATUS_ERROR || allocations || probes != 2) return 0;
    discover = 1;
    probes = 0;
    if (cmd_dd(4, args) || probes != 2 || allocations != 1 || transfers != 1) return 0;
    args[1] = "cd0";
    discover = 0;
    probes = 0;
    sector_size = 512;
    if (cmd_dd(4, args) || probes || allocations != 2 || transfers != 2) return 0;
    /* A medium change stops even noerr: later sectors may be longer. */
    args[1] = "ud0";
    args[3] = "count=2";
    swapped = 1;
    return cmd_dd(5, args) == SH_STATUS_ERROR && probes == 1 && transfers == 3;
}
