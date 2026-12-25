#define OS32_SQLITE_OUTER_IMPL
#include "fep_boot.h"
#include "sqlite_engine.h"
#include "ime/ime_store.h"
#include "ime/fep_module.h"
#include "config.h"
#include "kprintf.h"
#include "kstring.h"
#include "../../lib/sqlite3/generated/sqlite_facade.h"

extern volatile u32 tick_count;

static int boot_user_rc = OS32_ERR_AGAIN;
static char boot_user_path[OS32_MAX_PATH];

void fep_boot_user_path_set(const char *path)
{
    kstrncpy(boot_user_path, path, sizeof(boot_user_path));
}

void fep_boot_user_rc_set(int rc)
{
    boot_user_rc = rc;
}

static void fep_boot_invalidate(void)
{
    fep_boot_user_rc_set(OS32_ERR_AGAIN);
}

int fep_boot_user_path_get(char *out, u32 capacity)
{
    if (!out || !capacity) return OS32_ERR_INVAL;
    if (boot_user_rc) return boot_user_rc;
    u32 n = kstrlen(boot_user_path);
    if (n >= capacity) return OS32_ERR_INVAL;
    kmemcpy(out, boot_user_path, n + 1);
    return 0;
}

/* Missing/unreadable reserve settings retain the learning default. The user
 * path snapshot retains its read error so learning can report that failure. */
static int services_settings(int *reserve)
{
    Os32SqliteGroup group;
    sqlite3 *db = 0;
    sqlite3_stmt *stmt = 0;
    boot_user_rc = 0;
    fep_boot_user_path_set(FEP_USER_PATH);
    int rc = os32_sqlite_outer_group_acquire(OS32_SQLITE_RESIDENT, 0, &group);
    if (rc) { boot_user_rc = OS32_ERR_IO; return rc; }
    rc = os32_sqlite_outer_group_open(&group, SYS_SETTINGS_DB, SQLITE_OPEN_READONLY, &db);
    int has_settings = 0;
    if (rc) {
        OS32_Stat st;
        rc = vfs_stat(SYS_SETTINGS_DB, &st) == VFS_ERR_NOTFOUND ? 0 : OS32_ERR_IO;
    } else {
        rc = os32_sqlite_prepare_v2(db,
            "SELECT 1 FROM sqlite_master WHERE type='table' AND name='settings'",
            -1, &stmt, 0);
        if (!rc) {
            int step = os32_sqlite_step(stmt);
            if (step == SQLITE_ROW) has_settings = 1;
            else if (step != SQLITE_DONE) rc = OS32_ERR_IO;
        }
        if (os32_sqlite_finalize(stmt)) rc = OS32_ERR_IO;
        stmt = 0;
    }
    if (!rc && has_settings && !os32_sqlite_prepare_v2(db,
            "SELECT ival FROM settings WHERE scope='system' AND key='fep_mem_reserve_kb' AND type=0",
            -1, &stmt, 0) && os32_sqlite_step(stmt) == SQLITE_ROW) {
        int kb = os32_sqlite_column_int(stmt, 0);
        if (kb < OS32_SQLITE_FEP_RESERVE_MIN / (int)KIB) {
            kprintf(KLOG_ATTR, "[services] fep_mem_reserve_kb below minimum: %d; using %d KiB\n",
                    kb, OS32_SQLITE_FEP_RESERVE_MIN / (int)KIB);
            *reserve = OS32_SQLITE_FEP_RESERVE_MIN;
        } else {
            *reserve = kb <= (int)(0x7fffffffu / KIB) ? kb * (int)KIB : -1;
        }
    }
    if (stmt) { (void)os32_sqlite_finalize(stmt); stmt = 0; }
    if (!rc && has_settings) rc = os32_sqlite_prepare_v2(db,
        "SELECT tval FROM settings WHERE scope='system' AND key='fep_user_dict_path' AND type=1",
        -1, &stmt, 0);
    if (!rc && has_settings) {
        int step = os32_sqlite_step(stmt);
        if (step == SQLITE_ROW) {
            const char *text = (const char *)os32_sqlite_column_text(stmt, 0);
            int bytes = os32_sqlite_column_bytes(stmt, 0);
            if (!text || bytes < 0 || (u32)bytes >= sizeof(boot_user_path) ||
                kstrlen(text) != (u32)bytes) rc = OS32_ERR_INVAL;
            else fep_boot_user_path_set(text);
        } else if (step != SQLITE_DONE) rc = OS32_ERR_IO;
    }
    if (stmt && os32_sqlite_finalize(stmt)) rc = OS32_ERR_IO;
    fep_boot_user_rc_set(rc > 0 ? OS32_ERR_IO : rc);
    rc = os32_sqlite_outer_group_begin_close(&group);
    if (rc) return rc;
    rc = services_boot_fault == SERVICES_FAULT_SETTINGS_CLOSE ? SQLITE_BUSY
         : db ? os32_sqlite_close(db) : SQLITE_OK;
    return os32_sqlite_outer_group_finish(&group, rc);
}

int fep_boot_start(const struct module_handle *sqlite, int *budget)
{
    int reserve = OS32_SQLITE_FEP_RESERVE;
    int rc = services_settings(&reserve);
    *budget = reserve;
    if (!rc) rc = os32_sqlite_outer_boot_check(0, 0);
    if (rc) return sqlite ? rc : MODULE_ISOLATED;
    if (sqlite) services_stage = SERVICES_SETTINGS_CLOSED;
    kprintf(KLOG_ATTR, "[services] SETTINGS_CLOSED tick=%u\n", tick_count);
    if (services_boot_fault == SERVICES_FAULT_RESERVE) reserve = SQLITE_MODULE_POOL_SIZE;
    *budget = reserve;
    rc = os32_sqlite_outer_boot_check(0, reserve);
    if (rc) return rc;
    rc = fep_module_load_after_sql(sqlite);
    kprintf(KLOG_ATTR, "[IME] boot dictionary rc=%d\n", rc);
    if (rc) return rc;
    if (sqlite) services_stage = SERVICES_FEP_INTERNAL_READY;
    kprintf(KLOG_ATTR, "[services] FEP_INTERNAL_READY tick=%u\n", tick_count);
    rc = os32_sqlite_outer_boot_check(ime_boot_connections(), reserve);
    if (rc) return rc;
    if (services_boot_fault == SERVICES_FAULT_FEP_CLOSE ||
        services_boot_fault == SERVICES_FAULT_SHUTDOWN) {
        return MODULE_INIT_FAILED;
    }
    services_stage = SERVICES_READY;
    services_public = 1;
    fep_module_publish();
    return 0;
}

int fep_boot_rollback(const struct module_handle *sqlite, int failure)
{
    int blocked = fep_module_abort() != 0;
    fep_boot_invalidate();
    /* Static SQL survives rollback. Keep its reservation if cleanup failed.
     * The module-backed transaction also audits SQL before aborting its owner. */
    if (!sqlite && (blocked || failure == MODULE_ISOLATED)) return 1;
    if (sqlite_module_ready() && os32_sqlite_outer_boot_check(0, 0)) return 1;
    return blocked;
}

int fep_boot_static(void)
{
    static int attempted;
    int reserve;
    if (attempted) return MODULE_BUSY;
    if (services_stage != SERVICES_SQLITE_ONLY || !services_public)
        return MODULE_BAD_DEPENDENCY;
    attempted = 1;
    int rc = fep_boot_start(0, &reserve);
    if (rc) {
        if (fep_boot_rollback(0, rc) || !sqlite_module_ready()) return MODULE_ISOLATED;
        services_stage = SERVICES_SQLITE_ONLY;
        services_public = 1;
    }
    return rc;
}
