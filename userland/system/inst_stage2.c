#include "msg_inst.h"
#include "msg/os32_msg.h"
#include "sys/include/platform_install_boot.h"
#include "platform_hsync.h"
#include "sdk/include/stat32.h"
#include "lib/crc32_core.inc"

static int target_streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

#define STAGE2_HOST   "/host"
#define STAGE2_BACKUP STAGE2_HOST "/stage2.bin"
#define STAGE2_RECORD STAGE2_HOST "/stage2.id"

typedef struct {
    u32 drive, sectors, crc;
    char serial[IDE_SERIAL_LEN];
} Stage2Record;

enum transfer { CURRENT, SAVE, IMAGE, BACKUP, WRITE_IMAGE, RESTORE };

static int stream(KernelAPI *api, const Stage2Ops *ops, const Stage2Area *area,
                  enum transfer mode, u32 *result)
{
    static u8 buf[STAGE2_CHUNK];
    int fd = -1, rc = -1;
    u32 crc = CRC32_INIT;
    if (mode == SAVE || mode == BACKUP || mode == RESTORE) {
        fd = api->sys_open(STAGE2_BACKUP, mode == SAVE ? KAPI_O_WRONLY | KAPI_O_CREAT : KAPI_O_RDONLY);
        if (fd < 0) return -1;
    }
    for (u32 off = 0; off < area->bytes; off += STAGE2_CHUNK) {
        u32 n = area->bytes - off;
        if (n > STAGE2_CHUNK) n = STAGE2_CHUNK;
        if (mode == CURRENT || mode == SAVE) {
            if (ops->disk(api, area, off, buf, n, 0)) goto done;
        } else if (mode == BACKUP || mode == RESTORE) {
            if (api->sys_read(fd, buf, n) != (int)n) goto done;
        } else if (ops->next(api, area, off, buf, n)) goto done;
        crc = crc32_core_update(crc, buf, n);
        if (mode == SAVE && api->sys_write(fd, buf, n) != (int)n) goto done;
        if ((mode == WRITE_IMAGE || mode == RESTORE) &&
            ops->disk(api, area, off, buf, n, 1)) goto done;
    }
    *result = crc32_core_final(crc);
    rc = 0;
done:
    if (fd >= 0) api->sys_close(fd);
    return rc;
}

static int exact(KernelAPI *api, const char *path, u32 size)
{
    OS32_Stat64 st;
    return !os32_stat32(api, path, &st) && (st.st_mode & OS_S_IFMT) == OS_S_IFREG &&
           st.st_size_lo == size;
}

static int stage2_backup(KernelAPI *api, const Stage2Ops *ops, const Stage2Area *area,
                         int restore, u32 current, u32 *next)
{
    const IdeInfo *info = &area->info;
    Stage2Record id = {.drive = area->drive, .sectors = info->total_sectors}, saved;
    u32 crc;
    for (int i = 0; i < IDE_SERIAL_LEN; i++) id.serial[i] = info->serial[i];
    const char *dev = api->vfs_devname(STAGE2_HOST);
    if (!dev || (!target_streq(dev, "hostdrv") && !target_streq(dev, "COM1") &&
                 !target_streq(dev, "LAN")))
        return -1;
    if (!restore) {
        OS32_Stat64 st;
        /* 途中で止まった回の控えも上書きしない。 */
        if (os32_stat32(api, STAGE2_BACKUP, &st) != OS32_ERR_NOTFOUND ||
            os32_stat32(api, STAGE2_RECORD, &st) != OS32_ERR_NOTFOUND)
            return -1;
        if (stream(api, ops, area, SAVE, &id.crc) || id.crc != current) return -1;
        int fd = api->sys_open(STAGE2_RECORD, KAPI_O_WRONLY | KAPI_O_CREAT);
        if (fd < 0) return -1;
        int n = api->sys_write(fd, &id, sizeof(id));
        api->sys_close(fd);
        if (n != sizeof(id)) return -1;
    }
    if (!exact(api, STAGE2_BACKUP, area->bytes) || !exact(api, STAGE2_RECORD, sizeof(id)) ||
        stream(api, ops, area, BACKUP, &crc) || (!restore && crc != current)) return -1;
    int fd = api->sys_open(STAGE2_RECORD, KAPI_O_RDONLY);
    if (fd < 0) return -1;
    int n = api->sys_read(fd, &saved, sizeof(saved));
    api->sys_close(fd);
    if (n != sizeof(saved)) return -1;
    if (restore) id.crc = *next = crc;
    for (unsigned i = 0; i < sizeof(id); i++)
        if (((u8 *)&saved)[i] != ((u8 *)&id)[i]) return -1;
    api->kprintf(ATTR_WHITE, STAGE2_BACKUP " + " STAGE2_RECORD " verified, old CRC32=%08x\n", id.crc);
    return 0;
}

/* 表示と同じ 8 桁の 16 進数だけを承認として受ける。 */
static int stage2_confirm(const char *text, u32 crc)
{
    for (int i = 0; i < 8; i++) {
        char c = text[i];
        if (c >= 'A' && c <= 'F') c += 'a' - 'A';
        if (c != "0123456789abcdef"[(crc >> (28 - i * 4)) & 15]) return 0;
    }
    return !text[8];
}

/* %u の表示と同じ桁だけを比較し、入力の数値変換での桁あふれを避ける。 */
static int stage2_sectors(const char *text, u32 sectors)
{
    char digits[10];
    int n = 0;
    do {
        digits[n++] = '0' + sectors % 10;
        sectors /= 10;
    } while (sectors);
    while (n)
        if (*text++ != digits[--n]) return 0;
    return !*text;
}

int inst_stage2(KernelAPI *api, const Stage2Ops *ops, int drive, int restore,
                const char *image, const Stage2Confirm *confirm)
{
    Stage2Area area = {.drive = drive};
    int hdd = image || confirm, rc = 1;
    u32 current = 0, next = 0, check;
    const char *name = hdprep_device_name(drive);
    const char *dev = api->vfs_devname("/");
    const char *media = PLATFORM_HSYNC_RESCUE;

    if (!dev || !target_streq(dev, hdd ? name : ops->rescue_root) ||
        ops->target(api, drive, hdd, &area)) {
        if (hdd) api->kprintf(ATTR_RED, os32_msg(M_INST_FOREGROUND), name);
        else inst_print(api->kprintf, ATTR_RED, M_INST_RESCUE, media, name);
        goto refused;
    }
    const IdeInfo *info = &area.info;
    api->kprintf(ATTR_WHITE, "%s LBA %s: %s serial=%s sectors=%u\n",
                 name, area.range, info->model, info->serial, info->total_sectors);
    if ((hdd || !restore) && stream(api, ops, &area, CURRENT, &current)) {
        api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_READ_STAGE));
        goto refused;
    }
    if (hdd) api->kprintf(ATTR_WHITE, "Current CRC32=%08x\n", current);
    if (!restore) {
        if (ops->open(api, &area, image ? image : ops->rescue_source) ||
            stream(api, ops, &area, IMAGE, &next)) {
            if (!hdd) {
                api->kprintf(ATTR_RED, os32_msg(M_INST_INVALID_LOADER), ops->rescue_source);
                goto done;
            }
            api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_IMAGE));
            goto refused;
        }
        if (hdd) api->kprintf(ATTR_WHITE, "New CRC32=%08x\n", next);
    }
    if (hdd) {
        if (!confirm) {
            api->kprintf(ATTR_WHITE, "%s", os32_msg(M_INST_PREVIEW));
            rc = 0;
            goto done;
        }
        if (!stage2_confirm(confirm->current, current) ||
            (image && !stage2_confirm(confirm->next, next)) ||
            !target_streq(confirm->serial, info->serial) ||
            !stage2_sectors(confirm->sectors, info->total_sectors)) {
            api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_IDENTITY));
            goto refused;
        }
    }
    if (stage2_backup(api, ops, &area, restore, current, &next)) {
        api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_BACKUP));
        goto refused;
    }
    if (!hdd) {
        if (!restore) inst_print(api->kprintf, ATTR_WHITE, M_INST_UNDO, next, name);
        inst_print(api->kprintf, ATTR_YELLOW, M_INST_STAGE_PROMPT,
                     restore ? os32_msg(M_INST_RESTORE) : os32_msg(M_INST_UPDATE), name, area.range);
        int key = inst_hdd_getkey(api);
        if (key != 'y' && key != 'Y') {
            api->kprintf(ATTR_WHITE, "%s", os32_msg(M_INST_CANCEL));
            goto done;
        }
    }
    if (stream(api, ops, &area, restore ? RESTORE : WRITE_IMAGE, &check) || check != next)
        goto failed;
    int flush = api->ide_flush(drive);
    if (flush == IDE_OK)
        api->kprintf(ATTR_WHITE, "%s", "flush ok\n");
    else if (flush != IDE_ERR_NO_FLUSH) {
        api->kprintf(ATTR_RED, "%s", flush == IDE_ERR_IDENTIFY ?
                     os32_msg(M_INST_ATA_ID) : os32_msg(M_INST_ATA_FLUSH));
        goto failed;
    }
    if (stream(api, ops, &area, CURRENT, &check) || check != next)
        goto failed;
    if (flush == IDE_ERR_NO_FLUSH)
        api->kprintf(ATTR_YELLOW, "%s",
                     "このドライブは FLUSH CACHE に対応しない。読み戻しで照合済み\n");
    if (hdd)
        api->kprintf(ATTR_GREEN, "Stage 2 verified, old CRC32=%08x new CRC32=%08x\n",
                     current, check);
    else
        api->kprintf(ATTR_GREEN, "Stage 2 verified, CRC32=%08x\n", check);
    rc = 0;
    goto done;
refused:
    api->kprintf(ATTR_RED, "%s", hdd ? os32_msg(M_INST_KEEP_BACKUP)
                                     : os32_msg(M_INST_NO_WRITE));
    goto done;
failed:
    if (hdd) inst_print(api->kprintf, ATTR_RED, M_INST_RECHECK, name, media);
    else inst_print(api->kprintf, ATTR_RED, M_INST_KEEP_FD, media, name);
done:
    ops->close(api);
    return rc;
}
