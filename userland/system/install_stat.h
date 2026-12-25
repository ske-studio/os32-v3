#ifndef INSTALL_STAT_H
#define INSTALL_STAT_H

/* 導入・更新では従来の sys_stat と同じ範囲だけを扱う。 */
static int install_stat(KernelAPI *api, const char *path, OS32_Stat64 *st)
{
    int rc = api->sys_stat64(path, st, sizeof(*st));
    if (rc != 0) return rc;
    if (st->size < sizeof(*st)) return OS32_ERR_INVAL;
    return st->st_size_hi ? OS32_ERR_OVERFLOW : 0;
}

#endif
