#include "os32api.h"
#include "os32_msg.h"

extern KernelAPI *kapi;

typedef struct {
    unsigned id, offset;
} Entry;

static const char *scope;
static void *(*allocate)(unsigned long);
static unsigned capacity;
static Entry *table;
static unsigned own, count;
static int loaded;

void os32_msg_bind(const char *name, void *(*alloc)(unsigned long), unsigned long cap)
{
    scope = name;
    allocate = alloc;
    capacity = cap;
}

static int length(const char *s)
{
    int n = 0;
    while (s[n]) n++;
    return n;
}

/* The two ordered indexes grow up, strings grow down from the end. */
static int read_scope(int db, const char *lang, const char *name, unsigned *end)
{
    if (kapi->db_prepare_only(db,
        "SELECT id,text FROM messages WHERE lang=?1 AND scope=?2 ORDER BY id") != 0)
        return 0;
    int rc = DB_STATUS_ERROR;
    if (kapi->db_bind_text(db, 1, lang, length(lang)) == 0 &&
        kapi->db_bind_text(db, 2, name, length(name)) == 0) {
        while ((rc = kapi->db_step(db)) == DB_STATUS_ROW) {
            const char *s = kapi->db_column_text(db, 1);
            if (!s || !*s) break;
            unsigned bytes = length(s) + 1;
            if (bytes + sizeof(Entry) > *end - count * sizeof(Entry)) break;
            *end -= bytes;
            for (unsigned i = 0; i < bytes; i++)
                ((char *)table)[*end + i] = s[i];
            table[count++] = (Entry){(unsigned)kapi->db_column_int(db, 0), *end};
        }
    }
    return kapi->db_finalize(db) == 0 && rc == DB_STATUS_DONE;
}

int os32_msg_load(void)
{
    if (loaded) return count != 0;
    loaded = 1;
    char lang[4];
    if (!scope || !allocate || kapi->bootcfg_get("LANG", lang, sizeof(lang)) != 1 ||
        (lang[0] == 'e' && lang[1] == 'n' && !lang[2])) return 0;
    table = allocate(capacity);
    if (!table) return 0;
    int db = kapi->db_open_existing("/db/messages.db", 0);
    if (db < 0) return 0;
    unsigned end = capacity;
    int ok = read_scope(db, lang, scope, &end);
    own = count;
    if (ok) ok = read_scope(db, lang, "common", &end);
    if (kapi->db_close(db) != 0 || !ok) own = count = 0;
    return count != 0;
}

static const char *lookup(unsigned id, unsigned lo, unsigned hi)
{
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        if (table[mid].id == id) return (char *)table + table[mid].offset;
        if (table[mid].id < id) lo = mid + 1;
        else hi = mid;
    }
    return 0;
}

const char *os32_msg(unsigned long id, const char *en)
{
    if (!os32_msg_load()) return en;
    const char *s = lookup(id, 0, own);
    if (!s) s = lookup(id, own, count);
    return s ? s : en;
}

/* gen_messages.py validates the grammar and argument types before deployment. */
static const char *conversion(const char *p)
{
    while (*p == '-' || (*p >= '0' && *p <= '9')) p++;
    if (*p == 'l') p++;
    return p;
}

int os32_msg_collect(const char *en, va_list ap, OS32_MsgArg *a)
{
    int n = 0;
    while (*en) {
        if (*en++ != '%') continue;
        if (*en == '%') { en++; continue; }
        const char *c = conversion(en);
        if (!*c || n == 9) return -1;
        int wide = c > en && c[-1] == 'l';
        if (*c == 's')
            a[n].s = va_arg(ap, const char *);
        else if (*c == 'd' || *c == 'i' || *c == 'c')
            a[n].i = wide ? va_arg(ap, long) : va_arg(ap, int);
        else
            a[n].i = wide ? (long)va_arg(ap, unsigned long) : (long)va_arg(ap, unsigned);
        n++;
        en = c + 1;
    }
    return n;
}

void os32_msg_walk(const char *fmt, const OS32_MsgArg *a, int n,
                   const OS32_MsgSink *sink, void *ctx)
{
    int next = 0;
    while (*fmt) {
        const char *start = fmt;
        while (*fmt && *fmt != '%') fmt++;
        if (fmt > start) sink->text(ctx, start, fmt - start);
        if (!*fmt) break;
        fmt++;
        if (*fmt == '%') {
            sink->text(ctx, fmt++, 1);
            continue;
        }
        int index = next++;
        if (*fmt >= '1' && *fmt <= '9' && fmt[1] == '$') {
            index = *fmt - '1';
            fmt += 2;
        }
        const char *c = conversion(fmt);
        char spec[32] = "%";
        if (!*c || index >= n || c - fmt > 29) return;
        char *out = spec + 1;
        while (fmt <= c) *out++ = *fmt++;
        *out = 0;
        sink->arg(ctx, spec, *c, a[index]);
    }
}
