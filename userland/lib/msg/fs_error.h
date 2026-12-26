#pragma once
#include "os32_kapi_shared.h"
#include "msg_common.h"
#include "os32_msg.h"

/* Single-byte displays use the English fallback from the same catalogue. */
static inline const char *fs_english(unsigned long id, const char *en)
{
    (void)id;
    return en;
}

static inline const char *fs_error_text(int rc, const char *(*translate)(unsigned long, const char *))
{
    switch (rc) {
    case 0:                 return translate(M_FS_SUCCESS);
    case OS32_ERR_NOMEDIUM: return translate(M_FS_NOMEDIUM);
    case OS32_ERR_IO:       return translate(M_FS_IO);
    case OS32_ERR_NOTFOUND: return translate(M_FS_NOTFOUND);
    case OS32_ERR_NOMOUNT:  return translate(M_FS_NOMOUNT);
    case OS32_ERR_NOSPC:    return translate(M_FS_NOSPC);
    case OS32_ERR_EXIST:    return translate(M_FS_EXIST);
    case OS32_ERR_NOTDIR:   return translate(M_FS_NOTDIR);
    case OS32_ERR_NOTEMPTY: return translate(M_FS_NOTEMPTY);
    case OS32_ERR_ISDIR:    return translate(M_FS_ISDIR);
    case OS32_ERR_INVAL:    return translate(M_FS_INVAL);
    case OS32_ERR_STALE:    return translate(M_FS_STALE);
    case OS32_ERR_ROFS:     return translate(M_FS_ROFS);
    case OS32_ERR_HOSTDOWN: return translate(M_FS_HOSTDOWN);
    case OS32_ERR_OVERFLOW: return translate(M_FS_OVERFLOW);
    case OS32_ERR_TIMEOUT:  return translate(M_FS_TIMEOUT);
    case OS32_ERR_NAMETOOLONG: return translate(M_FS_NAMETOOLONG);
    case OS32_ERR_BUSY:     return translate(M_FS_BUSY);
    default:                return translate(M_FS_UNKNOWN);
    }
}
