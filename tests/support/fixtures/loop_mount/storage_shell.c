#include "userland/shell/cmd_file.c"
#include "userland/shell/cmd_mnt.c"
#include "userland/shell/cmd_fs_shared.c"
#include "userland/lib/msg/os32_msg.c"

static KernelAPI api;
KernelAPI *g_api = &api;
int exec_cmd_interrupted(void) { return 0; }
KernelAPI *kapi = &api;

static int dd_io;

static void *dd_alloc(u32 size)
{
    dd_io++;
    return 0;
}

static int dd_read(const char *name, u32 lba, int count, void *buf)
{
    dd_io++;
    return OS32_ERR_IO;
}

static int sync_errors;
static void record_sync(u8 attr, const char *fmt, ...)
{
    __builtin_va_list args;
    __builtin_va_start(args, fmt);
    if (!strcmp(fmt, "sync: %s\n") &&
        !strcmp(__builtin_va_arg(args, const char *), fs_strerror(OS32_ERR_IO)))
        sync_errors++;
    __builtin_va_end(args);
}

int shell_sync_retry(void)
{
    char *args[] = {"sync", 0};
    api.kprintf = record_sync;
    return cmd_sync(1, args) == SH_STATUS_ERROR && sync_errors == 1 &&
           cmd_sync(1, args) == 0 && sync_errors == 1;
}

int shell_dd_rejects_ud(void)
{
    char *args[] = {"dd", "ud0", "lba=0", "count=1"};
    api.mem_alloc = dd_alloc;
    api.dev_blk_read = dd_read;
    return cmd_dd(4, args) == SH_STATUS_ERROR && !dd_io;
}
