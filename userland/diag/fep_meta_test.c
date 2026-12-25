#include "os32api.h"
#include "rt/testresult.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SC_LEFT 0x3b
#define SC_RIGHT 0x3c
#define SC_DOWN 0x3d
#define SC_SPACE 0x34
#define SC_RETURN 0x1c
static KernelAPI *api;
static int passed, total;
static int check(const char *name, int ok)
{
    total++;
    passed += !!ok;
    printf("%s %s\n", ok ? "PASS" : "FAIL", name);
    return ok;
}

static int info_is(int key, const char *value)
{
    char buf[IME_DICT_INFO_CAP];
    int n = api->ime_dict_info(key, 0, buf, sizeof(buf));
    return n == (int)strlen(value) && !strcmp(buf, value);
}

static int take_key(int key, char *got, int cap)
{
    int c = api->ime_feed_key(key), n = 0;
    while (c > 0 && c < 256 && n < cap - 1) {
        got[n++] = (char)c;
        c = api->ime_feed_key(-1);
    }
    got[n] = 0;
    return c < 0 && n > 0;
}

static int candidate(const char *roman, int index, char *got, int cap)
{
    api->ime_set_mode(IME_MODE_OFF);
    api->ime_set_mode(IME_MODE_HIRAGANA);
    for (int i = 0; i < 32 && api->ime_feed_key(-1) >= 0; i++) {}
    api->ime_feed_key(27); /* Clear pre-existing kana before the test reading. */
    for (int i = 0; roman[i]; i++) api->ime_feed_key(roman[i]);
    for (int i = 0; i <= index; i++) api->ime_feed_key((SC_SPACE << 8) | ' ');
    return take_key((SC_RETURN << 8) | '\r', got, cap);
}

static int kana(const char *text)
{
    return !strcmp(text, "こう") || !strcmp(text, "コウ");
}

/* Committing a candidate learns it. Use an empty disposable user DB.
 * The list always ends with the two kana forms: they are not learned, and
 * a dictionary word may spell the same kana earlier in the list
 * (FEP_RENBUNSETSU: kkc_cands, section 9 R8). */
static int distinct_candidates(void)
{
    char seen[64][32];
    int last = 0; /* latest learned choice */
    for (int i = 0; i < 64; i++) {
        /* Earlier choices move to the front, leaving the next index intact. */
        if (!candidate("kou", i, seen[i], sizeof(seen[i]))) return 0;
        if (kana(seen[i])) continue;
        /* One step past the last candidate wraps to the latest choice. */
        for (int j = 0; j < i; j++)
            if (!strcmp(seen[i], seen[j])) return i > 2 && j == last;
        last = i;
    }
    return 0;
}

static void words(void)
{
    IME_UserEntry row;
    char got[32], first[32];
    const char *y = "おーえす", *word = "OS32";
    const char *ten = "あいうえおかきくけこ";
    const char *wide = "😀123456789012345678901234567";
    if (!check("empty test user DB", api->ime_user_list(NULL, &row, 1) == 0)) return;
    check("NULL", api->ime_user_add(NULL, word) == OS32_ERR_INVAL &&
          api->ime_user_add(y, NULL) == OS32_ERR_INVAL);
    check("empty", api->ime_user_add("", word) == OS32_ERR_INVAL &&
          api->ime_user_add(y, "") == OS32_ERR_INVAL);
    check("reading", api->ime_user_add("ア", word) == OS32_ERR_INVAL &&
          api->ime_user_add("あいうえおかきくけこさ", word) == OS32_ERR_INVAL);
    check("word bounds", api->ime_user_add(y, "12345678901234567890123456789012") == OS32_ERR_INVAL &&
          api->ime_user_add(y, "a\t") == OS32_ERR_INVAL &&
          api->ime_user_add(y, "\x7f") == OS32_ERR_INVAL);
    check("truncated UTF-8", api->ime_user_add("あ\xe3", word) == OS32_ERR_INVAL &&
          api->ime_user_add(y, "\xe3\x81") == OS32_ERR_INVAL);
    check("10 kana and 31 bytes outside CP932", api->ime_user_add(ten, wide) == 0 &&
          api->ime_user_list(ten, &row, 1) == 1 && !strcmp(row.kanji, wide) &&
          api->ime_user_delete(ten, wide) == 0);
    if (!check("suspend", api->ime_dict_suspend(1) == 0)) return;
    check("no learning DB", api->ime_user_add(y, word) == OS32_ERR_NOSYS);
    if (!check("resume", api->ime_dict_suspend(0) == 0)) return;
    /* Without the phrase table the exact reading 教派 is first (FEP_A_DESIGN E13). */
    OS32_Stat table;
    const char *kyouha = api->sys_stat("/db/kkc.con", &table) == 0 ? "今日は" : "教派";
    check("kyouha as a phrase", candidate("kyouha", 0, got, sizeof(got)) && !strcmp(got, kyouha));
    check("distinct, wrap and learned first", distinct_candidates());
    check("original first", candidate("o-esu", 0, first, sizeof(first)) && strcmp(first, word));
    check("register twice", api->ime_user_add(y, word) == 0 && api->ime_user_add(y, word) == 0 &&
          api->ime_user_list(y, &row, 1) == 1 && !strcmp(row.kanji, word) && row.freq == 2);
    check("registered first", candidate("o-esu", 0, got, sizeof(got)) && !strcmp(got, word));
    check("delete restores first", api->ime_user_delete(y, word) == 0 &&
          candidate("o-esu", 0, got, sizeof(got)) && !strcmp(got, first));
}

static int read_dictionary(void)
{
    static char buf[16384];
    const char *path = "/db/kkc.dic";
    OS32_Stat st;
    u32 bytes = 0;
    if (api->sys_stat(path, &st) < 0 || !st.st_size) {
        printf("FAIL stat or empty %s\n", path);
        return 1;
    }
    u32 start = api->get_tick();
    int fd = api->sys_open(path, KAPI_O_RDONLY);
    if (fd < 0) {
        printf("FAIL open %s (%d)\n", path, fd);
        return 1;
    }
    int n;
    while ((n = api->sys_read(fd, buf, sizeof(buf))) > 0)
        bytes += n;
    api->sys_close(fd);
    u32 ticks = api->get_tick() - start;
    if (n < 0 || bytes != st.st_size) {
        printf("FAIL read %s (%d) %u/%u bytes\n", path, n, (unsigned)bytes, (unsigned)st.st_size);
        return 1;
    }
    printf("%s %u bytes %u ticks (100 Hz)\n", path, (unsigned)bytes, (unsigned)ticks);
    return 0;
}

static void ren(void)
{
    static const struct { const char *roman, *expected; } cases[] = {
        {"kyouhaiitenkidesu", "今日はいい天気です"},
        {"watashihagakuseidesu", "私は学生です"},
        {"nihongowobenkyousuru", "日本語を勉強する"},
    };
    api->ime_set_mode(IME_MODE_OFF);
    u32 start = api->get_tick();
    api->ime_set_mode(IME_MODE_HIRAGANA);
    printf("ren on %u ticks (100 Hz)\n", (unsigned)(api->get_tick() - start));
    for (unsigned i = 0; i < sizeof(cases) / sizeof(cases[0]); i++) {
        char got[256];
        int ok = candidate(cases[i].roman, 0, got, sizeof(got));
        printf("ren %s -> %s\n", cases[i].roman, got);
        check(cases[i].roman, ok && !strcmp(got, cases[i].expected));
    }
    char first[256], rest[256];
    for (const char *p = cases[0].roman; *p; p++) api->ime_feed_key(*p);
    api->ime_feed_key((SC_SPACE << 8) | ' ');
    api->ime_feed_key(SC_LEFT << 8);
    api->ime_feed_key(SC_RIGHT << 8);
    check("resize/down", take_key(SC_DOWN << 8, first, sizeof(first)) && !strcmp(first, "今日は"));
    check("remaining", take_key((SC_RETURN << 8) | '\r', rest, sizeof(rest)) &&
          !strcmp(rest, "いい天気です"));
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    int mode;
    api = kapi;
    if (argc == 2 && !strcmp(argv[1], "read")) return read_dictionary();
    if (argc == 2 && !strcmp(argv[1], "ren")) {
        mode = api->ime_get_mode();
        ren();
        goto done;
    }
    if (argc > 2 || (argc == 2 && strcmp(argv[1], "words"))) {
        printf("usage: fep_meta_test [read|words|ren]\n");
        return 1;
    }
    mode = api->ime_get_mode();
    if (argc == 2) {
        words();
        goto done;
    }
    check("M only", api->ime_switch_dict(1) == 0 &&
          api->ime_switch_dict(0) == OS32_ERR_NOSYS &&
          api->ime_switch_dict(2) == OS32_ERR_NOSYS);
    check("KKD1", info_is(IME_DICT_INFO_VARIANT, "M") &&
          info_is(IME_DICT_INFO_DICT_ID, "mozc-oss") &&
          info_is(IME_DICT_INFO_FORMAT_VERSION, "1"));
done:
    api->ime_set_mode(mode);
    return os32_test_summary(api, "fep_meta_test", passed, total);
}
