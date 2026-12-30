/* ======================================================================== */
/*  GREP.C -- パターンマッチフィルタ                                          */
/*                                                                          */
/*  Usage: grep [-invc] PATTERN [FILE...]                                    */
/*  オプション:                                                              */
/*    -i  大文字小文字を区別しない                                            */
/*    -n  行番号を表示                                                        */
/*    -v  マッチしなかった行を表示 (反転)                                     */
/*    -c  マッチ行数のみ表示                                                  */
/*  stdin からも読み取り可能 (パイプ対応)                                     */
/* ======================================================================== */
#include "os32api.h"
#include "msg/os32_msg.h"
#include "msg_grep.h"
#include "../lib/rt/decimal64.h"
#include <string.h>
#include "rt/out.h"

static KernelAPI *api;
static int failed;
static int any_match;

/* オプションフラグ */
static int opt_ignore_case = 0;
static int opt_line_number = 0;
static int opt_invert = 0;
static int opt_count_only = 0;

/* 1文字を小文字に変換 */
static char to_lower(char c)
{
    if (c >= 'A' && c <= 'Z') return c + ('a' - 'A');
    return c;
}

/* 簡易部分文字列検索 (大文字小文字無視対応) */
static int str_contains(const char *haystack, const char *needle)
{
    int hlen, nlen, i, j;
    if (!needle[0]) return 1;
    hlen = strlen(haystack);
    nlen = strlen(needle);
    if (nlen > hlen) return 0;
    for (i = 0; i <= hlen - nlen; i++) {
        int ok = 1;
        for (j = 0; j < nlen; j++) {
            char h = haystack[i + j];
            char n = needle[j];
            if (opt_ignore_case) {
                h = to_lower(h);
                n = to_lower(n);
            }
            if (h != n) { ok = 0; break; }
        }
        if (ok) return 1;
    }
    return 0;
}

#define LINE_LIMIT 65536

static int grep_line(char *line, int len, const char *pattern, const char *filename,
                     unsigned long long number)
{
    line[len] = '\0';
    if (str_contains(line, pattern) == opt_invert) return 0;
    if (!opt_count_only) {
        char digits[21];
        if (filename) os32_out("%s:", filename);
        if (opt_line_number) os32_out("%s:", os32_decimal64(digits, number));
        os32_out("%s\n", line);
    }
    return 1;
}

static void grep_file(const char *path, const char *pattern, int show_filename)
{
    static char buf[65536], line[LINE_LIMIT + 1];
    const char *filename = show_filename ? path : NULL;
    unsigned long long number = 0, count = 0, bytes = 0;
    int used = 0, sz;
    int fd = path ? api->sys_open(path, KAPI_O_RDONLY | KAPI_O_LARGEFILE) : 0;
    if (fd < 0) {
        if (fd == OS32_ERR_OVERFLOW) failed = 1;
        os32_out(fd == OS32_ERR_OVERFLOW ? os32_msg(M_TOO_LARGE) : os32_msg(M_MISSING), path);
        return;
    }
    while ((sz = api->sys_read(fd, buf, sizeof(buf))) > 0) {
        bytes += sz;
        for (int i = 0; i < sz;) {
            int n = sz - i;
            if (n > LINE_LIMIT - used) n = LINE_LIMIT - used;
            const char *nl = memchr(buf + i, '\n', n);
            if (nl) n = nl - (buf + i);
            memcpy(line + used, buf + i, n);
            used += n;
            i += n;
            /* 上限ぴったりの行は次の入力を見てから区切る。 */
            if (i < sz) {
                count += grep_line(line, used, pattern, filename, ++number);
                used = 0;
                if (buf[i] == '\n') i++;
            }
        }
    }
    if (path) api->sys_close(fd);
    if (sz < 0) {
        os32_out(os32_msg(M_READ_FAILED), path ? path : "(stdin)");
        failed = 1;
        return;
    }
    if (!bytes) return;
    if (used) /* the last line without a newline */
        count += grep_line(line, used, pattern, filename, ++number);
    if (count) any_match = 1;
    if (opt_count_only) {
        char digits[21];
        if (filename) os32_out("%s:", filename);
        os32_out("%s\n", os32_decimal64(digits, count));
    }
}

int main(int argc, char **argv, KernelAPI *kapi)
{
    int i;
    int pattern_idx = -1;
    int file_start = -1;
    int file_count;

    api = kapi;
    if (kapi->sys_isatty(1)) os32_msg_bind("app:grep", kapi->mem_alloc, MSG_GREP_BUF_BYTES);

    /* オプション解析 */
    for (i = 1; i < argc; i++) {
        if (argv[i][0] == '-' && argv[i][1] != '\0') {
            /* オプション文字列を1文字ずつ解析 (-inv 等の結合に対応) */
            int j;
            for (j = 1; argv[i][j]; j++) {
                switch (argv[i][j]) {
                case 'i': opt_ignore_case = 1; break;
                case 'n': opt_line_number = 1; break;
                case 'v': opt_invert = 1; break;
                case 'c': opt_count_only = 1; break;
                default:
                    os32_out(os32_msg(M_OPTION), argv[i][j]);
                    return 2;
                }
            }
        } else {
            /* 最初の非オプション引数がパターン */
            if (pattern_idx < 0) {
                pattern_idx = i;
            } else if (file_start < 0) {
                file_start = i;
            }
        }
    }

    if (pattern_idx < 0) {
        os32_out("Usage: grep [-invc] PATTERN [FILE...]\n");
        return 2;
    }

    if (file_start < 0) {
        /* パターンのみ: stdin から読む */
        if (api->sys_isatty(0)) {
            os32_out("Usage: grep [-invc] PATTERN [FILE...]\n");
            return 2;
        }
        grep_file(NULL, argv[pattern_idx], 0);
    } else {
        /* ファイル数をカウント */
        file_count = 0;
        for (i = file_start; i < argc; i++) {
            if (argv[i][0] != '-') file_count++;
        }

        for (i = file_start; i < argc; i++) {
            if (argv[i][0] == '-') continue; /* 遅延オプションをスキップ */
            grep_file(argv[i], argv[pattern_idx], (file_count > 1));
        }
    }

    return failed || !any_match;
}
