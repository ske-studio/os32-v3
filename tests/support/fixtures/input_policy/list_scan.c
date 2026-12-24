/* The medium has four blocks, each containing a single directory entry. */
#include "sys/fs/ext2/ext2_dir.c"
#include "sys/fs/ext2/ext2_vfs.c"
#include "sys/fs/vfs.c"

extern void interrupt_listing(void);
int blocks_read, cancel_listing;

static u8 listing_block[EXT2_BLOCK_SIZE];
void *kmalloc(u32 bytes) { return bytes == sizeof(listing_block) ? listing_block : NULL; }
void kfree(void *p) { if (p != listing_block) __builtin_trap(); }

int ext2_read_inode(Ext2Ctx *ctx, u32 ino, Ext2Inode *out)
{
    out->mode = EXT2_S_IFDIR;
    return 0;
}
int ext2_bmap(Ext2Ctx *ctx, const Ext2Inode *inode, u32 bi, u32 *phys)
{
    *phys = bi < 4 ? bi + 1 : 0;
    return 0;
}
int ext2_read_block(Ext2Ctx *ctx, u32 block, void *buf)
{
    u8 *b = buf;
    ++blocks_read;
    le32_wr(b, 1);
    le16_wr(b + EXT2_DIRENT_RECLEN_OFF, EXT2_BLOCK_SIZE);
    b[EXT2_DIRENT_NAMELEN_OFF] = 1;
    b[EXT2_DIRENT_TYPE_OFF] = EXT2_FT_REG_FILE;
    b[EXT2_DIRENT_NAME_OFF] = 'a';
    return 0;
}

int ext2_path_memo_get(Ext2Ctx *ctx, const char *path, u32 *ino) { __builtin_trap(); }
void ext2_path_memo_put(Ext2Ctx *ctx, const char *path, u32 ino) { __builtin_trap(); }
void vfs_fd_stale_mount(void *ctx) { __builtin_trap(); }
int __wrap_ring3_call_from_user(void) { return 0; }
void __wrap_ring3_fault_kill(void) { __builtin_trap(); }

int ext2_get_size_ino(Ext2Ctx *ctx, u32 ino, u64 *size)
{
    /* Arrives inside enumeration, immediately before the resident callback. */
    if (cancel_listing) interrupt_listing();
    *size = 1;
    return 0;
}

void mount_listing(void)
{
    static Ext2Ctx ctx = {.mounted = 1, .sb_info.block_size = EXT2_BLOCK_SIZE};
    static VfsOps ops = {.list_dir = ext2_vfs_list};
    mounts[0] = (MountPoint){.in_use = 1, .prefix = "/a", .fs_ctx = &ctx, .ops = &ops};
}

#include "sys/fs/fat/fatfs_vfs.c"
#include "sys/fs/isofs/iso9660.c"

static int fat_reads;
FRESULT f_opendir(DIR *dir, const TCHAR *path) { fat_reads = 0; return FR_OK; }
FRESULT f_closedir(DIR *dir) { return FR_OK; }
FRESULT f_readdir(DIR *dir, FILINFO *info)
{
    info->fname[0] = fat_reads++ ? 0 : 'f';
    info->fname[1] = 0;
    info->fattrib = 0;
    info->fsize = 1;
    if (cancel_listing) interrupt_listing();
    return FR_OK;
}

Device *dev_find(const char *name)
{
    static Device dev = {.sect_size = ISO_SECTOR_SIZE, .total_sects = 1};
    return &dev;
}
int iso9660_resource_check(void *ctx, u32 *generation) { return 0; }
int dev_blk_read_lba(Device *dev, u32 lba, int count, void *buf)
{
    u8 *rec = buf;
    kmemset(rec, 0, ISO_SECTOR_SIZE);
    rec[0] = ISO_DR_NAME + 1;
    rec[ISO_DR_NAME_LEN] = 1;
    rec[ISO_DR_NAME] = 'i';
    if (cancel_listing) interrupt_listing();
    return 0;
}

static int alias_stat(void *ctx, const char *path, VfsStat *st)
{
    kmemset(st, 0, sizeof(*st));
    st->st_mode = OS_S_IFREG;
    return 0;
}

void mount_other_listings(void)
{
    static FatFsCtx fat = {.vol = "0:"};
    static Iso9660Ctx iso = {.volume_size = 1, .root_size = ISO_SECTOR_SIZE};
    static VfsOps fat_ops = {.list_dir = fatfs_vfs_list, .name_fold = fat_name_fold, .stat = alias_stat};
    static VfsOps iso_ops = {.list_dir = iso9660_list_dir};
    iso_drop_caches(&iso);
    mounts[1] = (MountPoint){.in_use = 1, .prefix = "/fat", .fs_ctx = &fat, .ops = &fat_ops};
    mounts[2] = (MountPoint){.in_use = 1, .prefix = "/iso", .fs_ctx = &iso, .ops = &iso_ops};
}
