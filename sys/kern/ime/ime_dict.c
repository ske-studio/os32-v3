/* User SQLite rows precede exact matches from kkc.dic. */
/* 辞書の種類と操作ごとの失敗の値は ABI の値のまま。 */
#define IME_DICT_ERR_USER_LIST     (-4)
#define IME_DICT_ERR_DELETE_PREPARE (-2)
#define IME_DICT_ERR_DELETE_EXEC   (-3)
#define IME_DICT_ERR_EXPORT_OPEN   (-2)
#define IME_DICT_ERR_EXPORT_PREPARE (-3)
#define IME_DICT_ERR_EXPORT_READ   (-4)
#define IME_DICT_ERR_EXPORT_WRITE  (-5)
#define IME_DICT_ERR_CLEAR         (-2)
#include "ime.h"
#include "kkc.h"
#include "../sqlite_engine.h"
#include "sqlite3.h"
#include "os32_sqlite_outer.h"
#include "vfs.h"
#include "utf8.h"
#include "kprintf.h"
#include "kstring.h"
#include "../mm/kmalloc.h"
#include "os32_kapi_shared.h"
#include "os32_sqlite_vfs.h"

#ifdef OS32_FEP_MODULE
#include "fep_imports.h"
#endif
static const char SQL_LEARN[] =
    "INSERT INTO dict_user (yomi, kanji, freq, last_ts) "
    "SELECT ?1, ?2, 1, CASE WHEN MAX(last_ts)>=9223372036854775807 "
    "THEN COUNT(*)+1 ELSE COALESCE(MAX(last_ts),0)+1 END FROM dict_user WHERE yomi=?1 "
    /* At saturation, compact older ranks in the same atomic write. The
     * number of earlier rows preserves ties and leaves the new rank highest. */
    "UNION ALL SELECT ?1, u.kanji, 0, (SELECT COUNT(*) FROM dict_user AS older "
    "WHERE older.yomi=?1 AND older.last_ts<u.last_ts) FROM dict_user AS u "
    "WHERE (SELECT MAX(last_ts) FROM dict_user WHERE yomi=?1)>=9223372036854775807 "
    "AND u.yomi=?1 AND u.kanji<>?2 "
    "ON CONFLICT(yomi, kanji) DO UPDATE SET "
    "freq = freq + excluded.freq, last_ts = excluded.last_ts";

static int is_ioerr(int rc) { return (rc & 0xFF) == SQLITE_IOERR; }

static int dict_learn_once(sqlite3_stmt *stmt, const char *yomi, const char *kanji)
{
    int rc;
    sqlite3_reset(stmt);
    rc = sqlite3_bind_text(stmt, 1, yomi, -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 2, kanji, -1, SQLITE_STATIC);
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    int reset_rc = sqlite3_reset(stmt);
    int y_rc = sqlite3_bind_null(stmt, 1);
    int k_rc = sqlite3_bind_null(stmt, 2);
    if (rc == SQLITE_DONE) {
        if (reset_rc != SQLITE_OK) rc = reset_rc;
        else if (y_rc != SQLITE_OK) rc = y_rc;
        else if (k_rc != SQLITE_OK) rc = k_rc;
    }
    return rc;
}

static void user_display_copy(char *out, const char *text, u32 cap)
{
    u32 n = text ? kstrlen(text) : 0;
    if (n >= cap) {
        n = cap - 1;
        while (n && UTF8_IS_CONT((u8)text[n])) n--;
    }
    if (n) kmemcpy(out, text, n);
    out[n] = '\0';
}

/* 一覧: 件数 / -4 = 読めなかった (部分的な一覧を成功にしない)。
 * prepare の失敗も -4 — 以前は 0 を返したので、ime コマンドが「学習なし」と
 * 区別できなかった (実装レビュー ラリー 2 の非 blocker) */
static int user_list_once(sqlite3 *db, const char *yomi_prefix,
                          IME_UserEntry *out, int max, int *io_error)
{
    sqlite3_stmt *stmt = NULL;
    int rc;
    int count = 0;
    const char *sql;

    *io_error = 0;
    if (yomi_prefix && yomi_prefix[0] != '\0') {
        sql = "SELECT yomi, kanji, freq FROM dict_user WHERE yomi >= ?1 AND yomi < ?1 || X'EFBFBF' ORDER BY freq DESC, yomi ASC LIMIT ?2";
    } else {
        sql = "SELECT yomi, kanji, freq FROM dict_user ORDER BY freq DESC, yomi ASC LIMIT ?2";
    }

    rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) goto finish;
    if (yomi_prefix && yomi_prefix[0] != '\0') {
        rc = sqlite3_bind_text(stmt, 1, yomi_prefix, (int)kstrlen(yomi_prefix), SQLITE_STATIC);
    }
    if (rc == SQLITE_OK) rc = sqlite3_bind_int(stmt, 2, max);
    if (rc != SQLITE_OK) goto finish;

    while (count < max && (rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        IME_UserEntry *e = &out[count];
        const char *y_text = (const char *)sqlite3_column_text(stmt, 0);
        const char *k_text = (const char *)sqlite3_column_text(stmt, 1);
        int freq = sqlite3_column_int(stmt, 2);
        kmemset(e, 0, sizeof(*e)); /* Also clear tails after a recovered partial read. */
        user_display_copy(e->yomi, y_text, sizeof(e->yomi));
        user_display_copy(e->kanji, k_text, sizeof(e->kanji));
        e->freq = freq;
        count++;
    }
    if (count == max && rc == SQLITE_ROW) rc = SQLITE_DONE;
finish:
    if (stmt) {
        int final_rc = sqlite3_finalize(stmt);
        if (rc == SQLITE_DONE && final_rc != SQLITE_OK) rc = final_rc;
    }
    if (rc != SQLITE_DONE) {
        *io_error = is_ioerr(rc);
        kprintf(ATTR_RED, "IME: user_list prepare failed / bind/step/finalize failed (rc=%d)\r\n", rc);
        return IME_DICT_ERR_USER_LIST;
    }
    return count;
}

static int user_delete_once(sqlite3 *db, const char *yomi,
                            const char *kanji, int *io_error)
{
    sqlite3_stmt *stmt = NULL;
    int rc;
    const char *sql;

    *io_error = 0;
    if (kanji && kanji[0] != '\0') {
        sql = "DELETE FROM dict_user WHERE yomi = ?1 AND kanji = ?2";
    } else {
        sql = "DELETE FROM dict_user WHERE yomi = ?1";
    }

    rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        *io_error = is_ioerr(sqlite3_extended_errcode(db));
        kprintf(ATTR_RED, "IME: user_delete prepare failed (rc=%d)\r\n", rc);
        return IME_DICT_ERR_DELETE_PREPARE;
    }

    rc = sqlite3_bind_text(stmt, 1, yomi, (int)kstrlen(yomi), SQLITE_STATIC);
    if (rc == SQLITE_OK && kanji && kanji[0] != '\0') {
        rc = sqlite3_bind_text(stmt, 2, kanji, (int)kstrlen(kanji), SQLITE_STATIC);
    }
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    int final_rc = sqlite3_finalize(stmt);
    if (rc == SQLITE_DONE && final_rc != SQLITE_OK) rc = final_rc;

    if (rc != SQLITE_DONE) {
        *io_error = is_ioerr(rc);
        kprintf(ATTR_RED, "IME: user_delete execute failed (rc=%d)\r\n", rc);
        return IME_DICT_ERR_DELETE_EXEC;
    }

    return 0;
}

static int user_export_once(sqlite3 *db, const char *path, int *io_error)
{
    sqlite3_stmt *stmt = NULL;
    int rc, step_rc, fd, result = 0;
    u32 len;
    const char *sql;
    char line[128];

    *io_error = 0;
    fd = vfs_open(path, KAPI_O_WRONLY | KAPI_O_CREAT | KAPI_O_TRUNC);
    if (fd < 0) {
        kprintf(ATTR_RED, "IME: export open failed: %s (fd=%d)\r\n", path, fd);
        return IME_DICT_ERR_EXPORT_OPEN;
    }

    sql = "SELECT yomi, kanji, freq FROM dict_user ORDER BY freq DESC, yomi ASC";
    rc = sqlite3_prepare_v2(db, sql, -1, &stmt, NULL);
    if (rc != SQLITE_OK) {
        *io_error = is_ioerr(sqlite3_extended_errcode(db));
        kprintf(ATTR_RED, "IME: export prepare failed (rc=%d)\r\n", rc);
        if (stmt) sqlite3_finalize(stmt);
        (void)vfs_close(fd);
        return IME_DICT_ERR_EXPORT_PREPARE;
    }

    while ((step_rc = sqlite3_step(stmt)) == SQLITE_ROW) {
        const char *y_text = (const char *)sqlite3_column_text(stmt, 0);
        const char *k_text = (const char *)sqlite3_column_text(stmt, 1);
        int freq = sqlite3_column_int(stmt, 2);

        if (!y_text || !k_text) continue;

        sqlite3_snprintf(sizeof(line), line, "%s,%s,%d\n", y_text, k_text, freq);
        len = (u32)kstrlen(line);
        if (vfs_write_fd(fd, line, len) != (int)len) {
            kprintf(ATTR_RED, "IME: export write failed: %s\r\n", path);
            result = IME_DICT_ERR_EXPORT_WRITE;
            break;
        }
    }
    if (result == 0 && step_rc != SQLITE_DONE) {
        *io_error = is_ioerr(step_rc);
        kprintf(ATTR_RED, "IME: export step failed (rc=%d)\r\n", step_rc);
        result = IME_DICT_ERR_EXPORT_READ;
    }

    int final_rc = sqlite3_finalize(stmt);
    if (!result && final_rc != SQLITE_OK) {
        *io_error = is_ioerr(final_rc);
        result = IME_DICT_ERR_EXPORT_READ;
    }
    vfs_close(fd); /* void API: no close status is exposed by VFS. */
    return result;
}

static const char USER_EXACT[] =
    "SELECT kanji,0,-10000-freq FROM dict_user WHERE yomi=?1 AND kanji IS NOT NULL "
    "ORDER BY last_ts DESC,COALESCE(freq,0) DESC,kanji LIMIT 32";

static int store_prepare(FepConn *c)
{
    const char *sql[] = { USER_EXACT, SQL_LEARN };
    void **slots[] = { &c->exact, &c->learn };
    for (int i = 0; i < 2; i++) {
        if (*slots[i]) continue;
        sqlite3_stmt *stmt = 0;
        int rc = sqlite3_prepare_v2(c->db, sql[i], -1, &stmt, 0);
        *slots[i] = stmt; /* Also retain partial prepare for close. */
        if (rc != SQLITE_OK) return OS32_ERR_IO;
    }
    return 0;
}

static int store_user_open(FepStore *s)
{
    int rc = fep_user_open(s);
    if (!rc) rc = store_prepare(&s->user);
    if (rc) {
        s->user_enabled = 0;
        int close_rc = fep_conn_close(&s->user);
        kprintf(ATTR_RED, "IME: learning disabled (rc=%d, close=%d)\r\n", rc, close_rc);
        if (close_rc) rc = close_rc;
    }
    return rc;
}

int fep_store_open(FepStore *s, const char *user_path)
{
    if (!s || !user_path) return OS32_ERR_INVAL;
    if (s->user.group.generation || s->user.db || s->user.isolated)
        return OS32_ERR_BUSY;
    if (!SQLITE_OUTER_READY(1)) return OS32_ERR_IO;
    /* Never truncate an invalid learning path into another file name. */
    if (kstrlen(user_path) >= sizeof(s->user.path)) {
        s->user_enabled = 0;
        s->user.path[0] = 0;
        kprintf(ATTR_RED, "IME: learning disabled (path rc=%d)\r\n", OS32_ERR_INVAL);
    } else {
        kstrncpy(s->user.path, user_path, sizeof(s->user.path));
    }
    (void)store_user_open(s); /* Learning failure does not disable conversion. */
    return 0;
}

int fep_store_close(FepStore *s)
{
    if (!s) return OS32_ERR_INVAL;
    s->user_enabled = 0;
    return fep_conn_close(&s->user);
}

u32 fep_store_live_connections(const FepStore *s)
{
    return s && s->user.group.generation != 0;
}

static int store_recover(FepStore *s)
{
    FepConn *c = &s->user;
    char path[OS32_MAX_PATH], journal[OS32_MAX_PATH];
    OS32_Stat st;
    if (!c->db || c->isolated || !c->path[0]) return 0;
    int ready = fep_conn_ready(c);
    int stale = ready == OS32_ERR_STALE;
    if (ready && !stale) return 0;
    if (!stale && c->io_retried) return 0;
    if (kstrlen(c->path) + sizeof(FEP_USER_JOURNAL_SUFFIX) > sizeof(journal)) return 0;
    kstrncpy(path, c->path, sizeof(path));
    kstrncpy(journal, path, sizeof(journal));
    kstrncat(journal, FEP_USER_JOURNAL_SUFFIX, sizeof(journal));
    s->user_enabled = 0;
    if (fep_conn_close(c)) return 0;
    int rc = vfs_stat(journal, &st);
    if (rc != OS32_ERR_NOTFOUND && !(rc == 0 && st.st_size == 0)) {
        kprintf(ATTR_RED, "IME: %s remains (rc=%d), connection disabled\r\n", journal, rc);
        return 0;
    }
    if (store_user_open(s)) return 0;
    c->io_retried = stale ? 0 : 1;
    return 1;
}

static int store_ready(FepStore *s)
{
    if (!s->user_enabled) return 0;
    FepConn *c = &s->user;
    int rc = fep_conn_ready(c);
    if (rc == OS32_ERR_STALE) return store_recover(s);
    return rc == 0;
}

static int store_duplicate(const IME_Result *out, char **full, int count, const char *text)
{
    for (int i = 0; i < count; i++)
        if (!kstrcmp(full[i] ? full[i] : out[i].kanji, text)) return 1;
    return 0;
}

static int store_search_once(FepStore *s, const char *yomi, IME_Result *out,
                             int max, int use_user, Kkc *k, int words, int *failed)
{
    sqlite3_stmt *stmt = use_user ? s->user.exact : NULL;
    char *full[IME_MAX_RESULTS] = {0};
    int count = 0, len = (int)kstrlen(yomi);
    int state = SQLITE_DONE;
    *failed = 0;
    if (stmt) {
        state = sqlite3_reset(stmt);
        if (state == SQLITE_OK) state = sqlite3_bind_text(stmt, 1, yomi, len, SQLITE_STATIC);
        if (state == SQLITE_OK) state = sqlite3_step(stmt);
    }
    while (count < max && state == SQLITE_ROW) {
        const char *text = (const char *)sqlite3_column_text(stmt, 0);
        if (text) {
            if (!store_duplicate(out, full, count, text)) {
                IME_Result *r = &out[count];
                u32 n = kstrlen(text);
                if (n >= sizeof(r->kanji)) {
                    full[count] = kzalloc(n + 1);
                    if (!full[count]) { *failed = 3; break; }
                    kmemcpy(full[count], text, n + 1);
                    n = sizeof(r->kanji) - 1;
                }
                kmemcpy(r->kanji, text, n); r->kanji[n] = 0;
                user_display_copy(r->yomi, yomi, sizeof(r->yomi));
                r->pos_id = (u16)sqlite3_column_int(stmt, 1);
                r->cost = (u16)sqlite3_column_int(stmt, 2);
                count++;
            }
        }
        if (count == max) break;
        state = sqlite3_step(stmt);
    }
    if (state != SQLITE_DONE && state != SQLITE_ROW) *failed = is_ioerr(state) ? 2 : 4;
    for (int i = 0; !*failed && i < words && count < max; i++) {
        IME_Result *r = &out[count];
        if (kkc_text(k, i, r->kanji, sizeof(r->kanji)) <= 0) break;
        if (store_duplicate(out, full, count, r->kanji)) continue;
        user_display_copy(r->yomi, yomi, sizeof(r->yomi));
        r->pos_id = r->cost = 0;
        count++;
    }
    for (int i = 0; i < IME_MAX_RESULTS; i++) if (full[i]) kfree(full[i]);
    if (stmt) {
        int reset = sqlite3_reset(stmt);
        int clear = sqlite3_bind_null(stmt, 1);
        if (reset != SQLITE_OK || clear != SQLITE_OK) {
            int rc = reset != SQLITE_OK ? reset : clear;
            *failed = is_ioerr(rc) ? 2 : 4;
        }
    }
    return *failed ? 0 : count;
}

int fep_store_search(FepStore *s, const char *yomi, IME_Result *out, int max)
{
    if (!s || !yomi || !yomi[0] || !out || max <= 0) return 0;
    if (max > IME_MAX_RESULTS) max = IME_MAX_RESULTS;
    /* Resolve block I/O before borrowing yomi for the user cursor. */
    Kkc *k = ime_kkc_dictionary();
    int words = k ? kkc_exact(k, (const u8 *)yomi, kstrlen(yomi)) : 0;
    if (words == KKC_E_IO) k = NULL;
    int user = store_ready(s), failed;
    int n = store_search_once(s, yomi, out, max, user, k, words, &failed);
    if (failed == 2 || failed == 4) {
        /* Discard the entire partial merge, not just the last user row. */
        if (failed == 2) (void)store_recover(s);
        user = 0;
        n = store_search_once(s, yomi, out, max, 0, k, words, &failed);
    }
    if (!failed) {
        if (user && s->user_enabled) s->user.io_retried = 0;
    }
    return n;
}

int fep_store_user_add(FepStore *s, const char *yomi, const char *kanji)
{
    if (!s || !yomi || !kanji) return OS32_ERR_INVAL;
    if (!store_ready(s) || !s->user.learn) return OS32_ERR_NOSYS;
    int rc = dict_learn_once(s->user.learn, yomi, kanji);
    if (is_ioerr(rc) && store_recover(s))
        rc = dict_learn_once(s->user.learn, yomi, kanji);
    if (rc == SQLITE_DONE) s->user.io_retried = 0;
    else kprintf(ATTR_RED, "IME: Learn failed (rc=%d)\r\n", rc);
    return rc == SQLITE_DONE ? 0 : OS32_ERR_IO;
}

int fep_store_user_scan(FepStore *s, const char *kana,
                        int (*row)(void *, const char *, const char *), void *ctx)
{
    static const char sql[] = "SELECT yomi,kanji FROM dict_user WHERE instr(?1,yomi)>0 "
                              "ORDER BY last_ts DESC LIMIT 128";
    if (!s || !kana || !row || !store_ready(s)) return -1;
    sqlite3_stmt *stmt = NULL;
    int rc = sqlite3_prepare_v2(s->user.db, sql, -1, &stmt, NULL);
    if (rc == SQLITE_OK) rc = sqlite3_bind_text(stmt, 1, kana, -1, SQLITE_STATIC);
    int n = 0;
    if (rc == SQLITE_OK) rc = sqlite3_step(stmt);
    while (rc == SQLITE_ROW) {
        const char *y = (const char *)sqlite3_column_text(stmt, 0);
        const char *k = (const char *)sqlite3_column_text(stmt, 1);
        if (!y || !k || row(ctx, y, k) < 0) break;
        n++;
        rc = sqlite3_step(stmt);
    }
    sqlite3_finalize(stmt);
    return rc == SQLITE_DONE || rc == SQLITE_ROW ? n : -1;
}

void fep_store_learn(FepStore *s, const char *yomi, const char *kanji)
{
    (void)fep_store_user_add(s, yomi, kanji);
}

int fep_store_user_list(FepStore *s, const char *prefix, IME_UserEntry *out, int max)
{
    int io_error = 0;
    if (!s || !out || max <= 0 || max > IME_USER_LIST_MAX || !store_ready(s)) return -1;
    int n = user_list_once(s->user.db, prefix, out, max, &io_error);
    if (io_error && store_recover(s))
        n = user_list_once(s->user.db, prefix, out, max, &io_error);
    if (n >= 0) s->user.io_retried = 0;
    return n;
}

int fep_store_user_delete(FepStore *s, const char *yomi, const char *kanji)
{
    int io_error = 0;
    if (!s || !yomi || !yomi[0] || !store_ready(s)) return -1;
    int rc = user_delete_once(s->user.db, yomi, kanji, &io_error);
    if (io_error && store_recover(s))
        rc = user_delete_once(s->user.db, yomi, kanji, &io_error);
    if (!rc) s->user.io_retried = 0;
    return rc;
}

int fep_store_user_export(FepStore *s, const char *path)
{
    int io_error = 0;
    if (!s || !path || !path[0] || !store_ready(s)) return -1;
    int rc = user_export_once(s->user.db, path, &io_error);
    if (io_error && store_recover(s))
        rc = user_export_once(s->user.db, path, &io_error);
    if (!rc) s->user.io_retried = 0;
    return rc;
}

int fep_store_user_clear(FepStore *s)
{
    if (!s || !store_ready(s)) return -1;
    int rc = sqlite3_exec(s->user.db, "DELETE FROM dict_user;", 0, 0, 0);
    if (is_ioerr(rc) && store_recover(s))
        rc = sqlite3_exec(s->user.db, "DELETE FROM dict_user;", 0, 0, 0);
    if (rc != SQLITE_OK) return IME_DICT_ERR_CLEAR;
    s->user.io_retried = 0;
    return 0;
}
