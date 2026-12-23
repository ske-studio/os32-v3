#include "tests/support/fixtures/fail.h"
#include "sys/fs/fat/fatfs_vfs.c"
#include "sys/fs/ramfs/ramfs.h"

void kprintf(u8 attr, const char *fmt, ...) { __builtin_trap(); }

static FatFsCtx fat = {.vol = "0:"};

#ifdef CHECK_NOTDIR
int probe(void)
{
    char byte;
    u32 size;
    OS32_Stat st;
    if (f_mount(&fat.fatfs, fat.vol, 1) != FR_OK ||
        fatfs_vfs_read(&fat, "/F/x", &byte, 1) != VFS_ERR_NOTDIR ||
        fatfs_vfs_read(&fat, "/NODIR/x", &byte, 1) != VFS_ERR_NOTFOUND ||
        fatfs_vfs_write(&fat, "/F/x", "x", 1) != VFS_ERR_NOTDIR ||
        fatfs_vfs_get_size(&fat, "/F/x", &size) != VFS_ERR_NOTDIR ||
        fatfs_vfs_stat(&fat, "/F/x", &st) != VFS_ERR_NOTDIR ||
        fatfs_vfs_mkdir(&fat, "/F/x") != VFS_ERR_NOTDIR ||
        fatfs_vfs_unlink(&fat, "/F/x") != VFS_ERR_NOTDIR ||
        fatfs_vfs_rmdir(&fat, "/F/x") != VFS_ERR_NOTDIR ||
        fatfs_vfs_list(&fat, "/F", 0, 0, 0) != VFS_ERR_NOTDIR ||
        fatfs_vfs_list(&fat, "/F/x", 0, 0, 0) != VFS_ERR_NOTDIR ||
        fatfs_vfs_rename(&fat, "/F", "/NODIR/x") != VFS_ERR_NOTFOUND ||
        fatfs_vfs_rename(&fat, "/F/x", "/y") != VFS_ERR_NOTDIR ||
        fatfs_vfs_rename(&fat, "/F", "/G/x") != VFS_ERR_NOTDIR)
        FAIL("fat notdir mismatch");
    return 0;
}
#else
int probe(void)
{
    char buf[4];
    u32 size;
    if (f_mount(&fat.fatfs, fat.vol, 1) != FR_OK ||
        fatfs_vfs_mkdir(&fat, "/D") != VFS_OK ||
        fatfs_vfs_rename(&fat, "/F", "/D") != VFS_ERR_EXIST ||
        fatfs_vfs_rename(&fat, "/D", "/G") != VFS_ERR_NOTDIR ||
        fatfs_vfs_rename(&fat, "/F", "/G") != VFS_OK ||
        fatfs_vfs_read(&fat, "/G", buf, sizeof(buf)) != 1 || buf[0] != 'a' ||
        fatfs_vfs_get_size(&fat, "/F", &size) != VFS_ERR_NOTFOUND)
        FAIL("fat replace mismatch");

    static u8 heap[16384], old[RAMFS_GROW + 1];
    kmalloc_init(heap, sizeof(heap));
    VfsOps *ops = &ramfs_ops;
    void *fs = ops->mount(0);
    if (!fs || ops->block_size(fs) != RAMFS_GROW ||
        ops->total_blocks(fs) != RAMFS_DATA_MAX / RAMFS_GROW ||
        ops->write_file(fs, "/G", old, sizeof(old)) != sizeof(old) ||
        ops->write_file(fs, "/F", "a", 1) != 1 ||
        ops->free_blocks(fs) != ops->total_blocks(fs) - 3 ||
        ops->rename(fs, "/F", "/G") != VFS_OK ||
        ops->read_file(fs, "/G", buf, sizeof(buf)) != 1 || buf[0] != 'a' ||
        ops->get_file_size(fs, "/F", &size) != VFS_ERR_NOTFOUND ||
        ops->free_blocks(fs) != ops->total_blocks(fs) - 1)
        FAIL("ramfs replace mismatch");
    ops->umount(fs);
    return 0;
}
#endif
