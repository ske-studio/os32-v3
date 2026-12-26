#include "../fail.h"
#include "os32_kapi_shared.h"
#include "atapi.h"
#include "atapi_body.h"
#include "boot_names.h"
#include "ide_bus.h"
#include "iso9660.h"
#include "endian_le.h"
#include "kmalloc.h"
#include "kstring.h"

enum medium_state { READY, SPINNING_UP, EMPTY, STUCK, NEEDS_START, JUST_SWAPPED };
enum { READY_POLL_LIMIT = 20, READY_POLL_INTERVAL_US = 250000 };
static enum medium_state medium = READY;
static int unit_attention, reads, polls, sense_reads, bank;
static u32 waited;
static u8 readiness_qualifier;
static u8 status, key, asc, ascq;
static u8 reply[ISO_SECTOR_SIZE];
static u16 reply_size;
#ifndef ATAPI_READ_REGRESS
static u8 heap[128 * 1024];
#endif
volatile u32 tick_count;

void kprintf(u8 attr, const char *fmt, ...) {}
void console_printf(u8 attr, const char *fmt, ...) {}
void ide_multiple_reset_bank(int controller) { __builtin_trap(); }
void atapi_fake_select(int selected) { bank = selected; }
void atapi_bus_delay(u32 us) { waited += us; }

u8 atapi_fake_in(int reg)
{
    if (bank != 1) __builtin_trap();
    switch (reg) {
    case IDE_REG_STATUS: return status;
    case IDE_REG_ERROR: return key << ATAPI_ERR_SENSE_SHIFT;
    case IDE_REG_CYL_LO: return reply_size ? (u8)reply_size : ATAPI_SIG_CYL_LO;
    case IDE_REG_CYL_HI: return reply_size ? (u8)(reply_size >> 8) : ATAPI_SIG_CYL_HI;
    default: __builtin_trap();
    }
}

void atapi_fake_out(int reg, u8 value)
{
    if (bank != 1) __builtin_trap();
    if (reg == IDE_REG_STATUS) {
        if (value != ATAPI_CMD_PACKET) __builtin_trap();
        status = IDE_ST_DRQ;
    }
}

void atapi_fake_read(void *dst, u32 words)
{
    if (words * sizeof(u16) != reply_size || status != IDE_ST_DRQ) __builtin_trap();
    kmemcpy(dst, reply, reply_size);
    reply_size = 0;
    status = 0;
}

static void media_error(u8 sense_key, u8 code, u8 qualifier)
{
    status = IDE_ST_ERR;
    key = sense_key;
    asc = code;
    ascq = qualifier;
}

void atapi_pio_send_cdb(const u8 *cdb)
{
    if (status != IDE_ST_DRQ) __builtin_trap();
    status = 0;
    kmemset(reply, 0, sizeof(reply));
    switch (cdb[0]) {
    case SCSI_CMD_REQUEST_SENSE:
        sense_reads++;
        reply[0] = 0x70;
        reply[ATAPI_SENSE_KEY_OFF] = key;
        reply[ATAPI_SENSE_ASC_OFF] = asc;
        reply[ATAPI_SENSE_ASCQ_OFF] = ascq;
        reply_size = ATAPI_SENSE_LEN;
        key = asc = ascq = 0;
        break;
    case SCSI_CMD_READ_CAPACITY:
        reply[3] = 31;
        reply[6] = ISO_SECTOR_SIZE >> 8;
        reply_size = ATAPI_CAPACITY_BYTES;
        break;
    case SCSI_CMD_TEST_UNIT_READY:
    case SCSI_CMD_READ_10:
        if (cdb[0] == SCSI_CMD_TEST_UNIT_READY) {
            polls++;
            /* A mutant that loses the upper bound eventually gets READY,
             * so the observed poll count rejects it without a host timeout. */
            if ((medium == SPINNING_UP && polls == 3) ||
                (medium == STUCK && polls == READY_POLL_LIMIT + 1))
                medium = READY;
        } else {
            reads++;
            if (cdb[ATAPI_READ10_LBA_OFF + 3] != ISO_PVD_LBA ||
                (medium != EMPTY && cdb[ATAPI_READ10_COUNT_OFF + 1] != 1))
                __builtin_trap();
        }
        if (medium == JUST_SWAPPED) {
            medium = READY;
            media_error(ATAPI_SK_NOT_READY, ATAPI_ASC_MEDIUM_NOT_PRESENT, 0);
        } else if (unit_attention) {
            unit_attention = 0;
            media_error(ATAPI_SK_UNIT_ATTENTION, 0x28, 0);
        } else if (medium == EMPTY) {
            media_error(ATAPI_SK_NOT_READY, ATAPI_ASC_MEDIUM_NOT_PRESENT, 0);
        } else if (medium == NEEDS_START) {
            media_error(ATAPI_SK_NOT_READY, ATAPI_ASC_BECOMING_READY, ATAPI_ASCQ_INIT_CMD_REQUIRED);
        } else if (medium != READY) {
            media_error(ATAPI_SK_NOT_READY, ATAPI_ASC_BECOMING_READY, readiness_qualifier);
        } else if (cdb[0] == SCSI_CMD_READ_10) {
            reply[0] = ISO_PVD_TYPE_PRIMARY;
            kmemcpy(reply + 1, ISO_PVD_MAGIC, 5);
            reply[6] = ISO_PVD_VERSION;
            le32_wr(reply + ISO_PVD_VOLUME_SIZE, 32);
            le16_wr(reply + ISO_PVD_BLOCK_SIZE, ISO_SECTOR_SIZE);
            u8 *root = reply + ISO_PVD_ROOT_REC;
            root[0] = ISO_ROOT_REC_LEN;
            le32_wr(root + ISO_DR_EXTENT, 30);
            le32_wr(root + ISO_DR_DATA_LEN, ISO_SECTOR_SIZE);
            root[ISO_DR_FLAGS] = ISO_FLAG_DIRECTORY;
            reply_size = ISO_SECTOR_SIZE;
        }
        break;
    default:
        __builtin_trap();
    }
    if (reply_size) status = IDE_ST_DRQ;
}

static void swap(enum medium_state state, int attention)
{
    medium = state;
    unit_attention = attention;
    reads = polls = sense_reads = 0;
    waited = 0;
    readiness_qualifier = ATAPI_ASCQ_BECOMING_READY;
}

int probe(void)
{
#ifdef ATAPI_READ_REGRESS
    static u8 sectors[2 * ISO_SECTOR_SIZE];
    if (atapi_init() <= 0) return 1;

    for (int attention = 0; attention <= 1; attention++) {
        swap(SPINNING_UP, attention);
        if (atapi_read_sectors(ISO_PVD_LBA, 1, sectors) != ATAPI_OK ||
            reads != 2 || polls != 3 || sense_reads != 3 ||
            waited != (u32)(3 - attention) * READY_POLL_INTERVAL_US || bank) return 8;
    }

    swap(SPINNING_UP, 0);
    readiness_qualifier = 0;
    if (atapi_read_sectors(ISO_PVD_LBA, 1, sectors) != ATAPI_OK ||
        reads != 2 || polls != 3 || sense_reads != 3 ||
        waited != 3 * READY_POLL_INTERVAL_US || bank) return 8;

    swap(JUST_SWAPPED, 1);
    if (atapi_read_sectors(ISO_PVD_LBA, 1, sectors) != ATAPI_OK ||
        reads != 2 || polls != 2 || sense_reads != 2 || waited || bank) return 11;

    swap(EMPTY, 0);
    if (atapi_read_sectors(ISO_PVD_LBA, 2, sectors) != ATAPI_ERR_NO_MEDIA ||
        reads != 1 || polls != 1 || waited || sense_reads != 2 || bank) return 10;

    swap(STUCK, 0);
    if (atapi_read_sectors(ISO_PVD_LBA, 1, sectors) != ATAPI_ERR_IO ||
        reads != 1 || polls != READY_POLL_LIMIT || sense_reads != polls ||
        waited != READY_POLL_LIMIT * READY_POLL_INTERVAL_US || bank) return 5;

    swap(NEEDS_START, 0);
    if (atapi_read_sectors(ISO_PVD_LBA, 1, sectors) != ATAPI_ERR_IO ||
        reads != 1 || polls || waited || sense_reads != 1 || bank) return 6;
#else
    AtapiModuleApi cd;
    kmalloc_init(heap, sizeof(heap));
    dev_init();
    pc98_boot_names_bind();
    if (atapi_module_init(&cd) || !cd.device || dev_register(cd.device) ||
        vfs_register_fs(&iso9660_ops)) return 1;
    if (vfs_mount("/disc", "cd0", "iso9660") || vfs_umount_checked("/disc") ||
        reads != 1 || polls || sense_reads || waited || bank) return 2;

    swap(JUST_SWAPPED, 1);
    u32 before = atapi_media_gen();
    FAIL_IF(dev_block_ioctl(cd.device, DEV_BLOCK_CD_READY, 0) ||
            atapi_media_gen() == before || reads || bank, "atapi_swap_ready");
    swap(EMPTY, 0);
    FAIL_IF(dev_block_ioctl(cd.device, DEV_BLOCK_CD_READY, 0) != OS32_ERR_NOMEDIUM ||
            reads || bank, "atapi_empty_tray");

    for (int attention = 0; attention <= 1; attention++) {
        swap(SPINNING_UP, attention);
        if (vfs_mount("/disc", "cd0", "iso9660") || vfs_umount_checked("/disc")) return 3;
    }

    swap(JUST_SWAPPED, 1);
    if (vfs_mount("/disc", "cd0", "iso9660") || vfs_umount_checked("/disc")) return 9;

    swap(EMPTY, 0);
    if (vfs_mount("/disc", "cd0", "iso9660") != VFS_ERR_IO) return 4;

    swap(READY, 0);
    if (vfs_mount("/disc", "cd0", "iso9660") || vfs_umount_checked("/disc")) return 7;
#endif
    return 0;
}
