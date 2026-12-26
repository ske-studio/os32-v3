#ifndef BOOTJSON_H
#define BOOTJSON_H

enum boot_kind { UNKNOWN_KEY, FLAG, SECONDS, GFX_NAME, DIAG_NAME, PEER, LANGUAGE, GFX_MODE,
                 USR_DEVICE, GUI_MOUSE_MODE, MON_HORIZONTAL, MON_VERTICAL, MON_CLOCK };

/* JSON slices need not end in NUL. */
static inline int bootjson_range(enum boot_kind kind, const char *s, unsigned n,
                                 unsigned *lo, unsigned *hi)
{
    unsigned i = 0, v = 0;
    unsigned min = kind == MON_HORIZONTAL ? 15 : kind == MON_VERTICAL ? 40 : 10;
    unsigned max = kind == MON_CLOCK ? 400 : 200;
    for (unsigned part = 0; part < 2; part++) {
        unsigned start = i;
        v = 0;
        while (i < n && s[i] >= '0' && s[i] <= '9') {
            v = v * 10 + (s[i++] - '0');
            if (v > max) return 0;
        }
        if (v < min || i-start > 3) return 0;
        if (part || kind == MON_CLOCK) break;
        if (i == n || s[i++] != '-') return 0;
        *lo = min = v;
    }
    *hi = v;
    return i == n;
}

/* Shared by the kernel and USER without linking the JSON editor into USER. */
inline int bootjson_mode(const char *s, unsigned n, unsigned *w, unsigned *h,
                         unsigned *bpp, unsigned *hz)
{
    unsigned v[4] = {0}, i = 0;
    for (unsigned field = 0; field < 4; field++) {
        unsigned start = i;
        while (i < n && s[i] >= '0' && s[i] <= '9') {
            v[field] = 10 * v[field] + (s[i++] - '0');
            if (v[field] > 1920) return 0;
        }
        if (i == start || (i - start > 1 && s[start] == '0')) return 0;
        if (field < 2 && (i == n || s[i++] != "x-"[field])) return 0;
        if (field == 2) {
            if (n-i < 3 || s[i] != 'b' || s[i+1] != 'p' || s[i+2] != 'p') return 0;
            i += 3;
            if (i == n) break;
            if (s[i++] != '@') return 0;
        }
        if (field == 3 && (i != n || v[3] < 40 || v[3] > 200)) return 0;
    }
    if (v[0] < 640 || v[1] < 400 || v[1] > 1200 ||
        (v[2] != 8 && v[2] != 16 && v[2] != 32)) return 0;
    *w = v[0]; *h = v[1]; *bpp = v[2]; *hz = v[3];
    return 1;
}
enum boot_kind bootjson_kind(const char *key);
int bootjson_get(const char *src, unsigned n, const char *key, char *out, unsigned cap);
/* Return the normalized value, or NULL before any file access. */
const char *bootjson_value(const char *key, const char *val);
/* Returns the new length, 0 for no edit, -1 for invalid, -2 for too long. */
int bootjson_edit(const char *src, unsigned n, const char *key, const char *val,
                  int only_existing, char *dst, unsigned cap);

#endif
