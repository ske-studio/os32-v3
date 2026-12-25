/* The dictionary stays open. Only the first ON reads the index and table. */
#include "ime.h"
#include "kkc.h"
#include "pgalloc.h"
#include "vfs.h"
#include "kprintf.h"
#include "kstring.h"
#ifdef OS32_FEP_MODULE
#include "fep_imports.h"
#endif

#define DICT_PATH "/db/kkc.dic"
#define TABLE_PATH "/db/kkc.con"
#define BLOCK_BYTES 1024
#define CACHE_SLOTS 16
#define KEEP_PAGES 1024

typedef struct {
    u32 phys, pages;
} Arena;

static Arena small, large;
static int dict_fd = -1;
static int entries;
static int prepared, loaded, level;
static u32 head_bytes, table_bytes;
static u8 *cache;
static u32 tags[CACHE_SLOTS], victim;

Kkc *ime_kkc_active(void)
{
    return loaded && level == 2 ? P2V(small.phys) : NULL;
}

Kkc *ime_kkc_dictionary(void)
{
    return loaded && level >= 1 ? P2V(small.phys) : NULL;
}

static u32 pages(u32 bytes)
{
    return (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
}

static void release(Arena *a)
{
    if (a->phys)
        pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, a->phys / PAGE_SIZE, a->pages);
    a->phys = a->pages = 0;
}

static int reserve(Arena *a, u32 n)
{
    if (a->pages >= n) return 1;
    release(a);
    a->phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, n);
    if (!a->phys) return 0;
    a->pages = n;
    return 1;
}

void ime_kkc_close(int discard)
{
    level = loaded = prepared = 0;
    if (dict_fd >= 0) vfs_close(dict_fd);
    dict_fd = -1;
    if (discard) {
        release(&small);
        release(&large);
    }
}

static void unavailable(const char *why)
{
    ime_kkc_close(0);
    prepared = 1;
    kprintf(KLOG_ATTR, "IME: dictionary unavailable (%s)\r\n", why);
}

static const u8 *block(void *io, u32 index)
{
    (void)io;
    for (u32 i = 0; i < CACHE_SLOTS; i++)
        if (tags[i] == index) return cache + i * BLOCK_BYTES;

    u8 *p = cache + victim * BLOCK_BYTES;
    if (vfs_seek(dict_fd, head_bytes + index * BLOCK_BYTES, SEEK_SET) < 0 ||
        vfs_read_fd(dict_fd, p, BLOCK_BYTES) != BLOCK_BYTES) {
        unavailable("read");
        return NULL;
    }
    tags[victim] = index;
    victim = (victim + 1) % CACHE_SLOTS;
    return p;
}

static u32 le32(const u8 *p)
{
    return p[0] | (p[1] << 8) | (p[2] << 16) | ((u32)p[3] << 24);
}

static int header(int fd, u8 *buf, u32 size, const char *magic)
{
    return fd >= 0 && vfs_read_fd(fd, buf, size) == (int)size &&
           !kstrncmp((const char *)buf, magic, 4) &&
           buf[4] == 1 && !buf[5] && buf[6] <= 1 && !buf[7];
}

static void prepare(void)
{
    u8 dic[128], con[64];
    prepared = 1;
    dict_fd = vfs_open(DICT_PATH, KAPI_O_RDONLY);
    if (dict_fd < 0) return unavailable("kkc.dic");
    if (!header(dict_fd, dic, sizeof(dic), "KKD1"))
        return unavailable("dictionary format");
    head_bytes = le32(dic + 20);
    u32 blocks = dic[8] | (dic[9] << 8);
    if (!blocks || head_bytes < sizeof(dic) ||
        head_bytes + blocks * BLOCK_BYTES != vfs_get_size(dict_fd))
        return unavailable("dictionary size");
    entries = le32(dic + 24);
    vfs_fd_set_protect(dict_fd, 1);
    vfs_fd_set_pinned(dict_fd, 1);   /* Replacing it needs hsync --fep-off. */
    level = 1;

    int fd = vfs_open(TABLE_PATH, KAPI_O_RDONLY);
    int ok = header(fd, con, sizeof(con), "KKC1") && le32(con + 20) == le32(dic + 28);
    if (ok) table_bytes = vfs_get_size(fd);
    if (fd >= 0) vfs_close(fd);
    if (!ok) {
        kprintf(KLOG_ATTR, "IME: renbunsetsu off (table)\r\n");
        return;
    }

    u32 n = pages(table_bytes);
    if (large.pages < n) {
        release(&large);
        u32 free = pgalloc_free_pages();
        u32 need = n + KEEP_PAGES;
        if (!small.pages) need += pages(kkc_work_bytes() + head_bytes + CACHE_SLOTS * BLOCK_BYTES);
        if (free < need || !reserve(&large, n)) {
            kprintf(KLOG_ATTR, "IME: renbunsetsu off (memory: free %u pages, need %u)\r\n",
                    free, need);
            return;
        }
    }
    level = 2;
}

int ime_kkc_entries(void)
{
    return level ? entries : -1;
}

void ime_kkc_boot(void)
{
    prepare();
    /* Otherwise prepare() has already printed the reason. */
    if (level == 2)
        kprintf(KLOG_ATTR, "IME: renbunsetsu ready (%u pages, free %u)\r\n",
                large.pages, pgalloc_free_pages());
}

static int read_table(void)
{
    int fd = vfs_open(TABLE_PATH, KAPI_O_RDONLY);
    if (fd < 0) return 0;
    /* Only kkc.dic is pinned: a sync since boot may have replaced this file. */
    if (vfs_get_size(fd) != table_bytes) {
        vfs_close(fd);
        return 0;
    }
    int n = vfs_read_fd(fd, P2V(large.phys), table_bytes);
    vfs_close(fd);
    return n == (int)table_bytes;
}

static void load(void)
{
    if (!level) return;
    u32 work = kkc_work_bytes();
    if (!reserve(&small, pages(work + head_bytes + CACHE_SLOTS * BLOCK_BYTES)))
        return unavailable("memory");
    Kkc *k = P2V(small.phys);
    u8 *head = (u8 *)k + work;
    if (vfs_seek(dict_fd, 0, SEEK_SET) < 0 ||
        vfs_read_fd(dict_fd, head, head_bytes) != (int)head_bytes)
        return unavailable("index read");
    cache = head + head_bytes;
    victim = 0;
    for (u32 i = 0; i < CACHE_SLOTS; i++) tags[i] = ~0u;
    KkcSetup s = { .head = head, .head_bytes = head_bytes, .block = block };
    if (level == 2) {
        if (read_table()) {
            s.conn = P2V(large.phys);
            s.conn_bytes = table_bytes;
            if (!kkc_open(k, work, &s)) return;
            s.conn = NULL;
            s.conn_bytes = 0;
        }
        level = 1;
        kprintf(KLOG_ATTR, "IME: renbunsetsu off (table)\r\n");
    }
    if (kkc_open(k, work, &s)) unavailable("dictionary format");
}

/* True when the next ensure reads the index and the table from disk. */
int ime_kkc_pending(void)
{
    if (loaded) return 0;
    if (!prepared) prepare();
    return level > 0;
}

void ime_kkc_ensure(void)
{
    if (ime_kkc_pending()) load();
    loaded = 1;
}
