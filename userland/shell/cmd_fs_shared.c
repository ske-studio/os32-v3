#include "ls.h"
#include "msg_sh.h"
#include "msg/os32_msg.h"
/* ======================================================================== */
/*  CMD_FS_SHARED.C — ファイル/ディレクトリ操作コマンド 共通ユーティリティ    */
/*                                                                          */
/*  cmd_dir.c / cmd_file.c で共有するヘルパー関数群。                        */
/*  以前は cmd_fs_shared.h 内に static 実装として置かれていたが、             */
/*  バイナリ重複を避けるため .c ファイルに移動した。                          */
/* ======================================================================== */
#include "shell.h"
#include "cmd_fs_shared.h"

/* ======================================================================== */
/*  skip_space — 先頭の空白文字をスキップしてポインタを返す                   */
/* ======================================================================== */
const char *fs_skip_space(const char *s)
{
    while (*s == ' ') s++;
    return s;
}

/* ======================================================================== */
/*  dummy_ls_cb — is_dir() 判定用のダミーコールバック                        */
/* ======================================================================== */
void fs_dummy_ls_cb(const DirEntry_Ext *entry, void *ctx)
{
    (void)entry;
    *(int *)ctx = 1;
}

/* ======================================================================== */
/*  fs_ls_says_dir — 列挙による種別の**代替**判定 (stat が使えない FS 用)     */
/*                                                                          */
/*  戻り値  1 = ディレクトリだと分かった                                     */
/*          0 = ディレクトリではないと分かった                               */
/*         -1 = **判定できない** (列挙が読めなかった)                        */
/*                                                                          */
/*  列挙は「読めたか」しか答えない。`OS32_ERR_IO` (途中で切れた) や          */
/*  `OS32_ERR_FULL` (件数上限) を「ディレクトリではない」に畳むと、          */
/*  `cp -r src dir` が `dir/src/` ではなく `dir/` 直下へ展開して既存の       */
/*  ファイルを上書きする (Codex 実装レビュー 往復 3 の B5)。読めなかったのか  */
/*  ディレクトリでないのかを必ず区別する。                                   */
/* ======================================================================== */
static int fs_ls_says_dir(const char *path)
{
    int found = 0;
    int rc = os32_ls(path, fs_dummy_ls_cb, &found);

    if (rc == 0) return 1;
    if (rc == OS32_ERR_NOTDIR) return 0;
    if (rc == OS32_ERR_NOTFOUND) return 0;
    return -1;                      /* IO / FULL など = 読めなかった */
}

/* ======================================================================== */
/*  fs_path_kind — パス種別を判定 (stat が正。列挙は代替にしか使わない)       */
/* ======================================================================== */
int fs_path_kind(const char *path)
{
    OS32_Stat64 st;
    int rc = g_api->sys_stat64(path, &st, sizeof(st));
    if (rc == 0) {
        return ((st.st_mode & OS_S_IFMT) == OS_S_IFDIR) ? FS_KIND_DIR : FS_KIND_FILE;
    }
    if (rc == OS32_ERR_NOTFOUND || rc == OS32_ERR_HOSTDOWN) return rc;
    /* stat が使えない FS のためだけの代替。判定できなければ stat の
     * エラーをそのまま返す (「ディレクトリではない」と言い切らない)。 */
    if (fs_ls_says_dir(path) > 0) return FS_KIND_DIR;
    return rc;
}

/* ======================================================================== */
/*  fs_is_dir — 指定パスがディレクトリか                                     */
/*                                                                          */
/*  **型で判定する** (fs_path_kind 経由)。以前は `sys_ls` が 0 を返すことを   */
/*  条件にしていたので、1000 件を越える / 途中で I/O が切れるディレクトリを   */
/*  「ディレクトリではない」と答えていた (B5)。                              */
/*                                                                          */
/*  種別が分からないときは 0 を返す (従来と同じ真偽の形)。呼び手が            */
/*  「不明」を扱いたい場合は fs_path_kind() の負の戻り値を見ること。          */
/*                                                                          */
/*  2026-09-16: cp / mv / rm は「不明」を断る必要があるので                   */
/*  cmd_file.c の file_kind_or_refuse() (= fs_path_kind) へ移った。          */
/*  真偽で足りる新しい呼び手だけがここを使うこと (TASK_FS_TYPE §3)。         */
/* ======================================================================== */
int fs_is_dir(const char *path)
{
    return fs_path_kind(path) == FS_KIND_DIR;
}

/* ======================================================================== */
/*  fs_strerror — OS32_ERR_* → メッセージ                                    */
/* ======================================================================== */
const char *fs_strerror(int rc)
{
    switch (rc) {
    case 0:                 return os32_msg(M_FS_SUCCESS);
    case OS32_ERR_IO:       return os32_msg(M_FS_IO);
    case OS32_ERR_NOTFOUND: return os32_msg(M_FS_NOTFOUND);
    case OS32_ERR_NOMOUNT:  return os32_msg(M_FS_NOMOUNT);
    case OS32_ERR_NOSPC:    return os32_msg(M_FS_NOSPC);
    case OS32_ERR_EXIST:    return os32_msg(M_FS_EXIST);
    case OS32_ERR_NOTDIR:   return os32_msg(M_FS_NOTDIR);
    case OS32_ERR_NOTEMPTY: return os32_msg(M_FS_NOTEMPTY);
    case OS32_ERR_ISDIR:    return os32_msg(M_FS_ISDIR);
    case OS32_ERR_INVAL:    return os32_msg(M_FS_INVAL);
    case OS32_ERR_STALE:    return os32_msg(M_FS_STALE);
    case OS32_ERR_ROFS:     return os32_msg(M_FS_ROFS);
    case OS32_ERR_HOSTDOWN: return os32_msg(M_FS_HOSTDOWN);
    case OS32_ERR_OVERFLOW: return os32_msg(M_FS_OVERFLOW);
    case OS32_ERR_TIMEOUT:  return os32_msg(M_FS_TIMEOUT);
    case OS32_ERR_NAMETOOLONG: return os32_msg(M_FS_NAMETOOLONG);
    case OS32_ERR_BUSY:     return os32_msg(M_FS_BUSY);
    default:                return os32_msg(M_FS_UNKNOWN);
    }
}

/* ======================================================================== */
/*  get_basename — パス文字列から末尾のファイル名部分を取得                   */
/* ======================================================================== */
const char *get_basename(const char *path)
{
    const char *p = path;
    const char *base = path;
    while (*p) {
        if (*p == '/' || *p == '\\') base = p + 1;
        p++;
    }
    return base;
}

/* ======================================================================== */
/*  fs_append_basename — dst_path の末尾に src_path のベース名を追加          */
/* ======================================================================== */
void fs_append_basename(char *dst_path, const char *src_path)
{
    int dlen;
    const char *base;

    base = get_basename(src_path);
    dlen = strlen(dst_path);
    if (dlen > 0 && dst_path[dlen - 1] != '/' && dlen < PATH_MAX_LEN - 1) {
        strncat(dst_path, "/", PATH_MAX_LEN - dlen - 1);
    }
    strncat(dst_path, base, PATH_MAX_LEN - strlen(dst_path) - 1);
}

/* ======================================================================== */
/*  fs_join_path — dir_path と name を結合して dst_path に格納                */
/* ======================================================================== */
/* I-3: 戻り値 0 = OK / **-1 = 収まらない**。以前は黙って切り詰めていたので、
 * 長い名前の mv が別の宛先 (`D/abcd` 等) を上書きして元を削除していた。
 * 呼び手は負を見たら `path too long` で中止すること。 */
int fs_join_path(char *dst_path, const char *dir_path, const char *name)
{
    int dlen, nlen;

    dlen = strlen(dir_path);
    nlen = strlen(name);
    if (dlen > PATH_MAX_LEN - 1) { dst_path[0] = '\0'; return -1; }

    strncpy(dst_path, dir_path, PATH_MAX_LEN - 1);
    dst_path[PATH_MAX_LEN - 1] = '\0';
    if (dlen > 0 && dst_path[dlen - 1] != '/') {
        if (dlen + 1 > PATH_MAX_LEN - 1) { dst_path[0] = '\0'; return -1; }
        dst_path[dlen] = '/';
        dst_path[dlen + 1] = '\0';
        dlen++;
    }
    if (dlen + nlen > PATH_MAX_LEN - 1) { dst_path[0] = '\0'; return -1; }
    strncat(dst_path, name, PATH_MAX_LEN - dlen - 1);
    return 0;
}

/* ======================================================================== */
/*  fs_parse_two_args — コマンド文字列から2つの引数を取り出す                 */
/*                                                                          */
/*  cmd + skip 位置から空白区切りで arg1, arg2 を切り出す。                   */
/*  両方取れたら 1、片方でも空なら 0 を返す。                                */
/* ======================================================================== */
int fs_parse_two_args(const char *cmd, int skip, char *arg1, char *arg2)
{
    const char *p = fs_skip_space(cmd + skip);
    int i = 0;
    while (*p && *p != ' ' && i < 255) arg1[i++] = *p++;
    arg1[i] = '\0';
    p = fs_skip_space(p);
    i = 0;
    while (*p && *p != ' ' && i < 255) arg2[i++] = *p++;
    arg2[i] = '\0';
    return (arg1[0] && arg2[0]);
}

/* ======================================================================== */
/*  format_size — 数値をサイズ文字列に変換 (右寄せなし、素の数字)             */
/* ======================================================================== */
void format_size(u32 size, char *buf, int max_len)
{
    int pos = 0, i;
    char temp[16];
    u32 s = size;
    (void)max_len;
    if (s == 0) temp[pos++] = '0';
    while (s > 0) { temp[pos++] = '0' + (s % 10); s /= 10; }
    for (i = 0; i < pos / 2; i++) {
        char t = temp[i];
        temp[i] = temp[pos - 1 - i];
        temp[pos - 1 - i] = t;
    }
    for (i = 0; i < pos; i++) buf[i] = temp[i];
    buf[pos] = '\0';
}
