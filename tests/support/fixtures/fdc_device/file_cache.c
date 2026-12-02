#include "fat/fatfs/ff.h"
#include "vfs.h"
#include "kstring.h"
#include "fat/fatfs_vfs_read_cache.inc"

static unsigned opens, closes, checks;
static int fail_check, change_during_read;
static u32 generation;
static int media_check(Device *dev, u32 *gen)
{
    checks++;
    *gen = generation;
    return fail_check;
}
FRESULT f_open(FIL *file, const TCHAR *name, BYTE mode)
{
    opens++;
    file->fptr = 0;
    return FR_OK;
}
FRESULT f_close(FIL *file) { closes++; return FR_OK; }
FRESULT f_lseek(FIL *file, FSIZE_t offset) { file->fptr = offset; return FR_OK; }
FRESULT f_read(FIL *file, void *buf, UINT size, UINT *br)
{
    if (change_during_read) generation++;
    *br = size;
    return FR_OK;
}

int probe(void)
{
    static FatReadCache cache;
    static Device fd = {.name = "fd1", .media_check = media_check};
    const int id = VFS_MOUNT_DEV_ENCODE(VFS_DEV_FD, 1);
    UINT br;
    char buf;
    if (dev_register(&fd)) return 1;
    if (rc_read(&cache, id, "A", &buf, 1, 0, &br) ||
        rc_read(&cache, id, "B", &buf, 1, 0, &br) || opens != 2) return 2;
    change_during_read = 1;
    if (rc_read(&cache, id, "A", &buf, 1, 0, &br) || closes || opens != 2) return 3;
    change_during_read = 0;
    if (rc_read(&cache, id, "A", &buf, 1, 0, &br) || closes != 2 || opens != 3) return 4;
    fail_check = 1;
    if (rc_read(&cache, id, "A", &buf, 1, 0, &br) != FR_DISK_ERR ||
        br || checks != 5 || opens != 3 || closes != 3) return 5;
    return 0;
}
