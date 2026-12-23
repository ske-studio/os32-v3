#include "os32api.h"
#include "os32_msg.h"
#include <string.h>

static int mode, pass, row, opens, closes, reads, allocations;
static unsigned storage[24];

static void *reserve(unsigned long n)
{
    allocations++;
    return mode == 'a' ? 0 : storage;
}

static int get(const char *key, char *out, u32 cap)
{
    reads++;
    strcpy(out, mode == 'e' ? "en" : "ja");
    return mode != 'n';
}

static int open_db(const char *path, int writable)
{
    opens++;
    return mode == 'o' || writable || strcmp(path, "/db/messages.db") ? -1 : 1;
}

static int prepare(int db, const char *sql)
{
    row = 0;
    return mode == 'p' ? -1 : 0;
}

static int bind_text(int db, int index, const char *s, int n)
{
    if (mode == 'b' || n != strlen(s)) return -1;
    return strcmp(s, index == 1 ? "ja" : pass ? "common" : "app:demo");
}

static int step(int db)
{
    if (mode == 's' && pass) return DB_STATUS_ERROR;
    return ++row <= 2 ? DB_STATUS_ROW : DB_STATUS_DONE;
}

static int number(int db, int col) { return row == 2 ? -2 : pass ? 1 : 2; }
static const char *text(int db, int col)
{
    if (mode == 'y' && !pass && row == 1) return "%2$04x%% %1$s";
    return pass ? "shared" : "local";
}
static int finish(int db) { pass++; return 0; }
static int close_db(int db) { closes++; return 0; }

static KernelAPI api = {
    .bootcfg_get = get, .db_open_existing = open_db, .db_prepare_only = prepare,
    .db_bind_text = bind_text, .db_step = step, .db_column_int = number,
    .db_column_text = text, .db_finalize = finish, .db_close = close_db
};
KernelAPI *kapi = &api;

int main(int argc, char **argv)
{
    mode = argv[1][0];
    int ok = mode == 'y';
    os32_msg_bind("app:demo", reserve, mode == 'c' ? 32 : sizeof(storage));
    return strcmp(os32_msg(0xfffffffeu, "en"), ok ? "local" : "en") ||
           strcmp(os32_msg(1, "en"), ok ? "shared" : "en") ||
           (ok && os32_msg_printf(2, "%s %x", "abc", 42u) != 9) ||
           strcmp(os32_msg(3, "en"), "en") || os32_msg_load() != ok || reads != 1 ||
           allocations != (mode != 'e' && mode != 'n') ||
           opens != (allocations && mode != 'a') || closes != (opens && mode != 'o');
}
