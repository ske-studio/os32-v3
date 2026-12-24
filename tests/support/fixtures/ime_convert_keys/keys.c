#include "ime.h"
#include "kbd.h"
#include "kstring.h"
#include "utf8.h"
#include "tests/support/fixtures/fail.h"

static IME_State g_ime;
static int services_public = 1;
static void preedit_draw(void) {}
static int loading;
static void preedit_loading(void) { loading++; }
static void preedit_clear(void) {}
static void candlist_save(void) {}
static void candlist_clear(void) {}
static void tvram_set_scroll_reserve(int n) {}
static int mods, learns;
static int input_shift_state(void) { return mods; }
static int ime_take_cancel(void) { return 0; }
static void ime_publish_state(void) {}
int ime_dict_boot(void) { return 0; }
#define kprintf(...) ((void)0)
static char learned_y[IME_KANA_CAP], learned_k[IME_COMMIT_CAP];
void fep_store_learn(FepStore *s, const char *y, const char *k)
{
    learns++;
    kstrcpy(learned_y, y);
    kstrcpy(learned_k, k);
}

static int scans;
int fep_store_user_scan(FepStore *s, const char *kana,
                        int (*row)(void *, const char *, const char *), void *ctx)
{
    scans++;
    return row(ctx, "あ", "亜");
}

int fep_store_search(FepStore *s, const char *y, IME_Result *out, int max)
{
    const char *word = !kstrcmp(y, "きょう") ? "今日" : !kstrcmp(y, "がつ") ? "月" : 0;
    if (!word) return 0;
    kstrcpy(out->yomi, y);
    kstrcpy(out->kanji, word);
    return 1;
}

#include "ime_commit_take.inc"
#include "ime_convert.inc"
#include "ime_delivery.inc"
#include "ime_cui_process.inc"
#include "feed.inc"

/* Drive the actual dictionary facade with the three caller contexts. */
#include "redir_access.h"
#include "vfs.h"
#include "sqlite_engine.h"
#define IME_DICT_LARGE 2
static unsigned int irq_save(void) { return 0; }
static void irq_restore(unsigned int flags) { (void)flags; }
static void ring3_fault_kill(void) {}
static int managed, user, copies, adds, refuse_copy;
int ring3_call_from_user(void) { return user; }
int caller_access_get(struct caller_access *c)
{
    c->origin = user ? CALLER_USER : CALLER_TRUSTED;
    return managed;
}
int copy_caller_cstr(const struct caller_access *c, const char *src, char *dst, u32 cap)
{
    copies++;
    if (refuse_copy || c->origin != (user ? CALLER_USER : CALLER_TRUSTED)) return 0;
    for (u32 i = 0; i < cap; i++) {
        dst[i] = src[i];
        if (!dst[i]) return 1;
    }
    return 0;
}
int sqlite_engine_available(int public_only) { return 1; }
int fep_store_user_add(FepStore *s, const char *y, const char *k)
{
    if (kstrcmp(y, "あ") || kstrcmp(k, "語")) return OS32_ERR_IO;
    adds++;
    return 0;
}
#include "ime_dict_api.inc"

static int facade_tests(void)
{
    for (int context = 0; context < 3; context++) {
        user = context == 0;
        managed = context != 2;
        copies = adds = 0;
        if (ime_user_add_facade("あ", "語") || adds != 1 || copies != (managed ? 2 : 0))
            return 50 + context;
        if (ime_user_add_facade("あ", "12345678901234567890123456789012") != OS32_ERR_INVAL || adds != 1)
            return 53;
    }
    user = managed = 1;
    refuse_copy = 1;
    if (ime_user_add_facade("あ", "語") != OS32_ERR_INVAL) return 54;
    managed = 0;
    if (ime_user_add_facade("あ", "語") != OS32_ERR_INVAL) return 55;
    refuse_copy = 0;
    return 0;
}

static int gui;
static int send_key(int key, const char *expected)
{
    int byte = gui ? ime_feed_key(key) : ime_cui_process(key);
    while (*expected) {
        if (byte != (u8)*expected++) return 0;
        byte = gui ? ime_feed_key(-1) : ime_delivery_take();
    }
    return byte == -1;
}

static int type_keys(const char *keys)
{
    while (*keys) {
        int c = *keys++;
        if (!send_key(((c == ' ' ? KEY_SPACE : 0x1d) << 8) | c, "")) return 0;
    }
    return 1;
}

static int key(int scan)
{
    return send_key(scan << 8, "");
}

static int post_tests(void)
{
    const int keys[] = {KEY_F6, KEY_NFER, KEY_F7, KEY_F8, KEY_F10};
    const char *forms[] = {"きょう", "きょう", "キョウ", "ｷｮｳ", "kyou"};
    int enter = KEY_RETURN << 8 | 13;
    int pass[] = {KEY_F6 << 8, KEY_F7 << 8, KEY_F8 << 8, KEY_F9 << 8, KEY_F10 << 8,
                  KEY_XFER << 8, KEY_NFER << 8, KEY_SPACE << 8 | ' ', enter,
                  KEY_BS << 8, ASCII_ESC};
    for (unsigned i = 0; i < sizeof(pass) / sizeof(pass[0]); i++)
        if ((gui ? ime_feed_key(pass[i]) : ime_cui_process(pass[i])) != pass[i]) return 10;

    int learned = learns;
    const int modifiers[] = {SHIFT_SHIFT, SHIFT_CTRL};
    for (unsigned m = 0; m < sizeof(modifiers) / sizeof(modifiers[0]); m++) {
        mods = modifiers[m];
        for (int state = IME_ST_INPUT; state <= IME_ST_POST; state++) {
            for (unsigned i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
                if (!type_keys("kyou")) return 11;
                if (state == IME_ST_POST) {
                    if (!key(KEY_F7)) return 12;
                } else {
                    for (int j = 0; j < state; j++)
                        if (!key(KEY_XFER)) return 13;
                }
                if (g_ime.state != state || !key(KEY_F9) || g_ime.state != state ||
                    !key(keys[i]) || g_ime.state != IME_ST_POST ||
                    !send_key(enter, forms[i]) || learns != learned) return 14;
            }
        }
    }
    mods = 0;
    if (!type_keys("kya") || !key(KEY_BS) || !key(KEY_F10) || !send_key(enter, "kya")) return 15;
    if (!type_keys("sky") || !key(KEY_BS) || !type_keys("i") || !key(KEY_F10) || !send_key(enter, "ski")) return 40;
    if (!type_keys("sky") || !key(KEY_BS) || !key(KEY_F10) || !send_key(enter, "sk")) return 41;
    if (!type_keys("my") || !key(KEY_F10) || !key(KEY_SPACE) || !send_key(enter, "my")) return 42;
    if (!type_keys("ttank") || !key(KEY_BS) || !key(KEY_F10) || !send_key(enter, "ttan")) return 16;
    if (!type_keys("kyouha ") || !send_key(enter, "今日") || !key(KEY_F10) ||
        !send_key(enter, "ha")) return 17;
    if (!type_keys("kyou") || !key(KEY_F7) || !send_key(ASCII_ESC, "") ||
        g_ime.state != IME_ST_INPUT || !key(KEY_F8) || !key(KEY_BS) ||
        !send_key(enter, "きょう")) return 18;
    if (!type_keys("kyou") || !key(KEY_F7) || !type_keys(" ") ||
        !key(KEY_SPACE) || !key(KEY_XFER) || !key(KEY_XFER) ||
        !key(KEY_BS) || !send_key(ASCII_ESC, "") || !key(KEY_F8) ||
        !key(KEY_XFER) || !send_key(enter, "今日")) return 19;
    if (!type_keys("an") || !key(KEY_F7) || !send_key('h', "アン") ||
        !type_keys("a") || !send_key(enter, "は")) return 20;
    if (!type_keys("ky") || !key(KEY_F10) || !send_key('1', "ky1")) return 21;
    if (!type_keys("aka") || !key(KEY_F7)) return 22;
    if (gui) {
        ime_toggle();
        if (!send_key(-1, "アカ")) return 23;
    } else {
        mods = SHIFT_SHIFT;
        if (!send_key(KEY_SPACE << 8 | ' ', "アカ")) return 24;
        mods = 0;
    }
    if (g_ime.mode != IME_MODE_OFF) return 25;
    ime_toggle();
    if (!type_keys("ka") || !key(KEY_F7)) return 26;
    ime_set_mode(IME_MODE_KATAKANA);
    if (g_ime.state != IME_ST_INPUT || !key(KEY_F6) || !send_key(enter, "か")) return 27;
    ime_set_mode(IME_MODE_HIRAGANA);
    for (int stop = 0; stop <= 1; stop++) {
        if (!type_keys("ga") || !key(KEY_F8)) return 28;
        if (stop && gui) {
            if (!key(KEY_STOP)) return 29;
        } else {
            ime_cancel_input();
        }
        if (!type_keys("na") || !key(KEY_F10) || !send_key(enter, "na")) return 30;
    }
    for (int i = 0; i < 127; i++)
        if (!send_key('5', "5")) return 31;
    if (!type_keys("a")) return 32;
    char digits[126];
    digits[0] = 'a';
    for (int i = 1; i <= 124; i++) {
        digits[i] = '5';
        digits[i + 1] = 0;
        if (!type_keys("5")) return 33;
        if (i == 45 && (!key(KEY_F10) || kstrcmp(g_ime.post_buf, digits) || !key(KEY_BS))) return 34;
    }
    if (!key(KEY_F10) || kstrcmp(g_ime.post_buf, digits) || !key(KEY_BS) ||
        !type_keys("5") || !key(KEY_F10) || g_ime.state != IME_ST_INPUT ||
        !send_key(ASCII_ESC, "")) return 35;
    for (int i = 0; i < 128; i++)
        if (!type_keys(i % 2 ? "x" : "q")) return 38;
    if (!key(KEY_F10) || g_ime.state != IME_ST_INPUT || !send_key(ASCII_ESC, "")) return 39;
    char voiced[133];
    voiced[0] = 0;
    for (int i = 0; i < 22; i++) {
        if (!type_keys("ga")) return 36;
        kstrcpy(voiced + 6 * i, "ｶﾞ");
    }
    if (!key(KEY_F8) || !send_key(enter, voiced)) return 37;
    return 0;
}

static void ctrl_c_tests(void)
{
    const int ctrl_c = (1 << 17) | (0x2B << 8);
    const char *readings[] = {"k", "kyou", "kyou ", "kyou "};
    for (unsigned i = 0; i < sizeof(readings) / sizeof(readings[0]); i++) {
        FAIL_IF(!type_keys(readings[i]), "Ctrl+C setup");
        if (i == 3) FAIL_IF(!key(KEY_XFER), "Ctrl+C setup");
        if (i >= 2)
            FAIL_IF(g_ime.state != (i == 2 ? IME_ST_CONVERT : IME_ST_CANDLIST),
                    "Ctrl+C setup");
        int learned = learns;
        int ch = i % 2 ? 'C' : 3;
        FAIL_IF(ime_feed_key(ctrl_c | ch) != -1 ||
                g_ime.kana_len || g_ime.rk.preedit[0] || g_ime.converting ||
                g_ime.state != IME_ST_INPUT || learns != learned ||
                ime_feed_key(-1) != -1, "Ctrl+C did not cancel composition");
        FAIL_IF(ime_feed_key(ctrl_c | ch) != ((0x2B << 8) | ch),
                "Ctrl+C did not pass without composition");
    }
    FAIL_IF(!type_keys("kyou"), "Ctrl+C setup");
    FAIL_IF(ime_feed_key((1 << 17) | (0x37 << 8) | 3) != ((0x37 << 8) | 3) ||
            !g_ime.kana_len, "ROLL DOWN cancelled composition");
    ime_cancel_input();
    FAIL_IF(ime_feed_key((0x2B << 8) | 'c') != -1 ||
            !g_ime.rk.preedit[0], "plain C did not compose");
    ime_cancel_input();
}

int check_keys(void)
{
    int facade = facade_tests();
    if (facade) return facade;
    for (gui = 0; gui <= 1; gui++) {
        g_ime.mode = IME_MODE_HIRAGANA;
        g_ime.state = IME_ST_INPUT;
        g_ime.per_page = 9;
        if (gui) ctrl_c_tests();
        int rc = post_tests();
        if (rc) return rc;
        if (!type_keys("kyou ") || !send_key(0x22 << 8 | 'h', "今日")) return 1;
        if (!type_keys("a") || kstrcmp(g_ime.kana_buf, "は") ||
            !send_key(KEY_RETURN << 8 | 13, "は")) return 2;
        if (!type_keys("kyou ") || !send_key('.', "今日。")) return 3;
        if (!type_keys("kyou ") || !send_key('1', "今日1") || !send_key('0', "0") || !type_keys("gatsu ") ||
            !send_key(KEY_RETURN << 8 | 13, "月")) return 4;
        if (!type_keys("kyouha ") || !send_key('.', "今日") ||
            !send_key(KEY_RETURN << 8 | 13, "は。")) return 5;
    }
    return 0;
}

#ifndef KKC_HOST
int kkc_head(const Kkc *k, u32 i, char *y, u32 a, char *s, u32 b) { return KKC_E_ARG; }
int kkc_add_word(Kkc *k, const u8 *y, u32 a, const u8 *s, u32 b) { return 0; }
int ime_kkc_pending(void) { return 0; }
void ime_kkc_ensure(void) {}
Kkc *ime_kkc_active(void) { return NULL; }
int kkc_feed(Kkc *k, const u8 *s, u32 n) { return KKC_E_ARG; }
int kkc_convert(Kkc *k, const u8 *cut, KkcSeg *out, u32 max) { return KKC_E_ARG; }
int kkc_cands(Kkc *k, u32 i) { return KKC_E_ARG; }
int kkc_text(const Kkc *k, u32 i, char *out, u32 n) { return KKC_E_ARG; }
int probe(void) { return check_keys(); }
#endif
