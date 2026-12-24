/* system.cfg は JSON。他の設定と一時読み込みは KEY=VALUE。 */
#ifndef __SYSCONFIG_H
#define __SYSCONFIG_H

#define SYS_CFG_BYTES (SYS_CFG_PAGES * MEM_PAGE_SIZE)
#define SYS_CFG_ARG_BYTES 256u
int bootcfg_get_path(const char *path, const char *key, char *out, unsigned cap);
int bootcfg_get(const char *key, char *out, unsigned cap);
int bootcfg_update(const char *key, const char *val, int only_existing);

/* Hold path for successive lookups during single-threaded boot. Keep path valid
 * until end. Returns the length, 0 for missing/empty/error, -1 for oversize.
 * Integer lookups in this scope return def for malformed or overflowing values. */
int sysconfig_temp_begin(const char *path);
void sysconfig_temp_end(void);

/* path の設定ファイルから key の整数値を返す。
 *   - 行形式では 1 行 1 エントリ、"KEY=VALUE" 形式 (KEY の前後・= の前後の空白は許容)。
 *   - '#' または ';' で始まる行、空行はコメントとして無視。
 *   - ファイルが無い / key が見つからない / 読めない場合は def を返す。
 * カーネル内専用 (kstr* 使用、libc に依存しない)。 */
int sysconfig_get_int(const char *path, const char *key, int def);

/* 同じ書式から key の文字列値を out へ取り出す (票 H2b: GFX=pc98|pegc|auto)。
 *   - 行形式の値は行末 / 空白 / '#' / ';' までを切り出し、前後の空白は落とす。
 *   - out は必ず NUL 終端する。値が長ければ outsz-1 バイトで切り詰める。
 *   - 見つかったら切り出した長さ (0 以上)、無ければ -1 を返す
 *     (このとき out は空文字列)。
 * カーネル内専用 (kstr* 使用、libc に依存しない)。 */
int sysconfig_get_str(const char *path, const char *key, char *out, int outsz);

#endif /* __SYSCONFIG_H */
