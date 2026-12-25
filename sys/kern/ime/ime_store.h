/* DICT_META_DESIGN §§2,3,5,6: private core/FEP contract, freestanding GNU11.
 * No SQLite handle crosses KAPI. No entry here yields or calls back into IME.
 * Implementations/import registration belong to the following component stages.
 */
#ifndef OS32_IME_STORE_H
#define OS32_IME_STORE_H

#include "types.h"
#include "os32_kapi_shared.h"
#include "vfs.h"
#include "../../../lib/sqlite3/os32_sqlite_vfs.h"

#define FEP_DICT_FORMAT_VERSION 1u
#define FEP_DICT_POS_VERSION 1u
#define FEP_DICT_PAGE_SIZE 1024u
#define FEP_USER_CACHE_PAGES 8u
#define FEP_KKC_ID "mozc-oss"
#define FEP_DICT_ID "ipadic-2.7.0"
#define FEP_USER_PATH "/etc/fep_user.db"
#define FEP_USER_DIR "/etc/"
#define FEP_USER_JOURNAL_SUFFIX "-journal"

typedef struct {
    void *db, *exact, *learn;
    Os32SqliteGroup group;
    char path[OS32_MAX_PATH];
    int isolated, io_retried;
} FepConn;

typedef struct {
    FepConn user;
    int user_enabled;
} FepStore;

/* Define store types before ime.h: IME_State owns a store by value. */
#include "ime.h"

/* New store calls: 0 success, negative OS32_ERR_*; never raw SQLite rc.
 * INVAL: arguments/header/meta incompatibility, IO: SQL/read/partial creation,
 * NOTFOUND: missing file/key, STALE: invalidated FD, BUSY: isolated teardown,
 * ROFS: unwritable user DB.
 * Existing ime_user_* operation-specific error numbers remain unchanged.
 * Init once with {0}; never zero/reuse an isolated connection. Close order:
 * group_begin_close -> finalize all statements -> close -> group_finish.
 */
/* Same saved boot snapshot; default path if no setting, no settings re-open.
 * Core only copies: no path validation. Capacity overflow returns OS32_ERR_INVAL;
 * missing DB/table/row uses the default; other read failures return OS32_ERR_IO. Only fep_user_open (D) checks
 * the normalized /etc direct-child restriction. */
int fep_boot_user_path_get(char *out, u32 capacity);
int fep_store_open(FepStore *s, const char *user_path);
int fep_user_open(FepStore *s);
/* user.path is copied before fep_user_open; absent file is created atomically.
 * Custom user_path: normalized /etc direct child, including NUL and journal
 * suffix within OS32_MAX_PATH. Failure disables learning, preserves conversion,
 * retains the file and returns the reason. Store open still succeeds.
 */
int fep_conn_close(FepConn *conn);
/* A: 0 when usable; INVAL for NULL, AGAIN without db, BUSY if isolated,
 * IO if engine/FD unavailable, STALE before any SQL. I owns reopen/recovery. */
int fep_conn_ready(FepConn *conn);
int fep_store_close(FepStore *s); /* Preserve isolation. */
u32 fep_store_live_connections(const FepStore *s); /* Actual live groups, 0..1. */

/* I owns search/admin routing. Results retain IME_MAX_RESULTS and the old
 * LIMIT-before-dedup semantics. User cursor failure restarts system alone.
 */
int fep_store_search(FepStore *s, const char *yomi, IME_Result *out, int max);
int fep_store_user_scan(FepStore *s, const char *kana,
                        int (*row)(void *, const char *, const char *), void *ctx);

void fep_store_learn(FepStore *s, const char *yomi, const char *kanji);
int fep_store_user_list(FepStore *s, const char *prefix, IME_UserEntry *out, int max);
int fep_store_user_add(FepStore *s, const char *yomi, const char *kanji);
int fep_store_user_delete(FepStore *s, const char *yomi, const char *kanji);
int fep_store_user_export(FepStore *s, const char *path);
int fep_store_user_clear(FepStore *s);

/* F owns this userland pure-function implementation in hsync_protect.inc.
 * Signature shared here for the contract test; hsync need not include the
 * kernel types above. Copy normalized /etc direct-child path, 0 on success,
 * OS32_ERR_INVAL on invalid/overlong path. Default name stays protected.
 */
int hsp_set_fep_user_path(const char *absolute_path);

#endif /* OS32_IME_STORE_H */
