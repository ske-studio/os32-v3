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
#include "vfs.h"
#include "vfs_stdin.h"
#include "fd_redirect.h"
#include "pc98pt.h"

#define SECTORS (24 * 2048)
#define BASE 32
#define GROUPS 3
#define PATH "/hd0/data"
static u8 disk[SECTORS][512], payload[9 * 1024 * 1024];
static u32 heap[KHEAP_SIZE / sizeof(u32)];
volatile u32 tick_count;
extern void write_gui_raw(const u32 *value);

static u8 saved[GROUPS][EXT2_BLOCK_SIZE], sb[EXT2_BLOCK_SIZE], gd[EXT2_BLOCK_SIZE];
static u32 bitmap[GROUPS], reads, writes, largest;
static int tracing;

static void observe(int lba, int n, const u8 *src)
{
    if (!tracing) return;
    for (int g = 0; g < GROUPS; g++) {
        if (bitmap[g] < lba || bitmap[g] >= lba + n) continue;
        FAIL_IF(bitmap[g] != lba || n != 2, "bitmap request");
        if (!src) {
            reads++;
            return;
        }
        writes++;
        u32 cleared = 0;
        for (int i = 0; i < EXT2_BLOCK_SIZE; i++)
            cleared += __builtin_popcount(disk[lba + i / 512][i % 512] & ~src[i]);
        if (cleared > largest) largest = cleared;
    }
}

static int disk_read(Device *d, int lba, int n, void *dst)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    observe(lba, n, NULL);
    kmemcpy(dst, disk[lba], n * 512);
    return 0;
}

static int disk_write(Device *d, int lba, int n, const void *src)
{
    if (lba < 0 || n < 0 || n > SECTORS - lba) return -1;
    observe(lba, n, src);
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
int res_owner_get(void) { return 1; }
int input_getchar_kapi(void) { __builtin_trap(); }
int fd_is_redirected(int fd) { __builtin_trap(); }
int fd_redirect_read(int fd, void *buf, u32 size) { __builtin_trap(); }
int fd_redirect_write(int fd, const void *buf, u32 size) { __builtin_trap(); }
void console_write(const char *buf, u32 size, u8 color) { __builtin_trap(); }
VfsStdinRead *exec_stdin_state(void) { __builtin_trap(); }

/* Count data and completed indirect tables before the first group crossing. */
static void check_layout(void)
{
    static Ext2Ctx ctx;
    Ext2Inode inode;
    u32 ino, phys;
    FAIL_IF(ext2_mount(&ctx, 0) || ext2_lookup(&ctx, "/data", &ino) ||
            ext2_read_inode(&ctx, ino, &inode), "layout inode");
    u32 boundary = ctx.sb_info.first_data_block + ctx.sb_info.blocks_per_group;
    u32 i;
    for (i = 0; i < sizeof(payload) / EXT2_BLOCK_SIZE; i++) {
        FAIL_IF(ext2_bmap(&ctx, &inode, i, &phys) || !phys, "layout block");
        if (phys >= boundary) break;
    }
    FAIL_IF(i <= EXT2_NDIR_BLOCKS + EXT2_ADDR_PER_BLOCK ||
            i == sizeof(payload) / EXT2_BLOCK_SIZE ||
            (i + (i - EXT2_NDIR_BLOCKS) / EXT2_ADDR_PER_BLOCK) % 256 == 0,
            "partial group crossing");
    FAIL_IF(inode.block[EXT2_IND_BLOCK] >= boundary, "single table group");
    const u8 *outer = disk[BASE + 2 * inode.block[EXT2_DIND_BLOCK]];
    u32 complete = (i - EXT2_NDIR_BLOCKS) / EXT2_ADDR_PER_BLOCK - 1;
    for (u32 j = 0; j < complete; j++)
        FAIL_IF(le32_rd(outer + j * EXT2_BLOCK_PTR_SIZE) >= boundary, "inner table group");
    ext2_unmount(&ctx);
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
    FAIL_IF(ext2_init() || ext2_format(0, SECTORS - BASE) ||
            vfs_mount("/hd0", "hd0", "ext2"), "format and mount");
    kmemcpy(sb, disk[BASE + 2], sizeof(sb));
    kmemcpy(gd, disk[BASE + 4], sizeof(gd));
    for (int g = 0; g < GROUPS; g++) {
        bitmap[g] = BASE + 2 * le32_rd(gd + g * EXT2L_GD_SIZE + EXT2_GD_BLOCK_BITMAP_OFF);
        FAIL_IF(bitmap[g] <= BASE || bitmap[g] >= SECTORS - 1, "bitmap location");
        kmemcpy(saved[g], disk[bitmap[g]], EXT2_BLOCK_SIZE);
    }
    enum { REMOVE, TRUNCATE, REPLACE, SINGLE };
    for (int op = REMOVE; op <= SINGLE; op++) {
        u32 size = op == SINGLE ? EXT2_BLOCK_SIZE : sizeof(payload);
        FAIL_IF(vfs_write(PATH, payload, size) < 0, "create");
        if (op != SINGLE) check_layout();
        if (op == REPLACE) FAIL_IF(vfs_write("/hd0/new", "x", 1) < 0, "replacement");
        reads = writes = largest = 0;
        tracing = 1;
        if (op == TRUNCATE) {
            int fd = vfs_open(PATH, O_WRONLY | O_TRUNC);
            FAIL_IF(fd < 0, "truncate");
            tracing = 0;
            FAIL_IF(vfs_write_fd(fd, "x", 1) != 1, "overwrite");
            vfs_close(fd);
        } else if (op == REPLACE) {
            FAIL_IF(vfs_rename("/hd0/new", PATH), "rename");
            tracing = 0;
        }
        FAIL_IF(vfs_rm(PATH), "remove");
        tracing = 0;
        OS32_FsInfo info;
        for (int g = 0; g < GROUPS; g++)
            FAIL_IF(memcmp(saved[g], disk[bitmap[g]], EXT2_BLOCK_SIZE), "bitmap after rm");
        u32 before = le32_rd(sb + EXT2_SB_FREE_BLOCKS_COUNT_OFF);
        FAIL_IF(vfs_fs_info("/hd0", 0, &info, sizeof(info)) || info.free_blocks != before ||
                le32_rd(disk[BASE + 2] + EXT2_SB_FREE_BLOCKS_COUNT_OFF) != before, "free count after rm");
        for (int g = 0; g < GROUPS; g++) {
            u32 off = g * EXT2L_GD_SIZE + EXT2_GD_FREE_BLOCKS_OFF;
            FAIL_IF(le16_rd(gd + off) != le16_rd(disk[BASE + 4] + off), "free count after rm");
        }
        FAIL_IF(!writes || writes > (op == SINGLE ? 1 : 48), "bitmap write count");
        FAIL_IF(!reads || reads > (op == SINGLE ? 1 : 8), "bitmap read count");
        FAIL_IF(largest > 256, "bitmap batch size");
        write_gui_raw(&reads);
        write_gui_raw(&writes);
        write_gui_raw(&largest);
    }
    return 0;
}
