/* Shared installer capacity estimates and destination path checks. */

#include "msg_inst.h"
#include "msg/os32_msg.h"
#include "inst_disk.h"
#include "sys/fs/ext2/ext2_layout.h"

void inst_need_init(InstNeed *n)
{
    if (!n) return;
    n->files = 0;
    n->dirs = 0;
    n->blocks = 0;
    n->too_big = 0;
}

void inst_need_file(InstNeed *n, unsigned long size)
{
    if (!n) return;
    n->files++;
    if (size > INST_EXT2_MAX_FILE) n->too_big++;
    n->blocks += inst_file_blocks(size);
}

void inst_need_dir(InstNeed *n)
{
    if (!n) return;
    n->dirs++;
    n->blocks += 1UL;
}

int inst_check_space(unsigned long part_sectors, const InstNeed *n, InstRoom *out)
{
    Ext2Layout l;
    unsigned long meta = 0, g, free_blocks, free_inodes;

    if (out) {
        out->free_blocks = 0;
        out->free_inodes = 0;
        out->need_blocks = 0;
        out->need_inodes = 0;
    }
    if (!n) return INST_E_ARG;
    if (n->too_big) return INST_E_FILE_SIZE;
    if (ext2_layout_plan((u32)part_sectors, (u32)INST_EXT2_MAX_GROUPS, &l) != EXT2L_OK)
        return INST_E_LAYOUT;

    for (g = 0; g < l.num_groups; g++)
        meta += ext2_layout_group_overhead(&l, (u32)g);
    meta += EXT2L_FIRST_DATA_BLOCK + EXT2L_ROOT_DATA_BLOCKS;
    free_blocks = (l.total_blocks > meta) ? l.total_blocks - meta : 0UL;
    free_inodes = (l.inodes_count > INST_EXT2_RESERVED_INODES)
                  ? l.inodes_count - INST_EXT2_RESERVED_INODES : 0UL;

    return inst_check_free(n, free_blocks, free_inodes, out);
}

int inst_check_free(const InstNeed *n, unsigned long free_blocks, unsigned long free_inodes,
                    InstRoom *out)
{
    unsigned long entries, need_blocks, need_inodes;
    if (n->too_big) return INST_E_FILE_SIZE;
    /* ディレクトリ項目 (8 B + 名前、4 B 揃え) は 1 ブロックに 16 件と多めに数え、
     * 各ディレクトリの 1 ブロックに加える */
    entries = n->files + n->dirs;
    need_blocks = n->blocks + entries / 16UL + 1UL + INST_SPACE_MARGIN_BLOCKS;
    need_inodes = n->files + n->dirs + INST_SPACE_MARGIN_INODES;

    if (out) {
        out->free_blocks = free_blocks;
        out->free_inodes = free_inodes;
        out->need_blocks = need_blocks;
        out->need_inodes = need_inodes;
    }
    if (need_blocks > free_blocks) return INST_E_SPACE;
    if (need_inodes > free_inodes) return INST_E_INODES;
    return 0;
}

int inst_check_path(const char *path)
{
    unsigned long depth = 0;
    const char *p, *c;
    unsigned long len;

    if (!path || path[0] != '/') return INST_E_PATH;
    p = path + 1;
    for (;;) {
        c = p;
        while (*p && *p != '/') p++;
        len = (unsigned long)(p - c);
        if (len == 0) return INST_E_PATH;                       /* "//"・末尾 "/"・"/" だけ */
        if (len == 1 && c[0] == '.') return INST_E_PATH;
        if (len == 2 && c[0] == '.' && c[1] == '.') return INST_E_PATH;
        depth++;
        if (depth + INST_PREFIX_DEPTH > INST_VFS_MAX_DEPTH) return INST_E_DEPTH;
        if (*p == '\0') break;
        p++;
    }
    return 0;
}

const char *inst_reason(int code)
{
    switch (code) {
    case INST_E_FOREIGN:     return os32_msg(M_INST_FOREIGN);
    case INST_E_MULTI:       return os32_msg(M_INST_MULTIPLE);
    case INST_E_START:       return os32_msg(M_INST_START);
    case INST_E_BROKEN:      return os32_msg(M_INST_BROKEN);
    case INST_E_IPL_SIZE:    return os32_msg(M_INST_IPL);
    case INST_E_LOADER_SIZE: return os32_msg(M_INST_LOADER);
    case INST_E_KERNEL_SIZE: return os32_msg(M_INST_KERNEL);
    case INST_E_SPACE:       return os32_msg(M_INST_BLOCKS);
    case INST_E_INODES:      return os32_msg(M_INST_INODES);
    case INST_E_LAYOUT:      return os32_msg(M_INST_LAYOUT);
    case INST_E_ARG:         return os32_msg(M_INST_ARGUMENT);
    case INST_E_PATH:        return os32_msg(M_INST_PATH);
    case INST_E_DEPTH:       return os32_msg(M_INST_DEPTH);
    case INST_E_FILE_SIZE:   return os32_msg(M_INST_FILE_SIZE);
    case INST_E_GEOM:        return os32_msg(M_INST_GEOMETRY);

    case HDPREP_E_NO_ATA:        return os32_msg(M_INST_ATA);
    case HDPREP_E_NO_BIOS:       return os32_msg(M_INST_NO_GEOMETRY);
    case HDPREP_E_SECLEN:        return os32_msg(M_INST_LENGTH);
    case HDPREP_E_ADDR:          return os32_msg(M_INST_ADDRESSING);
    case HDPREP_E_PT_USED:       return os32_msg(M_INST_USED);
    case HDPREP_E_MBR_SIG:       return os32_msg(M_INST_SIGNATURE);
    case HDPREP_E_ROOT:          return os32_msg(M_INST_ROOT);
    case HDPREP_E_TOO_SMALL:     return os32_msg(M_INST_SMALL);
    case HDPREP_E_CYL:           return os32_msg(M_INST_CYLINDER);
    case HDPREP_E_STILL_MOUNTED: return os32_msg(M_INST_STILL_MOUNTED);
    case HDPREP_E_NO_TOTAL:      return os32_msg(M_INST_TOTAL);
    case HDPREP_E_NO_HDD:        return os32_msg(M_INST_NONE);
    case HDPREP_E_AMBIGUOUS:     return os32_msg(M_INST_SPECIFY);
    case HDPREP_E_UNSUPPORTED:   return os32_msg(M_INST_UNSUPPORTED);
    case HDPREP_E_DENIED:        return os32_msg(M_INST_DENIED);
    case HDPREP_E_BUSY:          return os32_msg(M_INST_UNAVAILABLE);
    case HDPREP_E_INVAL:         return os32_msg(M_INST_PARTITION_SIZE);
    case HDPREP_E_IO:            return os32_msg(M_INST_IO);
    case HDPREP_OK:              return "ok";
    case HDPREP_NEED_UMOUNT:     return os32_msg(M_INST_MOUNTED_FIRST);
    case HDPREP_E_SIZE:          return os32_msg(M_INST_SIZE);
    default:                 return os32_msg(M_INST_ARGUMENT);
    }
}

const char *inst_mode_name(int mode)
{
    switch (mode) {
    case INST_MODE_EMPTY:        return os32_msg(M_INST_EMPTY);
    case INST_MODE_RECREATE:     return os32_msg(M_INST_RECREATE);
    case INST_MODE_RECREATE_OLD: return os32_msg(M_INST_OLD_TABLE);
    default:                     return "?";
    }
}
