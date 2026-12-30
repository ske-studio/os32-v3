#include "types.h"
#include "../fail.h"
#include "lib/bootjson.h"
#include "config.h"
#include "memmap.h"
#include "pgalloc.h"
#include "vfs.h"
#include "kstring.h"
#include "sysconfig.h"
#include "os32_kapi_shared.h"

#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
static char pages[2][SYS_CFG_BYTES] __attribute__((aligned(4096)));
static char file[SYS_CFG_BYTES + 1];
static int allocated, missing, readonly, writes, opens;
static unsigned pos;

u32 pgalloc_alloc_phys(u32 owner, int n)
{
    if (owner != LEDGER_OWNER_KERNEL || n != SYS_CFG_PAGES || allocated >= 2)
        return 0;
    return (u32)(uptr)pages[allocated++];
}

int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    if (!allocated || pfn != (uptr)pages[--allocated] / MEM_PAGE_SIZE ||
        owner != LEDGER_OWNER_KERNEL || n != SYS_CFG_PAGES) __builtin_trap();
    return 0;
}

int vfs_open(const char *path, int mode)
{

    pos = 0;
    if (kstrcmp(path, SYS_SYSTEM_CFG)) __builtin_trap();
    if (mode == O_RDONLY) {
        if (missing) return VFS_ERR_NOTFOUND;
        opens++;
        return 3;
    }
    if (mode != (O_CREAT | O_WRONLY | O_TRUNC)) __builtin_trap();
    if (readonly) return -1;
    opens++;
    missing = 0;
    file[0] = 0;
    return 4;
}

void vfs_close(int fd) { opens--; }

int vfs_read_fd(int fd, void *buf, u32 size)
{
    unsigned n = kstrlen(file) - pos;
    if (n > size) n = size;
    if (n > 11) n = 11;
    kmemcpy(buf, file + pos, n);
    pos += n;
    return n;
}

int vfs_write_fd(int fd, const void *buf, u32 size)
{
    writes++;
    kmemcpy(file, buf, size);
    file[size] = 0;
    return size;
}

int vfs_read(const char *path, void *buf, u32 size)
{
    kstrncpy(buf, "GUI=7\n", size);
    return 6;
}

static void load(const char *s) { kstrncpy(file, s, sizeof(file)); }

int main(int argc, char **argv)
{
    char out[32];
    const char *path = SYS_SYSTEM_CFG;
    load("{\"SYS16M\":1}");
    CHECK(sysconfig_get_int(path, "SYS16M", 0) == 1);
    load(argv[1]);
    CHECK(sysconfig_get_int(path, "KDEBUG", 9) == 0);
    CHECK(sysconfig_get_int("/etc/netcd.cfg", "GUI", 0) == 7);
    CHECK(sysconfig_temp_begin("machine.cfg") == 6);
    CHECK(sysconfig_get_int("machine.cfg", "GUI", 0) == 7);
    sysconfig_temp_end();
    missing = 1;
    CHECK(!bootcfg_get("GUI", out, 4) && !out[0]);
    CHECK(!bootcfg_update("GUI", "1", 1) && missing && !writes);
    CHECK(!bootcfg_update("GUI", "1", 0) && !kstrcmp(file, "{\"GUI\":1}"));
    CHECK(!bootcfg_update("KDEBUG", "1", 1) && writes == 1);
    const char *keys[] = {"GUI", "GFX", "SFS_LAN_PEER", "GSERIAL_TIMEOUT"};
    const char *values[] = {"1", "geforce", "a0:00:12:AF:00:01", "30"};
    load(" \t{ }\r\n");
    for (unsigned i = 0; i < sizeof(keys)/sizeof(*keys); i++) {
        CHECK(!bootcfg_update(keys[i], values[i], 0));
        CHECK(bootcfg_get(keys[i], out, sizeof(out)) == 1 && !kstrcmp(out, values[i]));
    }
    load("{\"GUI\":0, \"名\":[1],\"GUI\":0, \"GFX\":\"other\" }\r\n");
    CHECK(!bootcfg_update("GUI", "1", 1));
    CHECK(!bootcfg_update("GFX", "pc98", 1));
    CHECK(!kstrcmp(file, "{\"GUI\":1, \"名\":[1],\"GUI\":0, \"GFX\":\"pc98\" }\r\n"));
    CHECK(sysconfig_get_int(path, "GUI", 0) == 1);
    load("{\"GSERIAL_TIMEOUT\":0}");
    CHECK(!bootcfg_update("GSERIAL_TIMEOUT", "00030", 1));
    CHECK(sysconfig_get_int(path, "GSERIAL_TIMEOUT", 0) == 30);
    load("{\"SHELL_IDLE_REBOOT\":360}");
    CHECK(bootcfg_get("SHELL_IDLE_REBOOT", out, sizeof(out)) == 1 && !kstrcmp(out, "360"));
    load("{\"GUI\":true}");
    CHECK(sysconfig_get_int(path, "GUI", 9) == 9);
    CHECK(bootcfg_update("GUI", "2", 0) < 0);
    CHECK(!bootcfg_update("LANG", "ja", 0));
    CHECK(bootcfg_get("LANG", out, sizeof(out)) == 1 && !kstrcmp(out, "ja"));
    CHECK(bootcfg_update("LANG", "JA", 0) < 0);
    CHECK(bootcfg_update("LANG", "j", 0) < 0);
    CHECK(bootcfg_update("LANG", "jpan", 0) < 0);
    CHECK(!bootcfg_update("MON_H","30-81",0));
    CHECK(!bootcfg_update("MON_V","56-76",0));
    CHECK(!bootcfg_update("MON_CLK","110",0));
    CHECK(bootcfg_update("MON_H","81-30",0)<0);
    CHECK(bootcfg_update("MON_H","30",0)<0);
    CHECK(bootcfg_update("MON_H","a-b",0)<0);
    CHECK(bootcfg_update("MON_H","14-81",0)<0);
    CHECK(bootcfg_update("MON_V","39-76",0)<0);
    CHECK(bootcfg_update("MON_V","56-201",0)<0);
    CHECK(bootcfg_update("MON_CLK","401",0)<0);
    CHECK(!bootcfg_update("MON_CLK","",0));
    const char *modes[] = {"1024x768-32bpp@60", "640x480-16bpp", "1920x1200-32bpp", ""};
    for (unsigned i = 0; i < sizeof(modes) / sizeof(modes[0]); i++) {
        CHECK(!bootcfg_update("GFXMODE", modes[i], 0));
        CHECK(bootcfg_get("GFXMODE", out, sizeof(out)) == 1 && !kstrcmp(out,modes[i]));
    }
    unsigned w,h,bpp,hz;
    CHECK(!bootjson_mode(modes[0], kstrlen(modes[0])-1, &w,&h,&bpp,&hz));
    CHECK(bootcfg_update("GFXMODE","1921x1200-32bpp",0) < 0);
    CHECK(bootcfg_update("GFXMODE","1920x1201-32bpp",0) < 0);
    CHECK(bootcfg_update("GFXMODE","640x480-24bpp",0) < 0);
    CHECK(bootcfg_update("GFXMODE","100x100-8bpp",0) < 0);
    CHECK(bootcfg_update("GFXMODE","640x480-8bpp@300",0) < 0);
    CHECK(bootcfg_update("GFXMODE","640x480-8bpp@",0) < 0);
    const char *bad[] = {"GUI=1", "{\"a\":1,}"};
    for (unsigned i = 0; i < sizeof(bad)/sizeof(*bad); i++) {
        load(bad[i]);
        CHECK(bootcfg_get("GUI", out, 4) == -1);
        CHECK(bootcfg_update("GUI", "1", 0) < 0 && !kstrcmp(file, bad[i]));
    }
    load("{\"GUI\":1}");
    kmemset(file + 9, ' ', SYS_CFG_BYTES - 10);
    file[SYS_CFG_BYTES - 1] = 0;
    CHECK(!bootcfg_update("GUI", "0", 0));
    CHECK(bootcfg_update("KDEBUG", "1", 0) == 1023);
    file[SYS_CFG_BYTES - 1] = ' ';
    CHECK(bootcfg_get("GUI", out, 4) == -1);
    CHECK(bootcfg_update("GUI", "1", 0) == 1023);
    load("{}");
    CHECK(bootcfg_get("GUI_MOUSE", out, sizeof(out)) == 0);
    CHECK(!bootcfg_update("GUI_MOUSE", "KEYS", 0));
    CHECK(bootcfg_get("GUI_MOUSE", out, sizeof(out)) == 1 && !kstrcmp(out, "KEYS"));
    CHECK(!bootcfg_update("GUI_MOUSE", "REAL", 0));
    CHECK(bootcfg_get("GUI_MOUSE", out, sizeof(out)) == 1 && !kstrcmp(out, "REAL"));
    CHECK(bootcfg_update("GUI_MOUSE", "BAD", 0) < 0);
    load("{\"GUI_MOUSE\":\"BAD\"}");
    CHECK(bootcfg_get("GUI_MOUSE", out, sizeof(out)) == 0 && !out[0]);
    load("{}");
    FAIL_IF(bootcfg_update("UISND", "0", 0) || bootcfg_get("UISND", out, 4) != 1 || kstrcmp(out, "0"), "UISND off");
    FAIL_IF(bootcfg_update("UISND", "1", 0) || bootcfg_get("UISND", out, 4) != 1 || kstrcmp(out, "1"), "UISND on");
    FAIL_IF(bootcfg_update("UISND", "2", 0) >= 0, "UISND invalid");
    load("{}");
    FAIL_IF(bootcfg_update("USRDEV", "hd0p3", 0) || bootcfg_update("USRSKIP", "1", 0) ||
            bootcfg_get("USRDEV", out, sizeof(out)) != 1 || kstrcmp(out, "hd0p3") ||
            bootcfg_get("USRSKIP", out, sizeof(out)) != 1 || kstrcmp(out, "1"), "usr settings");
    FAIL_IF(bootcfg_update("USRDEV", "hd0p0", 0) >= 0 ||
            bootcfg_update("USRSKIP", "2", 0) >= 0, "usr invalid");
    FAIL_IF(bootcfg_update("USRDEV", "hd1", 0) || bootcfg_update("USRDEV", "", 0) ||
            bootcfg_get("USRDEV", out, sizeof(out)) != 1 || *out, "usr clear");
    load("{}");
    readonly = 1;
    CHECK(bootcfg_update("GUI", "1", 0) < 0 && !kstrcmp(file, "{}"));
    CHECK(!allocated && !opens);
    return 0;
}
