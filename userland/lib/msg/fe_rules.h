#ifndef FE_RULES_H
#define FE_RULES_H

enum { FE_REPLACE_DIRECT, FE_REPLACE_TMP, FE_REPLACE_REFUSE }; /* total = 0 は容量が分からない。sectors = 宛先の st_blocks (512 バイト単位) */
static inline int fe_replace_plan(unsigned long long size, unsigned block, unsigned total, unsigned free, const char *dev, unsigned ino, unsigned nlink, unsigned sectors)
{
    if (total) {
        unsigned shift = __builtin_ctz(block), a = shift - 2;
        unsigned long long cost = (size + block - 1) >> shift;
        /* ext2 だけ間接ブロックを足す。FAT は inode 番号が無く、ramfs (rd) は表が無い。m - 1 は、直接の 12 を除いて次の段の表で指す数。1 つになるまで上がる */
        if (cost > 12 && ino && !(dev[0] == 'r' && dev[1] == 'd'))
            for (unsigned long long m = cost - 11; m > 1; cost += m)
                m = (m + (1u << a) - 2) >> a;
        if (cost > free)
            return cost - free <= sectors >> (shift - 9) ? FE_REPLACE_DIRECT : FE_REPLACE_REFUSE;
    }
    return nlink >= 2 ? FE_REPLACE_DIRECT : FE_REPLACE_TMP;
}

/* name = ディレクトリの 1 項目の名前 (len バイト、NUL は要らない)。基名 1 字以上 + ".bin"、大文字小文字は問わない */
static inline int fe_is_program(const char *name, unsigned len)
{
    return len >= 5 && name[len - 4] == '.' && (name[len - 3] | 0x20) == 'b' && (name[len - 2] | 0x20) == 'i' && (name[len - 1] | 0x20) == 'n';
}

#endif
