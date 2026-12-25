#include "boot_fsck.h"
#include "config.h"
#include "exec.h"
#include "ext2.h"
#include "ext2_ctx.h"
#include "input_service.h"
#include "kprintf.h"
#include "kstring.h"
#include "sys.h"
#include "vfs.h"

/* PC-98 aliases kprintf to console_printf. PowerMac logs separately. */
#define NOTICE(...) do { \
    console_printf(KLOG_ATTR, "[BOOT] fsck: " __VA_ARGS__); \
    if (kprintf != console_printf) kprintf(KLOG_ATTR, "[BOOT] fsck: " __VA_ARGS__); \
} while (0)

int boot_root_pending(void)
{
    Ext2Ctx *ctx = ext2_check_root();
    return ctx && ctx->check_mode;
}

static void wait_for_key(void)
{
    u32 start, now, hi;
    while (input_trygetkey() >= 0) ;
    NOTICE("press a key to continue (continues by itself in 30 seconds)\n");
    if (sys_time_now(&start, &hi)) return;
    while (input_trygetkey() < 0 && !sys_time_now(&now, &hi) && now - start < 30000000u)
        ;
}

void boot_root_check(void)
{
    Ext2Ctx *ctx = ext2_check_root();
    if (!ctx || !ctx->check_mode) return;

    const char *mode = ctx->check_mode == 2 ? "-y" : "-p";
    const char *dev = vfs_devname("/");
    char cmd[sizeof(SYS_SHELL_BIN " --fsck -p ") + VFS_MAX_DEVNAME];
    kstrcpy(cmd, SYS_SHELL_BIN " --fsck ");
    kstrcat(cmd, mode);
    kstrcat(cmd, " ");
    kstrcat(cmd, dev);
    if (ext2_check_mark(ctx, 0)) {
        NOTICE("could not clear request, continuing\n");
        return;
    }
    NOTICE("checking / (%s, %s), Ctrl+C to skip\n", dev, mode);
    ctx->check_window = 1;
    int rc = exec_run_shell(cmd, 0);
    ctx->check_window = 0;
    ext2_raw_reset();

    int kind, code;
    if (!exec_last_result(&kind, &code) && kind == EXEC_KIND_EXITED) rc = code;
    if (rc == 8)
        NOTICE("errors remain on /; after startup run: fsck -y /  and reboot\n");
    else if (rc && rc != 130)
        NOTICE("could not run /sbin/fsck.bin (rc=%d)%s\n", rc,
               ctx->raw_written ? "" : ", continuing");
    if (ctx->raw_written)
        NOTICE("/ was changed and the machine must restart\n");
    if (ctx->raw_written || rc == 8) wait_for_key();
    if (ctx->raw_written) sys_reboot();
}
