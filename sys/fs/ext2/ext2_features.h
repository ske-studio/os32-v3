#ifndef OS32_EXT2_FEATURES_H
#define OS32_EXT2_FEATURES_H

#define EXT2_FEATURE_INCOMPAT_FILETYPE       0x0002
#define EXT2_FEATURE_RO_COMPAT_SPARSE_SUPER  0x0001
#define EXT2_FEATURE_RO_COMPAT_LARGE_FILE    0x0002

static inline int ext2_bad_block_size(unsigned log_size)
{
    return log_size != 0 && log_size != 2;
}

static inline int ext2_bad_features(unsigned rev, unsigned incompat, unsigned ro_compat)
{
    return rev != 1 || incompat != EXT2_FEATURE_INCOMPAT_FILETYPE ||
           (ro_compat & ~(EXT2_FEATURE_RO_COMPAT_SPARSE_SUPER | EXT2_FEATURE_RO_COMPAT_LARGE_FILE));
}

#endif
