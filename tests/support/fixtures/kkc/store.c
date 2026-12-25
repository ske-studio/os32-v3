/* Same dictionary and block failures as the key probe, with the real store. */
#define STORE_HOST
#include "host.c"
#include "ime_dict.c"
#include "../fail.h"

struct sqlite3_stmt {
    const char *rows[3];
    int index, fail;
};

int fep_conn_close(FepConn *c) { FAIL("unexpected-reopen"); }
int fep_conn_ready(FepConn *c) { return c->exact ? 0 : OS32_ERR_AGAIN; }
int sqlite3_reset(sqlite3_stmt *s) { s->index = 0; return SQLITE_OK; }
int sqlite3_bind_text(sqlite3_stmt *s, int i, const char *y, int n, SqliteDestructor d)
{
    return SQLITE_OK;
}
int sqlite3_bind_null(sqlite3_stmt *s, int i) { return SQLITE_OK; }
int sqlite3_step(sqlite3_stmt *s)
{
    if (s->fail && s->index == 1) return SQLITE_ERROR;
    return s->rows[s->index++] ? SQLITE_ROW : SQLITE_DONE;
}
const u8 *sqlite3_column_text(sqlite3_stmt *s, int col)
{
    return (const u8 *)s->rows[s->index - 1];
}
int sqlite3_column_int(sqlite3_stmt *s, int col) { return 0; }
void *kzalloc(u32 n) { FAIL("unexpected-long-word"); }
void kfree(void *p) { FAIL("unexpected-free"); }

int probe(void)
{
    sqlite3_stmt sys = { .rows = {"旧辞書"} };
    sqlite3_stmt usr = { .rows = {"登録語", "今日"} };
    FepStore s = { .system.exact = &sys, .user.exact = &usr };
    IME_Result base[IME_MAX_RESULTS], out[IME_MAX_RESULTS];
    const char *y = "きょう";
    missing = 2;
    ime_kkc_boot();
    ime_kkc_ensure();
    int n = fep_store_search(&s, y, base, IME_MAX_RESULTS);
    FAIL_IF(level != 1 || n < 2 || kstrcmp(base[0].kanji, "今日"), "exact-source");
    for (int i = 0; i < n; i++)
        FAIL_IF(!kstrcmp(base[i].kanji, "旧辞書"), "mixed-dictionaries");
    s.system.exact = NULL;
    s.user_enabled = 1;
    int m = fep_store_search(&s, y, out, IME_MAX_RESULTS);
    int merged = n < IME_MAX_RESULTS ? n + 1 : IME_MAX_RESULTS;
    FAIL_IF(m != merged || kstrcmp(out[0].kanji, "登録語"), "user-first");
    for (int i = 0; i + 1 < merged; i++)
        FAIL_IF(kstrcmp(out[i + 1].kanji, base[i].kanji), "user-duplicate");
    usr.fail = 1;
    FAIL_IF(fep_store_search(&s, y, out, IME_MAX_RESULTS) != n, "retry-count");
    for (int i = 0; i < n; i++)
        FAIL_IF(kstrcmp(out[i].kanji, base[i].kanji), "retry-dictionary");
    s.system.exact = &sys;
    s.user_enabled = 0;
    fail_read = 1;
    FAIL_IF(fep_store_search(&s, "わたし", out, 1) != 1 || level ||
            kstrcmp(out[0].kanji, "旧辞書"), "block-retry");
    FAIL_IF(fep_store_search(&s, y, out, 1) != 1 ||
            kstrcmp(out[0].kanji, "旧辞書"), "level-zero");
    return 0;
}
