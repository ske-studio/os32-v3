#include "dev.h"
#include "os32_kapi_shared.h"
#include "ide.h"
#include "ide_addr.h"
#include "ide_bus.h"
#include "platform_device.h"
#include "sys/kern/init/boot_disk.h"
#include "sys/platform/pc98/boot_disk.h"
#include "bootinfo_native.h"

static unsigned selected, mask, word, commands, last_unit;
static int fault, identify_fault;
static u8 reg_value[8], status, command;
static u16 words[IDE_IDENTIFY_WORDS];
static const struct boot_disk_ops *boot_ops;
static u8 sector[512];

void bootinfo_disk_register(const struct boot_disk_ops *ops) { boot_ops = ops; }
void kprintf(u8 attr, const char *fmt, ...) {}
u32 tick_clock_ms(void) { static u32 ms; return ++ms; }
void disk_select(int bank) { selected = bank * 2; }
u8 disk_status(void) { return status; }
void disk_register(int reg, u8 value)
{
    reg_value[reg] = value;
    if (reg == IDE_REG_DRV_HEAD) selected = (selected & 2) | ((value >> 4) & 1);
    if (reg != IDE_REG_STATUS) return;
    command = value;
    if (value == IDE_CMD_IDENTIFY) {
        word = 0;
        status = mask & (1u << selected) ? IDE_ST_DRQ : 0;
    } else {
        ++commands;
        last_unit = selected;
        status = fault ? IDE_ST_ERR : value == IDE_CMD_FLUSH_CACHE ? 0 : IDE_ST_DRQ;
    }
}
u16 disk_word(void)
{
    u16 value = words[word++];
    if (word == IDE_IDENTIFY_WORDS) status = identify_fault ? IDE_ST_ERR : 0;
    return value;
}
void disk_data(void) { status = 0; }

static int geometry(unsigned unit)
{
    Device *d = dev_raw_disk(unit);
    struct dev_range boundary = {600,1};
    IdeInfo info;
    u16 heads, spt;
    struct bootinfo_ata report;
    HddGeom geom = {0};
    if (platform_ide_get_info(unit, &info) || info.total_sectors != 2048 ||
        boot_ops->default_geom(unit, &heads, &spt) || heads != 5 || spt != 19 ||
        !boot_ops->valid(unit) || boot_ops->bios_da(unit)) return 1;
    boot_ops->fill_ata(unit, &geom);
    if (boot_ops->report_ata(unit, &report) || !geom.ata_present ||
        geom.addr_mode != IDE_AMODE_CHS_CUR || report.cur_heads != 3 ||
        report.def_heads != 6 || report.total != 1024 ||
        dev_block_ioctl(d, DEV_BLOCK_RANGE, &boundary) != 0) return 2;
    if (platform_ide_read_sector(unit + 4, 16, sector) || last_unit != unit ||
        reg_value[IDE_REG_SECT_NUM] != 3 || reg_value[IDE_REG_CYL_LO] ||
        (reg_value[IDE_REG_DRV_HEAD] & 15) != 2) return 3;
    return 0;
}

static int writes;

static int legacy_write(Device *dev, int lba, int count, const void *buf)
{
    ++writes;
    return 0;
}

int probe(void)
{
    Device legacy = {.blk_write = legacy_write};
    if (dev_blk_write_lba(&legacy, S32_MAX, 1, sector) || writes != 1 ||
        dev_blk_write_lba(&legacy, S32_MAX, 2, sector) != OS32_ERR_INVAL ||
        dev_blk_write_lba(&legacy, S32_MAX + 1U, 1, sector) != OS32_ERR_INVAL ||
        writes != 1) return 17;
    dev_init();
    pc98_boot_disk_bind();
    words[1] = 12;
    words[3] = 5;
    words[6] = 19;
    words[49] = IDE_ID_CAP_LBA;
    words[60] = 2048;
    mask = 12;
    if (ide_detect_devices() != 2 || dev_raw_disk(0) || dev_raw_disk(1)) return 1;
    dev_register_hdd(3);
    dev_register_hdd(2);
    Device *d = dev_raw_disk(2), *pub = dev_find("hd2");
    if (!d || !pub || dev_get(1) != pub || dev_count() != 2 ||
        dev_bind_raw_disk(2, d) != -1 || dev_bind_raw_disk(4, d) != -1) return 2;
    unsigned before = commands;
    if (dev_blk_read_lba(pub, 0x80000000u, 1, sector) != -9 ||
        dev_blk_read_lba(pub, 0x80000000u, 0, sector) != -9 ||
        dev_blk_read_lba(pub, 0x7fffffffu, 2, sector) != -9 ||
        d->blk_read_u32(d, 0x80000000u, 0, sector) ||
        d->blk_read_u32(d, 0x80000000u, 1, sector) != IDE_ERR_RANGE ||
        platform_ide_write_sectors(2, 0, 0xffffffffu, sector) != IDE_ERR_RANGE ||
        platform_ide_write_sectors(0, 0, 0xffffffffu, sector) != IDE_ERR_NO_DRIVE ||
        platform_ide_read_sector(2, 2048, sector) != IDE_ERR_RANGE || before != commands) return 3;
    for (int unit = 2; unit < 4; ++unit) {
        IdeInfo info;
        if (platform_ide_read_sector(unit, 600, sector) ||
            !(reg_value[IDE_REG_DRV_HEAD] & IDE_DRVHEAD_LBA)) return 4;
        words[3] = 6;
        words[49] = 0;
        words[53] = 1;
        words[54] = 20;
        words[55] = 3;
        words[56] = 7;
        words[60] = 1024;
        if (platform_ide_identify(unit, &info) || info.total_sectors != 1024 ||
            geometry(unit)) return 5;
        mask &= ~(1u << unit);
        if (platform_ide_identify(unit, &info) != IDE_ERR_NO_DRIVE ||
            !platform_ide_drive_present(unit) || geometry(unit)) return 6;
        mask |= 1u << unit;
    }
    before = commands;
    words[83] = 0x5000;  /* valid, E7h only */
    if (platform_ide_flush(0) != IDE_ERR_NO_DRIVE || platform_ide_flush(3) ||
        commands != before + 1 || command != IDE_CMD_FLUSH_CACHE || last_unit != 3) return 12;
    fault = 1;
    if (platform_ide_flush(2) != IDE_ERR_IO || commands != before + 2 ||
        command != IDE_CMD_FLUSH_CACHE || last_unit != 2) return 13;
    before = commands;
    /* Neither write cache (82.5) nor FLUSH CACHE EXT (83.13) promises E7h. */
    words[82] = 0x0020;
    const u16 unsupported[] = {0x6000, 0, 0x1000, 0xffff};
    for (unsigned i = 0; i < sizeof(unsupported)/sizeof(unsupported[0]); ++i) {
        words[83] = unsupported[i];
        if (platform_ide_flush(2) != IDE_ERR_NO_FLUSH || commands != before ||
            command != IDE_CMD_IDENTIFY || selected != 2) return 14;
    }
    mask &= ~(1u << 2);
    if (platform_ide_flush(2) != IDE_ERR_IDENTIFY || commands != before) return 15;
    mask |= 1u << 2;
    identify_fault = 1;
    if (platform_ide_flush(2) != IDE_ERR_IDENTIFY || commands != before) return 16;
    identify_fault = 0;
    if (platform_ide_write_sector(2, 0, sector) != IDE_ERR_IO ||
        platform_ide_write_sectors(2, 0, 1, sector) != IDE_ERR_IO ||
        dev_raw_read_one(2, 0, sector) != IDE_ERR_IO || commands != before + 3) return 7;
    fault = 0;
    words[53] = 0;
    words[3] = IDE_CHS_MAX_HEADS + 1;
    IdeInfo info;
    if (platform_ide_identify(2, &info)) return 8;
    before = commands;
    if (platform_ide_read_sector(2, 0, sector) != IDE_ERR_NO_DRIVE ||
        ide_read_sectors(2, 0, 1, sector) != IDE_ERR_RANGE ||
        platform_ide_write_sector(2, 0, sector) != IDE_ERR_NO_DRIVE ||
        platform_ide_write_sectors(2, 0, 1, sector) != IDE_ERR_RANGE || before != commands) return 9;
    mask = 2;
    platform_ide_init();
    if (dev_raw_disk(2) || !dev_raw_disk(1) || dev_find("hd2") != pub ||
        dev_blk_read_lba(pub, 0, 1, sector) != IDE_ERR_NO_DRIVE || dev_count() != 2) return 10;
    mask = 12;
    if (platform_ide_identify(2, &info) || platform_ide_drive_present(2)) return 11;
    platform_ide_init();
    dev_register_hdd(2);
    return dev_raw_disk(2) != d || dev_find("hd2") != pub || dev_count() != 2;
}
