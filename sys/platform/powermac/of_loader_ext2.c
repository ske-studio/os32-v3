/* OS32 1 KiB ext2 layout, as in boot/ext2_mini.c. Firmware positions are
 * absolute byte offsets on the whole disk. The loader has an 8 KiB stack. */
#include "boot_mark.h"
#include "endian_le.h"
#include "lib/crc32_core.inc"

struct disk_fs {
    int disk;
    const struct pm_boot_plan *plan;
    unsigned per_group, inode_size;
    u8 buf[1024], inode[128];
    struct pointer_block {
        unsigned number;
        u8 bytes[1024];
    } outer, inner;
};

static int read_blocks(struct disk_fs *fs, unsigned block, unsigned count, void *dst)
{
    unsigned limit = fs->plan->root_sectors / 2;
    if (!block || block >= limit || count > limit - block) return 0;
    return disk_read(fs->disk, fs->plan->root_start * 512ULL + block * 1024ULL,
                     dst, count * 1024);
}

static int get_inode(struct disk_fs *fs, unsigned ino, unsigned type)
{
    unsigned group = (ino - 1) / fs->per_group;
    unsigned index = (ino - 1) % fs->per_group;
    unsigned n = 1024 / fs->inode_size;
    if (!read_blocks(fs, 2 + group / 32, 1, fs->buf)) return 0;
    unsigned table = le32_rd(fs->buf + (group % 32) * 32 + 8);
    if (!table || table > ~0u - index/n ||
        !read_blocks(fs, table + index/n, 1, fs->buf)) return 0;
    kmemcpy(fs->inode, fs->buf + index % n * fs->inode_size, sizeof(fs->inode));
    return (le16_rd(fs->inode) & 0xf000) == type;
}

static unsigned indirect(struct disk_fs *fs, struct pointer_block *cache,
                         unsigned block, unsigned index)
{
    if (!block) return 0;
    if (block != cache->number) {
        if (!read_blocks(fs, block, 1, cache->bytes)) return 0;
        cache->number = block;
    }
    return le32_rd(cache->bytes + index * 4);
}

static unsigned file_block(struct disk_fs *fs, unsigned i)
{
    const u8 *p = fs->inode + 40;
    if (i < 12) return le32_rd(p + i * 4);
    i -= 12;
    if (i < 256) return indirect(fs, &fs->inner, le32_rd(p + 48), i);
    i -= 256;
    if (i >= 256 * 256) return 0;
    unsigned block = indirect(fs, &fs->outer, le32_rd(p + 52), i / 256);
    return indirect(fs, &fs->inner, block, i % 256);
}

/* Only a complete directory search may select the HFS fallback. */
static int lookup(struct disk_fs *fs, const char *name, unsigned type)
{
    unsigned size = le32_rd(fs->inode + 4), len = kstrlen(name);
    if (!size || size % 1024) return -1;
    for (unsigned i = 0; i < size / 1024; ++i) {
        if (!read_blocks(fs, file_block(fs, i), 1, fs->buf)) return -1;
        for (unsigned off = 0; off < 1024;) {
            u8 *d = fs->buf + off;
            unsigned rec = le16_rd(d + 4);
            if (rec < 8 || rec % 4 || rec > 1024 - off || d[6] > rec - 8) return -1;
            if (le32_rd(d) && d[6] == len && !memcmp(d + 8, name, len))
                return get_inode(fs, le32_rd(d), type) ? 0 : -1;
            off += rec;
        }
    }
    return 1;
}

/* An OS32 limit of 64 KiB, the size NetBSD ofwboot/ofdev.c (MAXPHYS) and OpenBSD
 * stand/ofdev.c (MAXBSIZE) give to dma-alloc. Their file systems read by block. */
enum { MAX_READ_BLOCKS = 64 };

static int ext2_load(int disk, const struct pm_boot_plan *plan,
                     const char *name, int *marked,
                     struct loader_source *out, unsigned *crc)
{
    static struct disk_fs fs;
    fs.disk = disk;
    fs.plan = plan;
    fs.outer.number = fs.inner.number = 0;
    if (!read_blocks(&fs, 1, 1, fs.buf) || le16_rd(fs.buf + 56) != 0xef53 ||
        le32_rd(fs.buf + 24)) return -1;
    if (marked) {
        *marked = le32_rd(fs.buf + BOOT_MARK_OFFSET) == BOOT_MARK_VALUE;
        if (*marked) return 0;
    }
    fs.per_group = le32_rd(fs.buf + 40);
    fs.inode_size = le16_rd(fs.buf + 88);
    if (!fs.inode_size) fs.inode_size = 128;
    if (!fs.per_group || fs.inode_size < 128 || 1024 % fs.inode_size ||
        !get_inode(&fs, 2, 0x4000)) return -1;
    int rc = lookup(&fs, "boot", 0x4000);
    if (rc) return rc;
    rc = lookup(&fs, name, 0x8000);
    if (rc) return rc;

    unsigned size = le32_rd(fs.inode + 4);
    if (!size || size > (12 + 256 + 256 * 256) * 1024) return -1;
    unsigned blocks = (size + 1023) / 1024;
    cell got;
    if (!claim_at(WORK_AT, work_bytes(size), &got)) return -1;
    out->mem = (u8 *)got;
    out->size = size;
    u32 state = CRC32_INIT;
    for (unsigned i = 0; i < blocks;) {
        unsigned first = file_block(&fs, i), count = 1;
        while (count < MAX_READ_BLOCKS && i + count < blocks && file_block(&fs, i + count) == first + count)
            ++count;
        u8 *dst = out->mem + i * 1024;
        if (!read_blocks(&fs, first, count, dst)) return -1;
        unsigned bytes = i + count == blocks ? size - i * 1024 : count * 1024;
        state = crc32_core_update(state, dst, bytes);
        i += count;
    }
    *crc = crc32_core_final(state);
    return 0;
}
