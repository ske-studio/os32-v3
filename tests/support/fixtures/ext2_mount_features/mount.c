#include "../fail.h"
#include "boot_names.h"
#include "bootinfo.h"
#include "dev.h"
#include "ext2_priv.h"
#include "ext2_medium_contract.h"
#include "os32_kapi_shared.h"
#include "platform_device.h"
#include "kstring.h"
#include "kmalloc.h"
#include "memmap.h"
#include "pc98pt.h"

#define SECTORS (24 * 2048)
#define BASE 32
static u32 heap[KHEAP_SIZE / sizeof(u32)];
volatile u32 tick_count;
static u8 disk[SECTORS][512];
static int rejecting;
static int disk_read(Device *d, int lba, int n, void *dst)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    kmemcpy(dst, disk[lba], n * 512);
    return 0;
}

static int disk_write(Device *d, int lba, int n, const void *src)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    FAIL_IF(rejecting, "write on rejected mount");
    kmemcpy(disk[lba], src, n * 512);
    return 0;
}

static int disk_ioctl(Device *dev, int cmd, void *arg)
{
    if (cmd == DEV_BLOCK_RANGE) {
        struct dev_range *r = arg;
        return r->lba < SECTORS && r->count <= SECTORS - r->lba;
    }
    if (cmd != DEV_BLOCK_GEOMETRY) return -1;
    ((struct platform_disk_geometry *)arg)->total_sectors = SECTORS;
    return 0;
}
int bootinfo_part_geom(int drv, u16 *heads, u16 *spt)
{
    *heads = 4;
    *spt = 8;
    return BOOTINFO_GEOM_BIOS;
}
u32 ext2_current_time(void) { return 12345; }
void kprintf(u8 attr, const char *fmt, ...) {}
void console_printf(u8 attr, const char *fmt, ...) {}

static Ext2Ctx ctx;
static u8 *const sb = disk[BASE + 2];

static int reject(u32 offset, u32 value)
{
    u32 old = le32_rd(sb + offset);
    le32_wr(sb + offset, value);
    rejecting = 1;
    int rc = ext2_mount(&ctx, 0);
    rejecting = 0;
    le32_wr(sb + offset, old);
    return rc;
}

int probe(void)
{
    static Device hd = {.name = "hd0", .ioctl = disk_ioctl, .blk_read = disk_read, .blk_write = disk_write};
    kmalloc_init(heap, sizeof(heap));
    disk[1][PC98PT_OFF_MID] = PC98PT_MID_BOOTABLE;
    disk[1][PC98PT_OFF_SID] = PC98PT_SID_OS32;
    le16_wr(disk[1] + PC98PT_OFF_SCYL, 1);
    le16_wr(disk[1] + PC98PT_OFF_ECYL, SECTORS / BASE - 1);
    pc98_boot_names_bind();
    dev_bind_raw_disk(0, &hd);
    dev_register(&hd);
    ext2_medium_register(EXT2_MEDIUM_HD, &ext2_medium_ide_ops);
    FAIL_IF(ext2_init() || ext2_format(0, SECTORS - BASE), "format");
    FAIL_IF(ext2_mount(&ctx, 0), "format mount");
    ext2_unmount(&ctx);

    le32_wr(sb + 4, (SECTORS - BASE) / 8);
    le32_wr(sb + 20, 0);
    FAIL_IF(reject(24, 2) || ctx.sb_info.block_size != 4096, "4096 rejected");
    ext2_unmount(&ctx);
    FAIL_IF(ext2_format(0, SECTORS - BASE), "restore");
    FAIL_IF(reject(96, 6) != EXT2_ERR_MAGIC, "recover mounted");
    FAIL_IF(reject(96, 0x42) != EXT2_ERR_MAGIC, "extents mounted");
    FAIL_IF(reject(96, 0x82) != EXT2_ERR_MAGIC, "64bit mounted");
    FAIL_IF(reject(96, 0) != EXT2_ERR_MAGIC, "missing filetype mounted");
    FAIL_IF(reject(100, 8) != EXT2_ERR_MAGIC, "huge_file mounted");
    FAIL_IF(reject(24, 1) != EXT2_ERR_MAGIC, "block 2048 mounted");
    FAIL_IF(reject(76, 0) != EXT2_ERR_MAGIC, "revision zero mounted");
    u32 original = le32_rd(sb + EXT2_SB_BLOCKS_COUNT_OFF);
    le32_wr(sb + EXT2_SB_BLOCKS_COUNT_OFF, 16386);
    FAIL_IF(reject(EXT2_SB_BLOCKS_PER_GROUP_OFF, 1) != EXT2_ERR_IO, "16385 groups mounted");
    le32_wr(sb + EXT2_SB_BLOCKS_COUNT_OFF, original);

    le32_wr(sb + 92, 0x3c);
    le32_wr(sb + 100, 3);
    FAIL_IF(ext2_mount(&ctx, 0), "NHD features");
    Ext2Inode inode;
    FAIL_IF(ext2_read_inode(&ctx, 2, &inode), "read root");
    inode.flags = 0x1080;
    FAIL_IF(ext2_write_inode(&ctx, 2, &inode) ||
            ext2_create(&ctx, 2, "data", "x", 1), "indexed create");
    FAIL_IF(ext2_read_inode(&ctx, 2, &inode) || inode.flags != 0x80, "index flags");

    u32 ino;
    int acl = ext2_alloc_block(&ctx);
    FAIL_IF(acl <= 0 || ext2_lookup(&ctx, "/data", &ino) ||
            ext2_read_inode(&ctx, ino, &inode), "attribute setup");
    inode.file_acl = acl;
    inode.blocks += 2;
    FAIL_IF(ext2_write_inode(&ctx, ino, &inode) || ext2_write(&ctx, ino, "", 0),
            "truncate");
    FAIL_IF(ext2_read_inode(&ctx, ino, &inode) || inode.file_acl != acl ||
            inode.blocks != 2 || inode.size, "attribute blocks");

    /* Linux stores a short link target in block[]; it is not a block list. */
    FAIL_IF(ext2_create(&ctx, 2, "link", "", 0) || ext2_lookup(&ctx, "/link", &ino) ||
            ext2_read_inode(&ctx, ino, &inode), "short link setup");
    inode.mode = EXT2_S_IFLNK | 0777;
    inode.block[0] = acl;
    inode.size = 4;
    FAIL_IF(ext2_write_inode(&ctx, ino, &inode), "short link write");
    u32 free_blocks = ctx.sb_info.free_blocks_count;
    FAIL_IF(ext2_unlink(&ctx, 2, "link") ||
            ctx.sb_info.free_blocks_count != free_blocks, "short link target freed");
    ext2_unmount(&ctx);
    return 0;
}
