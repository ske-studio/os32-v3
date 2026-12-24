/* ======================================================================== */
/*  CMD_HDPREP.C — hdprep [DRIVE] [MB]                                    */
/*  票 docs/archive/realhw_v21/TASK_HDD_INSTALL.md 段 1-7 / §1-v3 N4・N6・R3-1。   */
/*  選択した HDD に ext2 領域を作り、/hd0 で書込みと読戻しを検証する。      */
/* ======================================================================== */

#include "shell.h"
#include "msg_sh.h"
#include "../lib/msg/os32_msg.h"
#include "sys/include/platform_hd_drive.h"
#include "cmd_output.h"
#include "sys/include/platform_install_boot.h"

#define SH_YES_ANSWER_MAX    8
#define HDPREP_CHECK_FILE    "/hd0/.hdprep"
#define HDPREP_CHECK_BYTES   1024
#define HDPREP_MOUNT_POINT   "/hd0"

static u8 hp_file[HDPREP_CHECK_BYTES];
static u8 hp_fback[HDPREP_CHECK_BYTES];

static int hp_memeq(const u8 *a, const u8 *b, int n)
{
    int i;
    for (i = 0; i < n; i++) if (a[i] != b[i]) return 0;
    return 1;
}

static int hp_streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* `yes` の入力。Enter までの 1 行を読み、"yes" ちょうどなら 1。 */
int sh_ask_yes(unsigned long id, const char *prompt, const char *target)
{
    char ans[SH_YES_ANSWER_MAX];
    int len = 0, key, over = 0;

    sh_msg(ATTR_YELLOW, id, prompt, target);
    for (;;) {
        if (exec_cmd_interrupted()) return 0;
        key = g_api->kbd_getchar() & 0xFF;
        if (key == 0x0D || key == '\n') break;
        if (key == 0x08) {
            if (len > 0) {
                len--;
#ifdef SHELL_AS_APP
                sh_erase_cells(ans[len]);
#else
                g_api->shell_putchar(0x08, ATTR_WHITE);
#endif
            }
            continue;
        }
        if (key < 0x20 || key >= 0x7F) continue;
        if (len >= SH_YES_ANSWER_MAX - 1) { over = 1; continue; }
        ans[len++] = (char)key;
        g_api->shell_putchar((char)key, ATTR_WHITE);
    }
    ans[len] = '\0';
    g_api->shell_putchar('\n', ATTR_WHITE);
    return (!over && hp_streq(ans, "yes")) ? 1 : 0;
}

static int hp_ask_yes(int drive)
{
    return sh_ask_yes(M_HD_CONFIRM, hdprep_device_name(drive));
}

/* インストーラと共用する hdprep_reason は英語のままにする。 */
static const char *hp_reason(int code)
{
    switch (code) {
    case HDPREP_E_NO_HDD: return os32_msg(M_HD_NONE);
    case HDPREP_E_AMBIGUOUS: return os32_msg(M_HD_MULTIPLE);
    case HDPREP_E_UNSUPPORTED: return os32_msg(M_HD_UNSUPPORTED);
    case HDPREP_E_DENIED: return os32_msg(M_HD_DENIED);
    case HDPREP_E_BUSY:
    case HDPREP_E_ROOT:
    case HDPREP_E_STILL_MOUNTED: return os32_msg(M_HD_BUSY);
    case HDPREP_E_INVAL:
    case HDPREP_E_CYL:    return os32_msg(M_FORMAT_PARTITION);
    case HDPREP_E_IO:     return os32_msg(M_HD_IO);
    case HDPREP_E_NO_ATA:
    case HDPREP_E_NO_BIOS: return os32_msg(M_HD_GEOMETRY);
    case HDPREP_E_SECLEN: return os32_msg(M_HD_SECTOR);
    case HDPREP_E_ADDR:   return os32_msg(M_HD_ADDRESS);
    case HDPREP_E_PT_USED:
    case HDPREP_E_MBR_SIG: return os32_msg(M_HD_LAYOUT);
    case HDPREP_E_SIZE:   return os32_msg(M_HD_SIZE);
    case HDPREP_E_TOO_SMALL: return os32_msg(M_FORMAT_SPACE);
    case HDPREP_E_NO_TOTAL: return os32_msg(M_HD_CAPACITY);
    case HDPREP_E_ARG:    return os32_msg(M_HD_ARG);
    default: return hdprep_reason(code);
    }
}

static int hp_refuse(int code)
{
    sh_msg(ATTR_RED, M_HD_REFUSED, hp_reason(code));
    return SH_STATUS_ERROR;
}

static int hp_incomplete(int drive, const char *stage)
{
#ifdef PLATFORM_HDPREP_FINISH
    PLATFORM_HDPREP_FINISH(g_api, 0);
#endif
    sh_msg(ATTR_RED, M_HD_INCOMPLETE, drive, stage);
    return SH_STATUS_ERROR;
}

/* 通常のマウントで書いて読み戻して消す (R3-1 の確認) */
static int hp_verify_mount(const char *device)
{
    int fd, n, i, rc;

    rc = g_api->sys_mount(HDPREP_MOUNT_POINT, device, "ext2");
    if (rc != 0) return -1;

    for (i = 0; i < HDPREP_CHECK_BYTES; i++) hp_file[i] = (u8)(i * 7 + 1);
    fd = g_api->sys_open(HDPREP_CHECK_FILE, KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC);
    if (fd < 0) return -1;
    n = g_api->sys_write(fd, hp_file, HDPREP_CHECK_BYTES);
    g_api->sys_close(fd);   /* void — ext2 は write-through なので書いた時点で媒体へ */
    if (n != HDPREP_CHECK_BYTES) {
        return -1;
    }
    fd = g_api->sys_open(HDPREP_CHECK_FILE, KAPI_O_RDONLY);
    if (fd < 0) return -1;
    n = g_api->sys_read(fd, hp_fback, HDPREP_CHECK_BYTES);
    g_api->sys_close(fd);
    if (n != HDPREP_CHECK_BYTES || !hp_memeq(hp_file, hp_fback, HDPREP_CHECK_BYTES)) {
        return -1;
    }
    rc = g_api->sys_unlink(HDPREP_CHECK_FILE);
    if (rc < 0) return -1;
    return 0;
}

static int cmd_hdprep(int argc, char **argv)
{
    HdprepGeom g;
    HdprepPlan p;
    unsigned long mb;
    int rc, mounts, requested, drive;

    rc = hdprep_parse_args(argc - 1, (const char *const *)(argv + 1), &requested, &mb);
    if (rc) {
        g_api->kprintf(ATTR_RED, "%s", "usage: hdprep [DRIVE] [MB]\n");
        return SH_STATUS_USAGE;
    }
    if (requested >= 4) {
        HdDriveTarget target;
        platform_hd_drive_lookup(requested, &target);
        return hp_refuse(HDPREP_E_UNSUPPORTED);
    }
    rc = platform_hdprep_select(g_api, requested, &drive);
    if (rc) return hp_refuse(rc);
    if (g_api->ide_write_sectors(drive, 0, 0, NULL))
        return hp_refuse(HDPREP_E_DENIED);

    const char *device = hdprep_device_name(drive);
    const char *rootdev = g_api->vfs_devname("/");
    if (rootdev && hp_streq(rootdev, device)) return hp_refuse(HDPREP_E_ROOT);

    mounts = g_api->dev_mount_count(drive);
    if (mounts < 0) return hp_refuse(HDPREP_E_IO);
    const char *mdev = g_api->vfs_devname(HDPREP_MOUNT_POINT);
    if (mdev && *mdev && !hp_streq(mdev, device)) return hp_refuse(HDPREP_E_BUSY);
    if (mounts > 1 || (mounts == 1 && (!mdev || !*mdev)))
        return hp_refuse(HDPREP_E_BUSY);

    /* ---- 計画と表示 ---- */
    rc = platform_hdprep_check(g_api, drive, &g);
    if (rc) return hp_refuse(rc);
    rc = hdprep_plan(&g, mb, &p);
    if (rc != HDPREP_OK) return hp_refuse(rc);
    platform_hdprep_describe(g_api, &p);
    if (mounts == 1)
        sh_msg(ATTR_YELLOW, M_HD_UNMOUNT, device);

    if (!hp_ask_yes(drive)) {
        sh_msg(ATTR_YELLOW, M_HD_CANCEL);
        return SH_STATUS_USAGE;
    }

    /* ---- 4. アンマウント (書く前の最後の検査) ---- */
    if (mounts == 1) {
        int urc = g_api->sys_umount_checked(HDPREP_MOUNT_POINT);
        if (urc < 0) return hp_refuse(urc == OS32_ERR_BUSY ? HDPREP_E_BUSY : HDPREP_E_IO);
        if (g_api->dev_mount_count(drive) != 0) {
            return hp_refuse(HDPREP_E_STILL_MOUNTED);
        }
    }

    rc = platform_hdprep_probe(g_api, &p);
    if (rc == HDPREP_E_PROBE) return hp_incomplete(drive, "probe");
    if (rc) return hp_refuse(rc);

    /* ---- 6. ext2 (区画表を読まずに範囲だけ) ---- */
    sh_msg(ATTR_CYAN, M_HD_FORMAT);
    rc = g_api->ext2_format_at(p.drive, p.start, p.len);
    if (rc) return hp_incomplete(drive, "format");

    if (platform_hdprep_partition(g_api, &p) != 0) return hp_incomplete(drive, "partition");

    /* ---- 8. 通常のマウントで確認 ---- */
    if (hp_verify_mount(hdprep_device_name(p.drive)) != 0) return hp_incomplete(drive, "verify");

#ifdef PLATFORM_HDPREP_FINISH
    if (PLATFORM_HDPREP_FINISH(g_api, 1)) return hp_incomplete(drive, "finish");
#endif
    sh_msg(ATTR_GREEN, M_HD_VERIFY,
                   drive, p.start, p.len);
    return SH_STATUS_OK;
}

static const ShellCmd hdprep_cmds[] = {
    { "hdprep", cmd_hdprep, "[DRIVE] [MB]",
      M_HELP_HDPREP },
    { (const char *)0, 0, 0, 0, 0 }
};

void shell_cmd_hdprep_init(void)
{
    if (PLATFORM_HAS_INSTALL_TARGET) shell_register_cmds(hdprep_cmds);
}
