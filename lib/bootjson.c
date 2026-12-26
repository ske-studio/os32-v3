#include "bootjson.h"
#include "corejson/core_json.h"
#include "kstring.h"

extern int bootjson_mode(const char *, unsigned, unsigned *, unsigned *, unsigned *, unsigned *);

enum boot_kind bootjson_kind(const char *key)
{
    static const char *const flags[] = {
        "GUI", "UISND", "KDEBUG", "BOOTSERIAL", "CONSOLE_DUAL", "E82557",
        "E82557_PHYVENDOR", "USBDIAG", "SFS_LAN", "USRSKIP"
    };
    for (unsigned i = 0; i < sizeof(flags) / sizeof(flags[0]); i++)
        if (!kstrcmp(key, flags[i])) return FLAG;
    if (!kstrcmp(key, "GSERIAL_TIMEOUT") || !kstrcmp(key, "SHELL_IDLE_REBOOT")) return SECONDS;
    if (!kstrcmp(key, "GFX")) return GFX_NAME;
    if (!kstrcmp(key, "GFXDIAG")) return DIAG_NAME;
    if (!kstrcmp(key, "SFS_LAN_PEER")) return PEER;
    if (!kstrcmp(key, "GUI_MOUSE")) return GUI_MOUSE_MODE;
    if (!kstrcmp(key, "LANG")) return LANGUAGE;
    if (!kstrcmp(key, "GFXMODE")) return GFX_MODE;
    if (!kstrcmp(key, "USRDEV")) return USR_DEVICE;
    if (!kstrcmp(key, "MON_H")) return MON_HORIZONTAL;
    if (!kstrcmp(key, "MON_V")) return MON_VERTICAL;
    if (!kstrcmp(key, "MON_CLK")) return MON_CLOCK;
    return UNKNOWN_KEY;
}

static bool valid(enum boot_kind kind, const char *s, unsigned n)
{
    if (kind == UNKNOWN_KEY) return false;
    if (kind >= MON_HORIZONTAL) {
        unsigned lo, hi;
        return !n || bootjson_range(kind,s,n,&lo,&hi);
    }
    if (kind == GFX_MODE) {
        unsigned w, h, bpp, hz;
        return !n || bootjson_mode(s,n,&w,&h,&bpp,&hz);
    }
    if (kind == USR_DEVICE) {
        if (!n) return true;
        if (n < 3 || s[0] != 'h' || s[1] != 'd' || s[2] < '0' || s[2] > '9')
            return false;
        if (n == 3) return true;
        if ((n != 5 && n != 6) || s[3] != 'p' || s[4] < '1' || s[4] > '9')
            return false;
        return n == 5 || (s[5] >= '0' && s[5] <= '9' &&
                          (s[4] - '0') * 10 + s[5] - '0' <= 63);
    }
    if (kind == GUI_MOUSE_MODE)
        return n == 4 && (!kstrncmp(s, "REAL", 4) || !kstrncmp(s, "KEYS", 4));
    if (kind == FLAG) return n == 1 && (*s == '0' || *s == '1');
    if (kind == SECONDS) {
        unsigned v = 0;
        for (unsigned i = 0; i < n; i++) {
            unsigned d = s[i] - '0';
            if (d > 9 || v > (21474836u - d) / 10) return false;
            v = v * 10 + d;
        }
        return n != 0;
    }
    if (kind == LANGUAGE && n != 2 && n != 3) return false;
    if (kind == PEER && n && n != 17) return false;
    for (unsigned i = 0; i < n; i++) {
        unsigned char c = s[i];
        if (kind == LANGUAGE && (c < 'a' || c > 'z')) return false;
        if (c < 32 || c > 126 || c == '\\' || c == '"') return false;
        if (kind == PEER) {
            bool hex = (c >= '0' && c <= '9') || (c >= 'A' && c <= 'F') ||
                       (c >= 'a' && c <= 'f');
            if (i % 3 == 2 ? c != ':' : !hex) return false;
        }
    }
    return true;
}

const char *bootjson_value(const char *key, const char *val)
{
    enum boot_kind kind = bootjson_kind(key);
    if (!valid(kind, val, kstrlen(val))) return NULL;
    if (kind == SECONDS)
        while (*val == '0' && val[1]) val++;
    if (kind == GFX_NAME && kstrcmp(val, "auto") && kstrcmp(val, "pc98") &&
        kstrcmp(val, "pegc") && kstrcmp(val, "cirrus") &&
        kstrcmp(val, "geforce") && kstrcmp(val, "trident")) return NULL;
    if (kind == DIAG_NAME && kstrcmp(val, "stripes") &&
        kstrcmp(val, "altwin") && kstrcmp(val, "off")) return NULL;
    return val;
}

static bool space(char c)
{
    return c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

static bool object(const char *src, unsigned n)
{
    if (!n || JSON_Validate(src, n) != JSONSuccess) return false;
    while (space(*src)) src++;
    return *src == '{';
}

int bootjson_get(const char *src, unsigned n, const char *key, char *out, unsigned cap)
{
    const char *s;
    size_t len;
    JSONTypes_t type;
    enum boot_kind kind = bootjson_kind(key);
    if (!object(src, n)) return -1;
    if (!kind || JSON_SearchConst(src, n, key, kstrlen(key), &s, &len, &type)
        != JSONSuccess) return 0;
    if (type != (kind >= GFX_NAME ? JSONString : JSONNumber) ||
        !valid(kind, s, len)) return 0;
    if (cap) {
        if (len >= cap) len = cap - 1;
        kmemcpy(out, s, len);
        out[len] = 0;
    }
    return 1;
}

int bootjson_edit(const char *src, unsigned n, const char *key, const char *val,
                  int only_existing, char *dst, unsigned cap)
{
    const char *s;
    size_t len;
    JSONTypes_t type;
    unsigned k = kstrlen(key), v = kstrlen(val), start, end;
    bool quote = bootjson_kind(key) >= GFX_NAME;
    bool comma = false;
    if (!object(src, n)) return -1;
    bool add = JSON_SearchConst(src, n, key, k, &s, &len, &type) != JSONSuccess;
    if (add) {
        if (only_existing) return 0;
        start = n - 1;
        while (space(src[start])) start--;
        end = start;
        unsigned i = 0;
        while (space(src[i])) i++;
        do { i++; } while (space(src[i]));
        comma = i != start;
    } else {
        start = s - src - (type == JSONString);
        end = s - src + len + (type == JSONString);
    }
    unsigned total = start + (add ? comma + k + 3 : 0) + v + 2 * quote + (n - end);
    if (total >= cap) return -2;
    kmemcpy(dst, src, start);
    unsigned p = start;
    if (add) {
        if (comma) dst[p++] = ',';
        dst[p++] = '"';
        kmemcpy(dst + p, key, k);
        p += k;
        dst[p++] = '"';
        dst[p++] = ':';
    }
    if (quote) dst[p++] = '"';
    kmemcpy(dst + p, val, v);
    p += v;
    if (quote) dst[p++] = '"';
    kmemcpy(dst + p, src + end, n - end);
    return object(dst, total) ? (int)total : -1;
}
