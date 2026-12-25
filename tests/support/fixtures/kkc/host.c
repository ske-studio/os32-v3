/* Keep the private host state visible only within this fixture. */
#include "ime_kkc.c"
#ifndef STORE_HOST
#include "ime_suspend.c"
#include "../ime_convert_keys/keys.c"
#undef kprintf
#endif

extern u8 dic[], con[], endcon[];
static u8 pool[540 * PAGE_SIZE] __attribute__((aligned(PAGE_SIZE)));
static int used, fail_pages, available = 2000;
static u32 con_grown;
static int missing, protect, pinned, reads, fail_read;
static u8 *files[] = { NULL, dic, con };
static int opened[3];
static u32 pos[3];

#define CHECK(test) do { if (!(test)) return __LINE__; } while (0)

static int lines;
void kprintf(u8 attr, const char *fmt, ...) { lines++; }
void kkc_panic(void) { __builtin_trap(); }
#ifndef STORE_HOST
IME_State *ime_suspend_state(void) { return &g_ime; }
int fep_store_open(FepStore *s, const char *user) { return 0; }
int fep_store_close(FepStore *s) { return 0; }

#endif

u32 pgalloc_free_pages(void) { return available - used; }
u32 pgalloc_alloc_phys(u32 owner, int n)
{
    if (n == fail_pages || used + n > 540) return 0;
    u32 addr = (u32)(pool + used * PAGE_SIZE);
    used += n;
    return addr;
}
int pgalloc_free_n_owner(u32 owner, u32 pfn, int n)
{
    used -= n;
    return 0;
}

int vfs_open(const char *path, int mode)
{
    int fd = !kstrcmp(path, "/db/kkc.dic") ? 1 : !kstrcmp(path, "/db/kkc.con") ? 2 : 0;
    if (!fd || missing == fd || opened[fd]) return -1;
    opened[fd] = 1;
    pos[fd] = 0;
    return fd;
}
void vfs_close(int fd)
{
    opened[fd] = 0;
    if (fd == 1) protect = pinned = 0;
}
int vfs_fd_set_protect(int fd, int on) { protect = fd == 1 && on; return 0; }
int vfs_fd_set_pinned(int fd, int on) { pinned = fd == 1 && on; return 0; }
u32 vfs_get_size(int fd) { return fd == 1 ? con - dic : endcon - con + con_grown; }
int vfs_seek(int fd, int offset, int whence) { return pos[fd] = offset; }
int vfs_read_fd(int fd, void *buf, u32 n)
{
    if (!opened[fd] || fail_read || pos[fd] + n > vfs_get_size(fd)) return -1;
    kmemcpy(buf, files[fd] + pos[fd], n);
    pos[fd] += n;
    reads++;
    return n;
}

#ifndef STORE_HOST
static int sentence(void)
{
    Kkc *k = P2V(small.phys);
    const u8 y[] = "きょうはいいてんきです";
    KkcSeg seg[KKC_MAX_SEG];
    u8 cut[128] = {0};
    char text[128];
    int len = 0;
    CHECK(kkc_feed(k, y, sizeof(y) - 1) == 11);
    int count = kkc_convert(k, cut, seg, KKC_MAX_SEG);
    CHECK(count > 1);
    for (int i = 0; i < count; i++) {
        CHECK(kkc_cands(k, i) > 0);
        int n = kkc_text(k, 0, text + len, sizeof(text) - len);
        CHECK(n > 0);
        len += n;
    }
    CHECK(!kstrcmp(text, "今日はいい天気です"));
    return 0;
}

/* A reading that is one dictionary word must not split at a particle. */
static int whole_word(void)
{
    Kkc *k = P2V(small.phys);
    const u8 y[] = "でかい", part[] = "かった", mid[] = "となる";
    KkcSeg seg[KKC_MAX_SEG];
    u8 cut[128] = {0};
    char text[64];
    CHECK(kkc_feed(k, y, sizeof(y) - 1) == 3);
    CHECK(kkc_convert(k, cut, seg, KKC_MAX_SEG) == 1 && seg[0].end == 3);
    cut[1] = 1;
    CHECK(kkc_convert(k, cut, seg, KKC_MAX_SEG) == 2 && seg[0].end == 1);
    cut[1] = cut[2] = 2;
    CHECK(kkc_convert(k, cut, seg, KKC_MAX_SEG) == 1 && kkc_cands(k, 0) > 0);
    CHECK(kkc_text(k, 0, text, sizeof(text)) > 0 && !kstrcmp(text, "デカい"));
    cut[1] = cut[2] = 0;
    CHECK(kkc_feed(k, mid, sizeof(mid) - 1) == 3);
    CHECK(kkc_convert(k, cut, seg, KKC_MAX_SEG) == 2);
    CHECK(kkc_feed(k, part, sizeof(part) - 1) == 3);
    CHECK(kkc_convert(k, cut, seg, KKC_MAX_SEG) == 1 && kkc_cands(k, 0) > 0);
    CHECK(kkc_text(k, 0, text, sizeof(text)) > 0 && !kstrcmp(text, "買った"));
    return 0;
}

int probe(void)
{
    g_ime.dict_loaded = 1;
    ime_kkc_boot();
    CHECK(level == 2 && large.pages == 492 && !small.pages && protect && pinned && !opened[2]);
    CHECK(lines == 1 && ime_kkc_pending());
    ime_toggle();
    CHECK(lines == 1 && loading == 1 && !ime_kkc_pending());
    CHECK(level == 2 && small.pages == 38 && used == 530 && !opened[2]);
    int before = reads;
    for (int i = 0; i < 16; i++) CHECK(block(NULL, i));
    for (int i = 0; i < 16; i++) CHECK(block(NULL, i));
    CHECK(reads == before + 16);
    int rc = sentence();
    if (!rc) rc = whole_word();
    if (rc) return rc;
    ime_toggle();
    CHECK(used == 530 && protect && loading == 1);
    CHECK(!ime_dict_suspend(1));
    CHECK(!ime_dict_suspend(0) && g_ime.mode == IME_MODE_OFF && ime_kkc_entries() > 0);
    ime_set_mode(IME_MODE_HIRAGANA);
    CHECK(!ime_dict_suspend(1) && !opened[1] && !opened[2] && used == 530);
    con[20] ^= 1;
    CHECK(!ime_dict_suspend(0) && level == 1 && used == 530);
    CHECK(kkc_exact(P2V(small.phys), (const u8 *)"きょう", 9) > 0);
    CHECK(!ime_dict_suspend(1));
    con[20] ^= 1;
    CHECK(!ime_dict_suspend(0) && level == 2 && !sentence());
    fail_read = 1;
    CHECK(kkc_exact(P2V(small.phys), (const u8 *)"わたし", 9) == KKC_E_IO);
    CHECK(!level && !opened[1]);
    fail_read = 0;
    ime_kkc_close(1);
    CHECK(!used);

    for (missing = 1; missing <= 2; missing++) {
        lines = 0;
        ime_kkc_boot();
        ime_kkc_ensure();
        CHECK(lines == 1);
        CHECK(level == missing - 1 && !large.pages && !opened[2]);
        ime_kkc_close(1);
    }
    missing = 0;
    ime_kkc_boot();
    CHECK(level == 2);
    con_grown = 1024;   /* Replaced between boot and the first ON. */
    ime_kkc_ensure();
    CHECK(level == 1 && !opened[2] && kkc_exact(P2V(small.phys), (const u8 *)"きょう", 9) > 0);
    con_grown = 0;
    ime_kkc_close(1);
    dic[4]++;
    ime_kkc_boot();
    CHECK(!level && !used && !opened[1]);
    ime_kkc_close(1);
    dic[4]--;
    for (int i = 0; i < 3; i++) {
        available = i == 0 ? 1553 : 1554;
        fail_pages = i == 1 ? 492 : i == 2 ? 38 : 0;
        ime_kkc_boot();
        CHECK(level == (i == 2 ? 2 : 1));
        ime_set_mode(IME_MODE_HIRAGANA);
        CHECK(level == (i == 2 ? 0 : 1));
        CHECK(used == (i == 2 ? 492 : 38));
        CHECK(!check_keys());
        ime_kkc_close(1);
        CHECK(!used && !opened[1]);
    }
    return 0;
}
#endif
