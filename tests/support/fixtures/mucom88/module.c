/* i386 host model. Only the module pages need to be executable. */
#include "soft_opna_contract.h"
#include "machcfg_contract.h"
#include "snd2_int.h"
#include "module_runtime.h"
#include "pgalloc.h"
#include "vfs.h"
#include "kstring.h"
#include "config.h"

extern u8 mod[], mod_end[], pack[], pack_end[], arena[];
static unsigned opens, allocations, pos, used, published;
static int missing = 1, fail_prefix = 1;
static u8 *file;
static u32 length;

static _Noreturn void finish(int rc)
{
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
    __builtin_unreachable();
}

void synth_panic(void) { finish(10); }
void mucom_abort(void) { finish(11); }
int platform_module_pair(u32 *pair)
{
    kmemcpy(pair, mod + MI_PAIR_CRC * MODULE_WORD_BYTES, sizeof *pair);
    return 1;
}
int vfs_stat(const char *path, OS32_Stat *st) { return 0; }
int vfs_open(const char *path, int mode)
{
    pos = 0;
    if (!kstrcmp(path, "/boot/opna.mod")) {
        ++opens;
        if (missing) return -1;
        file = mod;
        length = mod_end - mod;
    } else {
        if (kstrcmp(path, "/sys/share/mucom88/rhythm.pak")) return -1;
        file = pack;
        length = pack_end - pack;
    }
    return 1;
}
int vfs_fstat(int fd, OS32_Stat *st) { st->st_size = length; return 0; }
int vfs_read_fd(int fd, void *buf, u32 n)
{
    if (n > length - pos) return -1;
    kmemcpy(buf, file + pos, n);
    pos += n;
    return n;
}
void vfs_close(int fd) {}
int ledger_owner_new(u32 kind, u32 id, const char *name, u32 *owner)
{ *owner = 88; return 1; }
int ledger_owner_retire(u32 owner) { return 1; }
int ledger_reclaim_owner(u32 owner, u32 *pages)
{ *pages = used; used = 0; return 1; }
u32 pgalloc_alloc_phys(u32 owner, int n)
{
    if (owner == LEDGER_OWNER_KERNEL) {
        ++allocations;
        if (missing) return 0;
    }
    u32 addr = (uptr)arena + used * PAGE_SIZE;
    used += n;
    if (used > 512) finish(12);
    return addr;
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    if (owner == 88 && fail_prefix) {
        fail_prefix = 0;
        return 0;
    }
    return 1;
}

int res_owner_get(void) { return 1; }
const struct machcfg *machcfg_get(void) { static struct machcfg cfg; return &cfg; }
int snd2_dev_count(void) { return 1; }
int snd2_dev_info(u32 dev, SND2_DevInfo *o)
{
    *o = (SND2_DevInfo){.kind=SND2_KIND_PCM_OUT, .flags=SND2_DEV_DEFAULT|SND2_DEV_SOFT_CPU};
    return 0;
}
int snd2_caps(u32 dev, SND2_Caps *o, u32 size)
{
    *o = (SND2_Caps){.fmt_count=1, .fmt={{.rate=22050, .channels=2, .bits=16, .enc=SND2_ENC_S16LE}}};
    return 0;
}
int snd2_stream_open(const SND2_StreamDesc *d, u32 *s) { *s=1; return 0; }
int snd2_stream_close(u32 s, u32 how) { return 0; }
int snd2_stream_start(u32 s) { return 0; }
int snd2_stream_close_interruptible(u32 s, u32 how, const volatile int *stop, int *owned)
{ *owned=0; return 0; }
int snd2_stream_pos(u32 s, SND2_Pos *p)
{ *p=(SND2_Pos){.cap=512, .state=SND2_ST_RUN}; return 0; }
int snd2_stream_write(u32 s, const void *buf, u32 size)
{
    u32 n = 220500 * 4 - published;
    if (n > size) n = size;
    int rc;
    __asm__ volatile("int $0x80" : "=a"(rc) : "a"(4), "b"(1), "c"(buf), "d"(n) : "memory");
    if (rc != (int)n) finish(13);
    published += n;
    return n;
}
u32 tick_clock_ms(void) { return 0; }
int exec_sys_yield(void) { return 0; }
int key(void) { return published == 220500 * 4 ? 27 : -1; }
extern int play(u32 dev);
void _start(void)
{
    SND2_DevInfo info;
    u32 h;
    soft_opna_register();
    if (snd2_chip_dev_info(0, &info) || opens) finish(1);
    if (snd2_chip_open(info.dev, &h) != OS32_ERR_NOSYS || allocations || opens != 1) finish(2);
    missing = 0;
    if (snd2_chip_open(info.dev, &h) != OS32_ERR_NOSYS || fail_prefix || used) finish(3);
    if (snd2_chip_open(info.dev, &h) || opens != 3 || snd2_chip_close(h)) finish(4);
    int rc = play(info.dev);
    if (opens != 3) finish(5);
    finish(rc ? 6 : 0);
}
