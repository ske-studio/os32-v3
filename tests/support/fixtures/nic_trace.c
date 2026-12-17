#include "sys/platform/pc98/kdebug/nic_trace.h"
#include "sys/include/lan_contract.h"
#include "sys/include/kprintf.h"
#include "sys/kern/kstring.h"
#include "sys/fs/vfs.h"

static int var, log_dir, mkdirs, writes, syncs, warnings;

u32 kdi_get_tick_count(void) { return 7; }
int kutoa_dec(u32 val, char *buf, int size)
{
    if (size < 2) return 0;
    buf[0] = '0' + val;
    buf[1] = 0;
    return 1;
}

void __cdecl kprintf(u8 attr, const char *fmt, ...) { warnings++; }

int vfs_mkdir(const char *path)
{
    mkdirs++;
    if (!kstrcmp(path, "/var")) return var++ ? VFS_ERR_EXIST : VFS_OK;
    if (var && !kstrcmp(path, "/var/log")) return log_dir++ ? VFS_ERR_EXIST : VFS_OK;
    return -1;
}

int vfs_write(const char *path, const void *data, u32 size)
{
    const char *expected = writes == 1 ? "LB3 win tick=7\nLB3 rst tick=7\n" : "LB3 win tick=7\n";
    if (!log_dir || kstrcmp(path, "/var/log/lan.log") ||
        size != kstrlen(expected) || kstrcmp(data, expected)) return -1;
    writes++;
    return size;
}

int vfs_sync(void) { syncs++; return VFS_OK; }

int exercise(void)
{
    nic_trace(E82557_TRACE_WIN);
    if (writes != 1 || syncs != 1) return 1;
    nic_trace(E82557_TRACE_RST);
    if (mkdirs != 2 || writes != 2 || syncs != 2) return 2;
    nic_trace(E82557_TRACE_WIN);
    return writes == 3 && syncs == 3 && !warnings ? 0 : 3;
}

__asm__(".global _start\n_start:\n call exercise\n mov %eax,%ebx\n mov $1,%eax\n int $0x80");
