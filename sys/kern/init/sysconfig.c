/* system.cfg は JSON。他の設定と一時読み込みは KEY=VALUE。 */
#include "types.h"
#include "vfs.h"
#include "kstring.h"
#include "sysconfig.h"
#include "machcfg_contract.h"

#include "bootjson.h"
#include "config.h"
#include "memmap.h"
#include "../mm/pgalloc.h"
#include "os32_kapi_shared.h"

#define CFG_TOO_LONG 1023

/* Return zero for a loaded document, one only for a missing file. */
static int cfg_read(const char *path, char *buf, unsigned *size)
{
    int fd = vfs_open(path, O_RDONLY);
    if (fd < 0) return fd == VFS_ERR_NOTFOUND ? 1 : -1;
    unsigned n = 0;
    int r = 0;
    while (n < SYS_CFG_BYTES) {
        r = vfs_read_fd(fd, buf + n, SYS_CFG_BYTES - n);
        if (r <= 0) break;
        n += r;
    }
    vfs_close(fd);
    *size = n;
    if (r < 0) return -1;
    return n == SYS_CFG_BYTES ? CFG_TOO_LONG : 0;
}

static void cfg_free(u32 phys)
{
    pgalloc_free_n_owner(LEDGER_OWNER_KERNEL, phys / MEM_PAGE_SIZE, SYS_CFG_PAGES);
}

int bootcfg_get(const char *key, char *out, unsigned cap)
{
    return bootcfg_get_path(SYS_SYSTEM_CFG, key, out, cap);
}

int bootcfg_get_path(const char *path, const char *key, char *out, unsigned cap)
{
    unsigned n;
    if (cap) out[0] = 0;
    if (kstrlen(key) >= SYS_CFG_ARG_BYTES) return -1;
    u32 phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, SYS_CFG_PAGES);
    if (!phys) return -1;
    char *buf = P2V(phys);
    int rc = cfg_read(path, buf, &n);
    rc = rc == 0 ? bootjson_get(buf, n, key, out, cap) : (rc == 1 ? 0 : -1);
    cfg_free(phys);
    return rc;
}

int bootcfg_update(const char *key, const char *val, int only_existing)
{
    if (kstrlen(key) >= SYS_CFG_ARG_BYTES || kstrlen(val) >= SYS_CFG_ARG_BYTES)
        return -1;
    val = bootjson_value(key, val);
    if (!val) return -1;
    u32 phys = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, SYS_CFG_PAGES);
    if (!phys) return -1;
    unsigned n;
    char *src = P2V(phys);
    int rc = cfg_read(SYS_SYSTEM_CFG, src, &n);
    if (rc == 1) {
        if (only_existing) {
            rc = 0;
            goto done;
        }
        kmemcpy(src, "{}", 2);
        n = 2;
    } else if (rc) goto done;

    u32 dest = pgalloc_alloc_phys(LEDGER_OWNER_KERNEL, SYS_CFG_PAGES);
    rc = -1;
    if (!dest) goto done;
    char *dst = P2V(dest);
    int len = bootjson_edit(src, n, key, val, only_existing, dst, SYS_CFG_BYTES);
    if (len <= 0) {
        rc = len == -2 ? CFG_TOO_LONG : len;
    } else {
        int fd = vfs_open(SYS_SYSTEM_CFG, O_WRONLY | O_CREAT | O_TRUNC);
        if (fd >= 0) {
            rc = vfs_write_fd(fd, dst, len) == len ? 0 : -1;
            vfs_close(fd);
        }
    }
    cfg_free(dest);
done:
    cfg_free(phys);
    return rc;
}

/* 設定ファイルの読み込み上限 (十分に小さい前提)。 */
#define SYSCONFIG_MAX  1024

/* 起動ループ専用・単一スレッド。get_int / get_str が交互に使う。 */
static char sc_buf[SYSCONFIG_MAX + 1];
static const char *sc_temp_path;
static int sc_temp_size;

int sysconfig_temp_begin(const char *path)
{
    int n = vfs_read(path, sc_buf, SYSCONFIG_MAX);
    sc_temp_path = path;
    sc_temp_size = n <= 0 ? 0 : n > MACHCFG_FILE_MAX ? -1 : n;
    sc_buf[sc_temp_size > 0 ? sc_temp_size : 0] = '\0';
    return sc_temp_size;
}

void sysconfig_temp_end(void)
{
    sc_temp_path = 0;
}

/* 符号付き十進を最低限だけ解釈する (先頭の +/- と連続する数字)。 */
static int sc_atoi(const char *s, const char *end, int def)
{
    unsigned int v = 0;
    int neg = 0;
    if (*s == '-') { neg = 1; s++; }
    else if (*s == '+') { s++; }
    unsigned int limit = (unsigned int)__INT_MAX__ + neg;
    if (sc_temp_path && (*s < '0' || *s > '9')) return def;
    while (*s >= '0' && *s <= '9') {
        unsigned int digit = *s++ - '0';
        if (sc_temp_path && v > (limit - digit) / 10) return def;
        v = v * 10 + digit;
    }
    if (sc_temp_path) {
        while (s < end && (*s == ' ' || *s == '\t')) s++;
        if (end - s >= 2 && *s == '\r' && s[1] == '\n') s++;
        if (s < end && *s != '\n') return def;
    }
    return (int)(neg ? -v : v);
}

/* path を sc_buf へ読む。読めたバイト数 (NUL 終端済み)、失敗で 0。 */
static int sc_load(const char *path)
{
    if (sc_temp_path)
        return !kstrcmp(sc_temp_path, path) ? sc_temp_size : 0;
    int n = vfs_read(path, sc_buf, (u32)(SYSCONFIG_MAX - 1));
    if (n <= 0) {
        sc_buf[0] = '\0';
        return 0;
    }
    sc_buf[n] = '\0';
    return n;
}

/* sc_buf[0, n) から key を探し、'=' の右側 (先行空白を落とした位置) の
 * オフセットを返す。見つからなければ -1。 */
static int sc_find_value(int n, const char *key)
{
    int klen = (int)kstrlen(key);
    int i = 0;

    while (i < n) {
        int j;

        if (sc_temp_path) {
            int end = i;
            while (end < n && sc_buf[end] != '\n') end++;
            int length = end - i;
            if (end < n && length && sc_buf[end - 1] == '\r') length--;
            if (length > MACHCFG_LINE_MAX) {
                i = end + 1;
                continue;
            }
        }

        /* 行頭の空白を飛ばす */
        while (i < n && (sc_buf[i] == ' ' || sc_buf[i] == '\t')) {
            i++;
        }

        /* コメント行・空行はスキップ */
        if (i >= n || sc_buf[i] == '#' || sc_buf[i] == ';' ||
            sc_buf[i] == '\n' || sc_buf[i] == '\r') {
            while (i < n && sc_buf[i] != '\n') {
                i++;
            }
            if (i < n) {
                i++;
            }
            continue;
        }

        /* KEY を先頭一致で照合 */
        if (kstrncmp(&sc_buf[i], key, (u32)klen) == 0) {
            j = i + klen;
            /* KEY の直後は空白 or '=' のみ許可 (前方一致の誤検出を防ぐ) */
            while (j < n && (sc_buf[j] == ' ' || sc_buf[j] == '\t')) {
                j++;
            }
            if (j < n && sc_buf[j] == '=') {
                j++;
                while (j < n && (sc_buf[j] == ' ' || sc_buf[j] == '\t')) {
                    j++;
                }
                return j;
            }
        }

        /* 次の行へ */
        while (i < n && sc_buf[i] != '\n') {
            i++;
        }
        if (i < n) {
            i++;
        }
    }

    return -1;
}

int sysconfig_get_int(const char *path, const char *key, int def)
{
    if (!sc_temp_path && !kstrcmp(path, SYS_SYSTEM_CFG)) {
        char digits[10];
        enum boot_kind kind = bootjson_kind(key);
        if ((kind != FLAG && kind != SECONDS) ||
            bootcfg_get(key, digits, sizeof(digits)) != 1) return def;
        return sc_atoi(digits, digits + kstrlen(digits), def);
    }
    int n = sc_load(path);
    int v;

    if (n <= 0) {
        return def;   /* ファイル無し / 空 / 読み取り失敗 */
    }
    v = sc_find_value(n, key);
    if (v < 0) {
        return def;
    }
    return sc_atoi(&sc_buf[v], &sc_buf[n], def);
}

int sysconfig_get_str(const char *path, const char *key, char *out, int outsz)
{
    int n, v, len;

    if (!out || outsz <= 0) return -1;
    out[0] = '\0';

    if (!sc_temp_path && !kstrcmp(path, SYS_SYSTEM_CFG)) {
        if (bootjson_kind(key) < GFX_NAME || bootcfg_get(key, out, outsz) != 1)
            return -1;
        return kstrlen(out);
    }
    n = sc_load(path);
    if (n <= 0) return -1;

    v = sc_find_value(n, key);
    if (v < 0) return -1;

    /* 行末 / 空白 / コメント開始までを値とする */
    len = 0;
    while (v + len < n) {
        char c = sc_buf[v + len];
        if (c == '\n' || c == '\r' || c == ' ' || c == '\t' ||
            c == '#' || c == ';') {
            break;
        }
        len++;
    }
    if (len > outsz - 1) len = outsz - 1;
    kstrncpy(out, &sc_buf[v], (u32)(len + 1));
    out[len] = '\0';
    return len;
}
