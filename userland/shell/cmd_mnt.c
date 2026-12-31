#include "../lib/rt/decimal64.h"
#include "cmd_fs_shared.h"
#include "msg_sh.h"
#include "../lib/msg/os32_msg.h"
#include "cmd_output.h"
#include "shell.h"
#include "../../sdk/include/stat32.h"
#include "config.h"
#include <string.h>
#include <stdlib.h>

#include "usr_mount.h"
#include "sys/include/platform_hd_drive.h"

static int usr_config(char *dev, char *skip)
{
    if (g_api->bootcfg_get("USRDEV", dev, 16) < 0 ||
        g_api->bootcfg_get("USRSKIP", skip, 2) < 0) return -1;
    if (!*skip) strcpy(skip, "0");
    return 0;
}

void shell_usr_notice(void)
{
    char dev[16], skip[2];
    if (usr_config(dev, skip) || !*dev || !strcmp(dev, g_api->vfs_devname("/usr"))) return;
    if (*skip == '1') sh_msg(ATTR_YELLOW, M_USR_OFF, dev);
    else sh_msg(ATTR_YELLOW, M_USR_MISSING, dev, dev);
}

static int usr_save(const char *dev, const char *skip)
{
    int rc = g_api->bootcfg_update("USRDEV", dev, 0);
    return g_api->bootcfg_update("USRSKIP", skip, 0) || rc;
}

static void usr_hidden(void)
{
    static const char *const names[] = { SYS_USR_NAMES, 0 };
    char hidden[40] = "";
    OS32_Stat64 st;
    for (int i = 0; names[i]; i++) {
        if (os32_stat32(g_api, names[i], &st)) continue;
        if (*hidden) strcat(hidden, " ");
        strcat(hidden, names[i]);
    }
    if (*hidden) sh_msg(ATTR_YELLOW, M_USR_HIDDEN, hidden, g_api->vfs_devname("/"));
}

static int cmd_usr(const char *arg)
{
    char dev[16], skip[2];
    int rc = 0;
    if (usr_config(dev, skip)) goto config_error;
    const char *mounted = g_api->vfs_devname("/usr");
    int active = *dev && !strcmp(dev, mounted);
    if (!arg) {
        g_api->kprintf(ATTR_WHITE, "USRDEV=%s USRSKIP=%s /usr=%s\n", dev, skip, mounted);
        return 0;
    }
    int none = !strcmp(arg, "none"), off = !strcmp(arg, "off"), on = !strcmp(arg, "on");
    if (none) {
        if (active && g_api->sys_umount_checked("/usr")) {
            sh_msg(ATTR_RED, M_USR_BUSY);
            return SH_STATUS_ERROR;
        }
        if (usr_save("", "0")) goto restore;
        return 0;
    }
    if ((off || on) && !*dev) goto config_error;
    if (off) {
        if (g_api->bootcfg_update("USRSKIP", "1", 0)) goto config_error;
        if (active && g_api->sys_umount_checked("/usr"))
            sh_msg(ATTR_YELLOW, M_USR_REBOOT);
        return 0;
    }
    const char *next = on ? dev : arg;
    int rebind = !*dev && *next && !strcmp(next, mounted);
    if (!on && !*mounted) usr_hidden();
    if (!*next) goto config_error;
    if (!on && g_api->bootcfg_update("USRDEV", next, 0)) {
        char current[16];
        if (g_api->bootcfg_get("USRDEV", current, sizeof(current)) < 0 ||
            strcmp(current, dev)) goto restore;
        goto config_error;
    }
    if (g_api->bootcfg_update("USRSKIP", "0", 0)) goto restore;
    if (active && !strcmp(next, dev)) return 0;
    rc = rebind ? g_api->sys_umount_checked("/usr") : 0;
    if (!rc && rebind) usr_hidden();
    if (!rc) rc = usr_attach(next, g_api->vfs_devname, g_api->sys_umount_checked, g_api->sys_mount);
    if (!rc) return 0;
    sh_msg(ATTR_RED, M_MOUNT_FAILED, rc);
    if (on) return SH_STATUS_ERROR;
restore:
    if (usr_save(dev, skip)) {
        if (g_api->bootcfg_get("USRDEV", dev, sizeof(dev)) < 0) strcpy(dev, "?");
        if (g_api->bootcfg_get("USRSKIP", skip, sizeof(skip)) < 0) strcpy(skip, "?");
        sh_msg(ATTR_RED, M_USR_RESTORE, dev, skip);
        return SH_STATUS_ERROR;
    }
    if (rc) return SH_STATUS_ERROR;   /* The mount failure is already on screen. */
config_error:
    sh_msg(ATTR_RED, M_USR_CONFIG);
    return SH_STATUS_ERROR;
}

static int cmd_mount(int argc, char **argv)
{
    int ret;
    /* 余分な引数も断る (票 TASK_SERIAL_HOSTFS §1-v3)。黙って捨てると
     * `mount /host COM1 serialfs extra` が意図と違う形で通る。 */
    if (argc >= 2 && !strcmp(argv[1], "--usr")) {
        if (argc <= 3) return cmd_usr(argc == 3 ? argv[2] : 0);
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }
    if (argc != 4) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }
    /* SerialFS は `sfs run` のセッションの中だけで付く。単独のマウントは
     * FS の口が断るので、理由を先に言う。 */
    if (strcmp(argv[3], "serialfs") == 0) {
        sh_msg(ATTR_RED, M_MOUNT_SERIAL);
        return SH_STATUS_USAGE;
    }
    ret = g_api->sys_mount(argv[1], argv[2], argv[3]);
    const char *dev = argv[2];
    if (ret == OS32_ERR_IO && !strcmp(argv[3], "fat") && dev[0] == 'h' && dev[1] == 'd' &&
        dev[2] >= '0' && dev[2] <= '3' && hd_partition_number(dev + 3) > 0) {
        sh_msg(ATTR_RED, M_MOUNT_FAT_PART, dev[2]);
        return SH_STATUS_ERROR;
    }
    if (ret != 0) {
        sh_msg(ATTR_RED, M_MOUNT_FAILED, ret);
        return SH_STATUS_ERROR;
    }
    return 0;
}

static int cmd_umount(int argc, char **argv)
{
    if (argc < 2) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }
    if (!g_api->sys_is_mounted(argv[1])) {
        sh_msg(ATTR_RED, M_UMOUNT_MISSING, argv[1]);
        return SH_STATUS_ERROR;
    }
    int rc = g_api->sys_umount_checked(argv[1]);
    if (rc < 0) {
        sh_msg(ATTR_RED, 0, "umount: %s: %s\n", argv[1], fs_strerror(rc));
        return SH_STATUS_ERROR;
    }
    return 0;
}

static int cmd_sync(int argc, char **argv)
{
    (void)argc; (void)argv;
    int rc = g_api->vfs_sync();
    if (rc < 0) {
        sh_msg(ATTR_RED, 0, "sync: %s\n", fs_strerror(rc));
        return SH_STATUS_ERROR;
    }
    return 0;
}

static int cmd_exec(int argc, char **argv)
{
    char cmdline[EXEC_CMDLINE_MAX];
    int i, pos;
    /* 票 §2-3: 以前は **戻り値で印字を分けて** いたので、子の `exit(-3)` が
     * 「file not found」になっていた。種別で分岐する。 */
    int kind = EXEC_KIND_NONE;
    int code = 0;

    if (argc < 2) {
        shell_print_help(argv[0]);
        return SH_STATUS_USAGE;
    }

    /* T3: 溢れた引数を落として起動すると、意図と違う引数でプログラムが走る。
     * 結合する前に長さを数えて断る (区切りの空白も数に入れる)。`exec` は
     * クォートを付け直さないので、数えるのは本体と空白だけ。 */
    {
        int need = 0;
        for (i = 1; i < argc; i++) {
            const char *s = argv[i];
            if (i > 1) need++;                 /* 区切りの空白 */
            while (*s++) need++;
        }
        if (need > EXEC_CMDLINE_MAX - 1) {
            sh_refuse(os32_msg(M_EXEC_COMMAND_LINE), EXEC_CMDLINE_MAX - 1);
            return SH_STATUS_USAGE;
        }
    }

    /* argv[1]以降を結合してcmdline全体を構築 */
    pos = 0;
    for (i = 1; i < argc; i++) {
        const char *s = argv[i];
        if (i > 1 && pos < (int)sizeof(cmdline) - 1) cmdline[pos++] = ' ';
        while (*s && pos < (int)sizeof(cmdline) - 1) {
            cmdline[pos++] = *s++;
        }
    }
    cmdline[pos] = '\0';

    (void)sh_exec_result(cmdline, &kind, &code);
    /* 断った (パイプ / リダイレクト / 長さ) 場合は印が立っていて、種別は
     * NONE のまま — もう赤字は出ているので何も言い足さない。 */
    if (kind == EXEC_KIND_NONE) return SH_STATUS_USAGE;

    switch (kind) {
    case EXEC_KIND_EXITED:
        sh_msg(ATTR_GREEN, M_EXEC_EXIT, code);
        break;
    case EXEC_KIND_FAULT:
        sh_msg(ATTR_RED, M_EXEC_CRASH);
        break;
    case EXEC_KIND_ABORTED:
        sh_msg(ATTR_RED, M_EXEC_ABORT);
        break;
    case EXEC_KIND_NOT_FOUND:
        sh_msg(ATTR_RED, M_EXEC_MISSING);
        break;
    case EXEC_KIND_INVALID:
        sh_msg(ATTR_RED, M_EXEC_INVALID);
        break;
    default:
        sh_msg(ATTR_RED, M_EXEC_ERROR);
        break;
    }
    return sh_status_from_kind(kind, code);
}

/* ======================================================================== */
/*  losetup — ループバックデバイス管理 (Linux losetup 準拠)                 */
/*                                                                          */
/*  losetup <path> <slot>    イメージをアタッチ (フォーマット自動判別)       */
/*  losetup -d <slot>        デタッチ                                       */
/*  losetup -l [slot]        ステータス表示                                 */
/* ======================================================================== */
static int cmd_losetup(int argc, char **argv)
{
    int slot, ret, in_use, bps;
    u32 total;

    if (argc < 2) {
        /* 引数なし: 全スロット表示 */
        for (slot = 0; slot < 4; slot++) {
            in_use = g_api->loop_status(slot, &total, &bps);
            if (in_use) {
                g_api->kprintf(ATTR_GREEN, "lo%d: total_lba=%u bps=%d\n",
                               slot, total, bps);
            } else {
                g_api->kprintf(ATTR_WHITE, "lo%d: (empty)\n", slot);
            }
        }
        return 0;
    }

    /* -d: デタッチ */
    if (argv[1][0] == '-' && argv[1][1] == 'd') {
        if (argc < 3) {
            g_api->kprintf(ATTR_WHITE, "Usage: losetup -d <slot(0-3)>\n");
            return SH_STATUS_USAGE;
        }
        slot = atoi(argv[2]);
        g_api->loop_detach(slot);
        if (g_api->loop_status(slot, &total, &bps)) {
            sh_msg(ATTR_RED, M_LOOP_BUSY, slot);
            return SH_STATUS_ERROR;
        }
        sh_msg(ATTR_GREEN, M_LOOP_DETACH, slot);
        return 0;
    }

    /* -l: ステータス表示 */
    if (argv[1][0] == '-' && argv[1][1] == 'l') {
        if (argc >= 3) {
            slot   = atoi(argv[2]);
            in_use = g_api->loop_status(slot, &total, &bps);
            if (in_use) {
                g_api->kprintf(ATTR_GREEN, "lo%d: total_lba=%u bps=%d\n",
                               slot, total, bps);
            } else {
                g_api->kprintf(ATTR_WHITE, "lo%d: (empty)\n", slot);
            }
        } else {
            for (slot = 0; slot < 4; slot++) {
                in_use = g_api->loop_status(slot, &total, &bps);
                if (in_use) {
                    g_api->kprintf(ATTR_GREEN, "lo%d: total_lba=%u bps=%d\n",
                                   slot, total, bps);
                } else {
                    g_api->kprintf(ATTR_WHITE, "lo%d: (empty)\n", slot);
                }
            }
        }
        return 0;
    }

    /* アタッチ: losetup <path> <slot> */
    if (argc < 3) {
        g_api->kprintf(ATTR_WHITE,
            "Usage: losetup <image_path> <slot(0-3)>\n"
            "       losetup -d <slot>          detach\n"
            "       losetup -l [slot]          status\n");
        return SH_STATUS_USAGE;
    }
    slot = atoi(argv[2]);
    ret  = g_api->loop_attach(argv[1], slot);
    if (ret == -2) {
        char *cd[] = {"cdplay", "-a", argv[1], argv[2]};
        int kind, code;
        (void)try_exec("/bin/cdplay.bin", 4, cd, &kind, &code);
        if (kind == EXEC_KIND_EXITED) ret = -code;
    }
    switch (ret) {
    case 0:
        sh_msg(ATTR_GREEN, M_LOOP_ATTACH, slot, argv[1]);
        break;
    case -1:
        sh_msg(ATTR_RED, M_LOOP_INVALID);
        return SH_STATUS_ERROR;
    case -2:
        sh_msg(ATTR_RED, M_LOOP_FORMAT);
        return SH_STATUS_ERROR;
    case -3:
        sh_msg(ATTR_RED, M_LOOP_USED, slot);
        return SH_STATUS_ERROR;
    case -4:
        sh_msg(ATTR_RED, M_LOOP_IO);
        return SH_STATUS_ERROR;
    case -5:
        sh_msg(ATTR_RED, M_LOOP_EXTRACT);
        return SH_STATUS_ERROR;
    default:
        sh_msg(ATTR_RED, M_LOOP_ERROR, ret);
        return SH_STATUS_ERROR;
    }
    return 0;
}

/* ======================================================================== */
/*  dd — ブロックデバイスのセクタ読み出し                                  */
/*  使い方: dd <devname> lba=<N> count=<M> [file=<vfs_path>] [noerr]       */
/*           noerr: 読み取りエラーをゼロ埋めしてスキップ                    */
/* ======================================================================== */
static int dd_sector_size(const char *name, u32 *bps)
{
    int n = g_api->dev_count();
    for (int i = 0; i < n; i++) {
        OS32_DevInfo info;
        if (!g_api->dev_info(i, &info, sizeof(info)) && !strcmp(info.name, name)) {
            *bps = info.sect_size;
            return 0;
        }
    }
    return OS32_ERR_NOTFOUND;
}

/* 媒体が替わった・無くなった後は、長さが違い得るので noerr でも続けない。 */
static int dd_media_changed(int rc)
{
    return rc == OS32_ERR_STALE || rc == OS32_ERR_NOTFOUND;
}

#define DD_BUFFER_SIZE (64 * 1024)

/* 正常に読めた先頭のセクタ数を返す。媒体交換後は長さが違い得るので再読しない。 */
static int dd_read_chunk(const char *name, u32 lba, int n, u32 bps, u8 *buf,
                   int noerr, int *err_count)
{
    int rc = g_api->dev_blk_read(name, lba, n, buf);
    if (!rc) return n;
    if (dd_media_changed(rc)) return 0;

    for (int j = 0; j < n; j++) {
        u8 *sector = buf + j * bps;
        if (n > 1) rc = g_api->dev_blk_read(name, lba + j, 1, sector);
        if (!rc) continue;
        if (!noerr || dd_media_changed(rc)) return j;
        memset(sector, 0, bps);
        (*err_count)++;
    }
    return n;
}

static int dd_dump(const u8 *buf, u32 len, u32 base)
{
    static const char hex[] = "0123456789ABCDEF";
    for (u32 off = 0; off < len; off += 16) {
        if (exec_cmd_interrupted()) return -1;
        char field[16 * 3 + 1], text[16 + 1];
        u32 n = len - off;
        if (n > 16) n = 16;
        memset(field, ' ', sizeof(field) - 1);
        for (u32 k = 0; k < n; k++) {
            u8 c = buf[off + k];
            field[3 * k] = hex[c >> 4];
            field[3 * k + 1] = hex[c & 15];
            text[k] = (c >= 0x20 && c < 0x7F) ? (char)c : '.';
        }
        field[sizeof(field) - 1] = '\0';
        text[n] = '\0';
        g_api->kprintf(ATTR_WHITE, "%05X: %s", base + off, field);
        g_api->kprintf(ATTR_CYAN, " %s", text);
        g_api->kprintf(ATTR_WHITE, "\n");
    }
    return 0;
}

static int cmd_dd(int argc, char **argv)
{
    const char *dev_name;
    int lba, count, i;
    char *out_path;
    void *buf;
    u32  bps;
    int  dummy_bps;
    u32  dummy_total;
    int  noerr, err_count;

    /* I3 (non-blocker): 下の「lba+count が総数を超えるか」の判定で読むので
     * ループ経路以外でも必ず初期化しておく (以前は未初期化のスタック値)。 */
    dummy_total = 0;
    dummy_bps = 0;

    if (argc < 4) {
        g_api->kprintf(ATTR_WHITE,
            "Usage: dd <dev> lba=<N> count=<M> [file=<path>] [noerr]\n"
            "  noerr: skip read errors (zero-fill)\n");
        return SH_STATUS_USAGE;
    }

    dev_name  = argv[1];
    lba       = 0;
    count     = 1;
    out_path  = (char *)0;
    noerr     = 0;
    err_count = 0;

    for (i = 2; i < argc; i++) {
        if (strncmp(argv[i], "lba=", 4) == 0) {
            lba = atoi(argv[i] + 4);
        } else if (strncmp(argv[i], "count=", 6) == 0) {
            count = atoi(argv[i] + 6);
        } else if (strncmp(argv[i], "file=", 5) == 0) {
            out_path = argv[i] + 5;
        } else if (strcmp(argv[i], "noerr") == 0) {
            noerr = 1;
        }
    }

    /* デバイスの bps 取得 */
    {
        int slot = -1;
        if (dev_name[0] == 'l' && dev_name[1] == 'o' &&
            dev_name[2] >= '0' && dev_name[2] <= '3' && dev_name[3] == '\0') {
            slot = dev_name[2] - '0';
        }
        if (slot >= 0) {
            if (!g_api->loop_status(slot, &dummy_total, &dummy_bps)) {
                sh_msg(ATTR_RED, M_DD_DETACHED, slot);
                return SH_STATUS_ERROR;
            }
            bps = (u32)dummy_bps;
        } else {
            int rc = dd_sector_size(dev_name, &bps);
            /* ud は umount 後に媒体を替えても前の長さが残るので、毎回確かめる。 */
            if (!rc && (!bps || !strncmp(dev_name, "ud", 2))) {
                /* 媒体確認でセクタ長が変わると STALE が返る。 */
                rc = g_api->dev_blk_read(dev_name, 0, 0, NULL);
                if (rc == OS32_ERR_STALE)
                    rc = g_api->dev_blk_read(dev_name, 0, 0, NULL);
                if (!rc) rc = dd_sector_size(dev_name, &bps);
            }
            if (rc) {
                sh_msg(ATTR_RED, 0, "dd: %s: %s\n", dev_name, fs_strerror(rc));
                return SH_STATUS_ERROR;
            }
        }
    }
    if (!bps) {
        sh_msg(ATTR_RED, M_DD_USB, dev_name);
        return SH_STATUS_ERROR;
    }

    if (count <= 0) {
        sh_msg(ATTR_RED, M_DD_COUNT);
        return SH_STATUS_USAGE;
    }
    if (dummy_total > 0 && (u32)(lba + count) > dummy_total) {
        sh_msg(ATTR_RED, M_DD_LIMIT, (unsigned)dummy_total);
        return SH_STATUS_USAGE;
    }

    int chunk = DD_BUFFER_SIZE / bps;
    if (!chunk) chunk = 1;
    if (chunk > count) chunk = count;
    u32 capacity = chunk * bps;
    /* 媒体の交換を検出するまで、最大のセクタ 1 個分は確保する。 */
    buf = g_api->mem_alloc(capacity > SYS_CDROM_SECTOR_SIZE ? capacity : SYS_CDROM_SECTOR_SIZE);
    if (!buf) {
        sh_msg(ATTR_RED, M_DD_ALLOC);
        return SH_STATUS_ERROR;
    }

    unsigned long long total_bytes = 0;
    char digits[21];
    int fd = -1;
    int status = 0;
    if (out_path) {
        fd = g_api->sys_open(out_path, KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC | KAPI_O_LARGEFILE);
        if (fd < 0) {
            sh_msg(ATTR_RED, M_DD_CREATE, out_path, fd);
            g_api->mem_free(buf);
            return SH_STATUS_ERROR;
        }
    }

    for (i = 0; i < count;) {
        if (exec_cmd_interrupted()) {
            status = SH_STATUS_ABORTED;
            break;
        }
        int want = count - i;
        if (want > chunk) want = chunk;
        int n = dd_read_chunk(dev_name, (u32)(lba + i), want, bps, buf, noerr, &err_count);
        u32 bytes = n * bps;
        if (n && out_path) {
            int w = g_api->sys_write(fd, buf, bytes);
            if (w < 0 || (u32)w != bytes) {
                int whole = w > 0 ? (u32)w / bps : 0;
                sh_msg(ATTR_RED, M_DD_WRITE, lba + i + whole,
                       os32_decimal64(digits, total_bytes + whole * bps));
                status = SH_STATUS_ERROR;
                break;
            }
        } else if (n && dd_dump(buf, bytes, (u32)total_bytes)) {
            status = SH_STATUS_ABORTED;
            break;
        }
        total_bytes += bytes;
        i += n;
        if (n != want) {
            sh_msg(ATTR_RED, M_DD_READ, lba + i);
            status = SH_STATUS_ERROR;
            break;
        }
    }
    if (out_path) g_api->sys_close(fd);
    g_api->mem_free(buf);
    if (status) return status;

    if (out_path) {
        if (err_count > 0)
            sh_msg(ATTR_YELLOW, M_DD_SKIPPED, os32_decimal64(digits, total_bytes), out_path, err_count);
        else
            sh_msg(ATTR_GREEN, M_DD_WROTE, os32_decimal64(digits, total_bytes), out_path);
    } else {
        u32 global_off = (u32)total_bytes;
        if (err_count > 0)
            sh_msg(ATTR_YELLOW, M_DD_ERRORS,
                   (unsigned)global_off, dev_name, lba, count, err_count);
        else
            sh_msg(ATTR_GREEN, M_DD_BYTES, (unsigned)global_off, dev_name, lba, count);
    }

    return 0;
}


static const ShellCmd mnt_cmds[] = {
    { "mount",     cmd_mount,     "PREFIX DEV FS | --usr [DEV|off|on|none]", M_HELP_MOUNT },
    { "umount",    cmd_umount,    "PREFIX",                           M_HELP_UMOUNT },
    { "sync",      cmd_sync,      "",                                 M_HELP_SYNC },
    { "exec",      cmd_exec,      "FILE.BIN",                         M_HELP_EXEC },
    { "losetup",   cmd_losetup,   "<path> <slot> | -d <slot> | -l",   M_HELP_LOSETUP },
    { "dd",        cmd_dd,        "<dev> lba=N count=M [file=PATH]",  M_HELP_DD },
    { (const char *)0, 0, 0, 0, 0 }
};
void shell_cmd_mnt_init(void) { shell_register_cmds(mnt_cmds); }
