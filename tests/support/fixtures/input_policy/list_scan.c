/* The medium has four blocks, each containing a single directory entry. */
#include "sys/fs/ext2/ext2_dir.c"
#include "sys/fs/ext2/ext2_vfs.c"
#include "sys/fs/vfs.c"

extern void interrupt_listing(void);
int blocks_read, cancel_listing;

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

int ext2_get_size_ino(Ext2Ctx *ctx, u32 ino, u32 *size)
{
    /* Arrives inside enumeration, immediately before the resident callback. */
    if (cancel_listing) interrupt_listing();
    *size = 1;
    return 0;
}

void mount_listing(void)
{
    static Ext2Ctx ctx = {.mounted = 1};
    static VfsOps ops = {.list_dir = ext2_vfs_list};
    mounts[0] = (MountPoint){.in_use = 1, .prefix = "/a", .fs_ctx = &ctx, .ops = &ops};
}
