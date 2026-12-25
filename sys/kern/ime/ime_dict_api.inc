
/* Opt-in T4b-7 guest probe. No KAPI argument or normal-build behavior change.
 * 100Hz ticks let keyboard IRQs arrive while internal logging is still active.
 * Force this object to rebuild when toggling KERNEL_CFLAGS_EXTRA (see TDD). */
#if defined(OS32_RAW_WAIT_LOG_TICKS) && OS32_RAW_WAIT_LOG_TICKS > 0
#include "io.h"
#include "port_service.h"
#ifdef OS32_FEP_MODULE
#define tick_count ktime_ticks()
#else
extern volatile u32 tick_count;
#endif
extern int ring3_call_from_user(void);
static void ime_dict_log_probe(void)
{
    if (!ring3_call_from_user()) return;
    u32 start = tick_count;
    port_puts("raw_wait LOG BEGIN\r\n");
    while ((u32)(tick_count - start) < OS32_RAW_WAIT_LOG_TICKS) {
        u32 tick = tick_count;
        port_puts(".");
        while (tick_count == tick) io_wait();
    }
    port_puts("\r\nraw_wait LOG END\r\n");
}
#endif

int ime_switch_dict(int variant)
{
    if (!services_public || variant != 1) return OS32_ERR_NOSYS;
#if defined(OS32_RAW_WAIT_LOG_TICKS) && OS32_RAW_WAIT_LOG_TICKS > 0
    ime_dict_log_probe();
#endif
    return 0;
}

/* B2: retain no caller or SQLite pointers in the shared result staging. */
static IME_UserEntry ime_user_staging[IME_USER_LIST_MAX];
static int ime_user_staging_busy;
STATIC_ASSERT(IME_USER_STRING_CAP == VFS_MAX_PATH, ime_user_path_capacity);
STATIC_ASSERT(sizeof(IME_UserEntry) == 68, ime_user_entry_size);
STATIC_ASSERT(__builtin_offsetof(IME_UserEntry, kanji) == 32, ime_user_kanji_offset);
STATIC_ASSERT(__builtin_offsetof(IME_UserEntry, freq) == 64, ime_user_freq_offset);

int ime_user_list_facade(const char *yomi_prefix, void *out, int max)
{
    struct caller_access caller;
    char prefix[IME_USER_STRING_CAP];
    int n;
    if (!services_public) return OS32_ERR_NOSYS;
    if (!out || max <= 0 || max > IME_USER_LIST_MAX ||
        !caller_access_get(&caller)) return -1;
    if (yomi_prefix) {
        if (!copy_caller_cstr(&caller, yomi_prefix, prefix, sizeof(prefix))) return -1;
        yomi_prefix = prefix;
    }
    if (!check_caller_write_range(&caller, out, (u32)max * sizeof(IME_UserEntry))) {
        ring3_fault_kill();
        return -1;
    }
    if (!sqlite_engine_available(1)) return -1;
    u32 flags = irq_save();
    if (ime_user_staging_busy) { irq_restore(flags); return -1; }
    ime_user_staging_busy = 1;
    irq_restore(flags);
    kmemset(ime_user_staging, 0, sizeof(ime_user_staging));
    n = fep_store_user_list(&g_ime.store, yomi_prefix, ime_user_staging, max);
    /* The last outer finalize has left the engine before the fresh B1 walk.
     * B1 preflights all actual bytes before writing any of them. */
    if (n >= 0 && !copy_to_caller(&caller, out, ime_user_staging,
                                 (u32)n * sizeof(IME_UserEntry))) n = -1;
    flags = irq_save();
    ime_user_staging_busy = 0;
    irq_restore(flags);
    return n;
}

static int valid_user_text(const char *text, int reading)
{
    const u8 *p = (const u8 *)text;
    if (!*p) return 0;
    while (*p) {
        utf8_decode_t d = utf8_decode(p);
        u32 c = d.codepoint;
        /* The display decoder substitutes malformed bytes and accepts overlong forms. */
        if ((d.bytes_used == 1 && *p >= 0x80) ||
            (d.bytes_used == 2 && c < 0x80) ||
            (d.bytes_used == 3 && c < 0x800) ||
            (d.bytes_used == 4 && c < 0x10000) ||
            (c >= 0xd800 && c <= 0xdfff) || c > 0x10ffff ||
            c < 0x20 || c == 0x7f) return 0;
        if (reading && !(c >= 0x3041 && c <= 0x3096) && c != 0x30fc) return 0;
        p += d.bytes_used;
    }
    return 1;
}

/* Copy through the terminating byte, rejecting rather than truncating. */
static int copy_resident_word(const char *src, char *dst, u32 cap)
{
    for (u32 i = 0; i < cap; i++) {
        dst[i] = src[i];
        if (!dst[i]) return 1;
    }
    return 0;
}

int ime_user_add_facade(const char *yomi, const char *kanji)
{
    struct caller_access caller;
    IME_UserEntry entry;
    if (!services_public) return OS32_ERR_NOSYS;
    if (!yomi || !kanji) return OS32_ERR_INVAL;
    if (caller_access_get(&caller)) {
        if (!copy_caller_cstr(&caller, yomi, entry.yomi, sizeof(entry.yomi)) ||
            !copy_caller_cstr(&caller, kanji, entry.kanji, sizeof(entry.kanji)))
            return OS32_ERR_INVAL;
    } else {
        /* Like host notice, the resident shell can call directly outside WM.
         * A failed USER identity must never grant direct access. */
        if (ring3_call_from_user() ||
            !copy_resident_word(yomi, entry.yomi, sizeof(entry.yomi)) ||
            !copy_resident_word(kanji, entry.kanji, sizeof(entry.kanji)))
            return OS32_ERR_INVAL;
    }
    if (!valid_user_text(entry.yomi, 1) || !valid_user_text(entry.kanji, 0))
        return OS32_ERR_INVAL;
    if (!sqlite_engine_available(1)) return OS32_ERR_NOSYS;
    return fep_store_user_add(&g_ime.store, entry.yomi, entry.kanji);
}

int ime_user_delete_facade(const char *yomi, const char *kanji)
{
    struct caller_access caller;
    char y[IME_USER_STRING_CAP], k[IME_USER_STRING_CAP];
    if (!services_public) return OS32_ERR_NOSYS;
    if (!yomi || !caller_access_get(&caller) ||
        !copy_caller_cstr(&caller, yomi, y, sizeof(y)) || !y[0]) return -1;
    if (kanji) {
        if (!copy_caller_cstr(&caller, kanji, k, sizeof(k))) return -1;
        kanji = k;
    }
    if (!sqlite_engine_available(1)) return -1;
    return fep_store_user_delete(&g_ime.store, y, kanji);
}

int ime_user_export_facade(const char *path)
{
    struct caller_access caller;
    char p[IME_USER_STRING_CAP];
    if (!services_public) return OS32_ERR_NOSYS;
    if (!path || !caller_access_get(&caller) ||
        !copy_caller_cstr(&caller, path, p, sizeof(p)) || !p[0] ||
        !sqlite_engine_available(1)) return -1;
    return fep_store_user_export(&g_ime.store, p);
}

int ime_user_clear_facade(void)
{
    if (!services_public) return OS32_ERR_NOSYS;
    return fep_store_user_clear(&g_ime.store);
}

