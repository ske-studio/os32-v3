#ifndef OS32_STAT32_H
#define OS32_STAT32_H

/* 従来の符号なし 32 ビットの範囲を保つ。 */
static __inline__ int os32_stat32_result(int rc, const OS32_Stat64 *st)
{
    if (rc != 0) return rc;
    if (st->size < sizeof(*st)) return OS32_ERR_INVAL;
    return st->st_size_hi ? OS32_ERR_OVERFLOW : 0;
}

static __inline__ int os32_stat32(const KernelAPI *api, const char *path, OS32_Stat64 *st)
{
    return os32_stat32_result(api->sys_stat64(path, st, sizeof(*st)), st);
}

static __inline__ int os32_fstat32(const KernelAPI *api, int fd, OS32_Stat64 *st)
{
    return os32_stat32_result(api->sys_fstat64(fd, st, sizeof(*st)), st);
}

#endif
