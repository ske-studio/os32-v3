#ifndef BOOTJSON_H
#define BOOTJSON_H

enum boot_kind { UNKNOWN_KEY, FLAG, SECONDS, GFX_NAME, DIAG_NAME, PEER, LANGUAGE };
enum boot_kind bootjson_kind(const char *key);
int bootjson_get(const char *src, unsigned n, const char *key, char *out, unsigned cap);
/* Return the normalized value, or NULL before any file access. */
const char *bootjson_value(const char *key, const char *val);
/* Returns the new length, 0 for no edit, -1 for invalid, -2 for too long. */
int bootjson_edit(const char *src, unsigned n, const char *key, const char *val,
                  int only_existing, char *dst, unsigned cap);

#endif
