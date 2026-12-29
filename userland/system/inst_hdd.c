/* ======================================================================== */
/*  INST_HDD.C — インストーラの対象盤の検査と書き込み (cdinst / install 共通)  */
/*                                                                          */
/*  手順と規則は inst_hdd.h / inst_disk.h。「全検査 → 書く」の手本は         */
/*  userland/shell/cmd_hdprep.c。                                            */
/* ======================================================================== */

#include "msg_inst.h"
#include "msg/os32_msg.h"
#include "inst_hdd.h"
#include "sys/include/platform_install_boot.h"

static int ih_streq(const char *a, const char *b)
{
    while (*a && *a == *b) { a++; b++; }
    return *a == *b;
}

/* ルートと複数マウントを断り、承認後に外す prefix を記録する。 */
static int ih_check_mounts(KernelAPI *api, InstTarget *t)
{
    const char *device = hdprep_device_name(t->plan.drive);
    const char *rootdev = api->vfs_devname("/");
    t->mounts = api->dev_mount_count(t->plan.drive);
    int rc = hdprep_check_mounts(t->mounts, rootdev && ih_streq(rootdev, device));
    if (rc < 0) return inst_hdd_refused(api, inst_reason(rc), rc);
    t->umount[0] = 0;
    if (t->mounts == 0) return 0;
    const char *dev = hdprep_mount_device(api, device, t->umount);
    if (t->mounts == 1 && dev && ih_streq(dev, device)) return 0;
    inst_print(api->kprintf, ATTR_RED, M_INST_OTHER_MOUNT, device, t->mounts);
    return HDPREP_E_STILL_MOUNTED;
}

/* ---- 鍵 --------------------------------------------------------------- */

/* CR を返した直後か (CRLF の LF を捨てる)、覗いて戻した 1 バイト (-1 = 無し)。
 * inst_hdd_check が毎回戻す */
static int ih_last_cr;
static int ih_pushed = -1;

/* 非ブロックで 1 バイト。kbd → serial。-1 = 入力なし。実物のドライバは受けた
 * NUL を 0 で返すので、0 以上はすべて入力 (0 を「無し」と読むと NUL を含む
 * 行が ERASE に化ける) */
static int ih_poll(KernelAPI *api)
{
    int ch;
    if (ih_pushed >= 0) { ch = ih_pushed; ih_pushed = -1; return ch; }
    ch = api->kbd_trygetchar();
    if (ch < 0) ch = api->serial_trygetchar();
    return ch;
}

/* ih_poll + CRLF: CR の直後の LF は行末の一部として捨てる (-1 を返す) */
static int ih_poll_key(KernelAPI *api)
{
    int ch = ih_poll(api);
    if (ch < 0) return -1;
    if (ch == '\n' && ih_last_cr) { ih_last_cr = 0; return -1; }
    ih_last_cr = (ch == '\r') ? 1 : 0;
    return ch;
}

int inst_hdd_getkey(KernelAPI *api)
{
    int ch;
    do { ch = ih_poll_key(api); } while (ch < 0);
    return ch;
}

/* 1 字で決まる問いの直後の問い (cdinst の [0-3] の後の y/N) 用。最初の 1 字が
 * 行末 (CR / LF / CRLF) なら前の答えの行末として 1 回だけ捨てて次を返す
 * (端末の「1 + Enter」の Enter が y/N の答え = 取り消しにならない)。2 つめの
 * 行末はそのまま返す (= 取り消し)。NUL・ESC・その他の字は捨てない。
 * 規則は ERASE の行 (ih_read_line の skip_eol) と同じ: 届いている分も後から
 * 届く分も同じ扱いで、到着の時刻に左右されない */
int inst_hdd_getkey_after_key(KernelAPI *api)
{
    int ch = inst_hdd_getkey(api);
    if (ch == '\r' || ch == '\n') ch = inst_hdd_getkey(api);   /* CRLF の LF は捨て済み */
    return ch;
}

/* 1 行読む (CR か LF で終わり)。表示できる ASCII だけをそのまま受け、
 * それ以外 (NUL・BS・ESC などの制御文字) や長すぎる行は「一致しない行」にする。
 * ESC はその場で打ち切る。CR の後にもう届いている LF は同じ行末として捨てる
 * (後から届く LF は ih_poll_key が捨てる)。
 * skip_eol = 1: 最初の 1 字が行末 (CR / LF / CRLF) なら、それは前の問いの答えの
 * 行末として映さずに 1 回だけ読み捨てる (inst_hdd_ask_erase の注釈)。
 * 戻り値: 0 = buf に行 / -1 = 一致しない行 */
static int ih_read_line(KernelAPI *api, char *buf, int max, int skip_eol)
{
    int n = 0, bad = 0, ch;

    for (;;) {
        ch = inst_hdd_getkey(api);
        if (skip_eol) {
            skip_eol = 0;                /* 最初の 1 字だけ */
            if (ch == '\r' || ch == '\n') continue;   /* CRLF の LF は ih_poll_key が捨てる */
        }
        if (ch == '\r' || ch == '\n') break;
        if (ch == 0x1B) { bad = 1; break; }
        if (ch < 0x20 || ch > 0x7E) { bad = 1; continue; }
        api->kprintf(ATTR_WHITE, "%c", ch);
        if (n < max - 1) buf[n++] = (char)ch;
        else bad = 1;
    }
    if (ch == '\r') {
        ch = ih_poll_key(api);           /* 届いている LF なら捨てる */
        if (ch >= 0) ih_pushed = ch;     /* 別の字なら戻す */
    }
    buf[n] = '\0';
    api->kprintf(ATTR_WHITE, "%s", "\n");
    return bad ? -1 : 0;
}

int inst_hdd_ask_erase(KernelAPI *api, const InstTarget *t)
{
    static char line[INST_LINE_MAX];

    if (!t->erase_needed) return 0;
    const char *name = hdprep_device_name(t->plan.drive);
    inst_print(api->kprintf, ATTR_YELLOW, M_INST_ERASE_ALL, t->erase_description, name, name);
    api->kprintf(ATTR_YELLOW, os32_msg(M_INST_ERASE_PROMPT), name);
    /* y/N は 1 字で決まるので、y の後に打った Enter (端末が y と一緒に送る
     * CR / LF / CRLF) がまだ残っている。それを ERASE の空行と読むと、
     * 「y + Enter → ERASE + Enter」が必ず取り消しになる (シリアル端末の行送信)。
     * 規則: y の後の最初の行末 1 つは y の行末とみなして読み捨てる。もう届いて
     * いても (y\r\n を一度に受けた)、後から届いても (人が y の後で Enter を押した)
     * 同じ扱い — 「届いている分だけ読み捨て、後から届いた分は ERASE の行の先頭の
     * 空行として 1 回だけ無視する」のと結果は同じで、到着の時刻に左右されない。
     * 行末以外 (E・NUL・ESC など) が先に来れば何も捨てない (NUL は入力のまま)。
     * 2 つめの行末は ERASE の行の空行 = 取り消し (Enter だけで取り消すには、
     * y の後に Enter を押していなければ 2 回押すことになる: 安全側) */
    if (ih_read_line(api, line, INST_LINE_MAX, 1) != 0 || !ih_streq(line, INST_ERASE_WORD)) {
        api->kprintf(ATTR_WHITE, "%s", os32_msg(M_INST_NOT_ERASED));
        return t->erase_code;
    }
    return 0;
}

int inst_hdd_identify(KernelAPI *api)
{
    return platform_install_identify(api);
}

int inst_hdd_check(KernelAPI *api, InstTarget *t)
{
    ih_last_cr = 0;
    ih_pushed = -1;
    t->erase_needed = 0;
    t->erase_code = 0;

    int rc = platform_install_target(api, t);
    if (rc != 0) return rc;
    return ih_check_mounts(api, t);
}

int inst_hdd_check_media(KernelAPI *api, const InstTarget *t,
                         const u32 *asset_sizes, u32 kernel_len,
                         const InstNeed *need)
{
    InstRoom room;
    int rc;

    rc = platform_install_check_media(api, asset_sizes, kernel_len);
    if (rc != 0) return rc;
    rc = inst_check_space(t->plan.len, need, &room);   /* 失敗でも room は埋まる */
    api->kprintf(ATTR_WHITE,
                 "  space: need %u KiB / %u inodes, the area has %u KiB / %u inodes free\n",
                 room.need_blocks, room.need_inodes, room.free_blocks, room.free_inodes);
    if (rc != 0) return inst_hdd_refused(api, inst_reason(rc), rc);
    return 0;
}

int inst_hdd_release(KernelAPI *api, InstTarget *t)
{
    if (t->umount[0]) {
        int rc = api->sys_umount_checked(t->umount);
        if (rc < 0) {
            inst_print(api->kprintf, ATTR_RED, M_INST_UMOUNT, t->umount, rc);
            api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_NO_ERASE));
            return rc;
        }
    }
    if (api->dev_mount_count(t->plan.drive) != 0) {
        int rc = HDPREP_E_STILL_MOUNTED;
        if (!t->umount[0]) return inst_hdd_refused(api, inst_reason(rc), rc);
        inst_print(api->kprintf, ATTR_RED, M_INST_REFUSE, inst_reason(rc), rc);
        api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_NO_ERASE));
        return rc;
    }
    return 0;
}

void inst_hdd_incomplete(KernelAPI *api, const char *what, int rc)
{
    inst_print(api->kprintf, ATTR_RED, M_INST_INCOMPLETE, what, rc);
    api->kprintf(ATTR_RED, "%s", os32_msg(M_INST_RETRY));
}

int inst_hdd_prepare(KernelAPI *api, const InstTarget *t)
{
    int rc;

    /* ---- ext2 (区画表を読まずに範囲だけ) ---- */
    inst_print(api->kprintf, ATTR_CYAN, M_INST_FORMAT_EXT2,
                 t->plan.start, t->plan.len);
    rc = api->ext2_format_at(t->plan.drive, t->plan.start, t->plan.len);
    if (rc != 0) {
        inst_hdd_incomplete(api, os32_msg(M_INST_FORMAT_FAIL), rc);
        return rc < 0 ? rc : -1;
    }

    if (t->mode != INST_MODE_RECREATE) {
        rc = platform_hdprep_partition(api, &t->plan);
        if (rc != 0) {
            inst_hdd_incomplete(api, os32_msg(M_INST_TABLE), rc);
            return rc < 0 ? rc : -1;
        }
        api->kprintf(ATTR_GREEN, "%s", os32_msg(M_INST_VERIFIED));
    }

    /* ---- 通常のマウントで確認 (区画表 → platform_part_resolve → ext2) ---- */
    rc = api->sys_mount(INST_MOUNT, hdprep_device_name(t->plan.drive), "ext2");
    if (rc != 0) {
        inst_hdd_incomplete(api, os32_msg(M_INST_MOUNT_FAIL), rc);
        return rc < 0 ? rc : -1;
    }
    api->kprintf(ATTR_GREEN, "%s", os32_msg(M_INST_MOUNTED));
    return 0;
}

int inst_hdd_refused(KernelAPI *api, const char *reason, int code)
{
    inst_print(api->kprintf, ATTR_RED, M_INST_REFUSED,
                 reason, code);
    return code;
}

typedef struct {
    InstPrint out;
    u8 attr;
} InstOutput;

static void inst_text(void *ctx, const char *p, unsigned len)
{
    InstOutput *o = ctx;
    char buf[65];
    while (len) {
        unsigned n = len > 64 ? 64 : len;
        while (n < len && n && (p[n] & 0xc0) == 0x80) n--;
        if (!n) return;
        for (unsigned i = 0; i < n; i++) buf[i] = p[i];
        buf[n] = 0;
        o->out(o->attr, "%s", buf);
        p += n;
        len -= n;
    }
}

static void inst_arg(void *ctx, const char *spec, char conv, OS32_MsgArg arg)
{
    InstOutput *o = ctx;
    if (conv == 's') o->out(o->attr, spec, arg.s);
    else o->out(o->attr, spec, arg.i);
}

void inst_print_args(InstPrint out, u8 attr, const char *fmt, const char *en, ...)
{
    static const OS32_MsgSink sink = { inst_text, inst_arg };
    InstOutput output = {out, attr};
    OS32_MsgArg args[9];
    va_list ap;
    va_start(ap, en);
    int n = os32_msg_collect(en, ap, args);
    va_end(ap);
    os32_msg_walk(fmt, args, n, &sink, &output);
}

/* 大文字小文字を無視してサフィックス一致判定 */
static int str_endswith(const char *s, const char *suffix)
{
    int slen = 0, suflen = 0;
    const char *p;
    char c1, c2;

    for (p = s; *p; p++) slen++;
    for (p = suffix; *p; p++) suflen++;
#ifdef PLATFORM_INSTALL_STREAM_PACKAGE
    if (suflen != slen) return 0;
#else
    if (suflen > slen) return 0;
#endif

    p = s + slen - suflen;
    while (*suffix) {
        c1 = *p; c2 = *suffix;
        if (c1 >= 'A' && c1 <= 'Z') c1 += 32;
        if (c2 >= 'A' && c2 <= 'Z') c2 += 32;
        if (c1 != c2) return 0;
        p++;
        suffix++;
    }
    return 1;
}

int inst_boot_pkg_locate(KernelAPI *api, const char *path, PkgInfo *info,
                         u32 *positions, u32 *sizes)
{
    int i, ret;
    u32 comp_size, offset;
    for (i = 0; i < PLATFORM_BOOT_COUNT; i++) positions[i] = sizes[i] = 0;
    ret = pkg_parse(api, path, info);
    if (ret != PKG_OK) {
        api->kprintf(ATTR_RED, os32_msg(M_BOOT_PARSE), ret);
        return ret;
    }

    /* BOOT.PKGは非圧縮でなければならない */
    if (info->header.flags & PKG_FLAG_LZSS) {
        api->kprintf(ATTR_RED, "%s\n", os32_msg(M_COMPRESSED));
        return PKG_ERR_CORRUPT;
    }

    comp_size = info->header.comp_size;
    if (comp_size == 0) {
        api->kprintf(ATTR_RED, "%s\n", os32_msg(M_NO_DATA));
        return PKG_ERR_CORRUPT;
    }
    offset = 0;
    for (i = 0; i < info->entry_count; i++) {
        const PkgEntry *ent = &info->entries[i];
        if (ent->type != PKG_TYPE_FILE) continue;
        if (ent->size > comp_size - offset) {
            api->kprintf(ATTR_RED, "%s\n", os32_msg(M_MISMATCH));
            return PKG_ERR_CORRUPT;
        }
        for (int j = 0; j < PLATFORM_BOOT_COUNT; j++) {
            if (str_endswith(ent->path, platform_boot_entries[j])) {
#ifdef PLATFORM_INSTALL_STREAM_PACKAGE
                if (!ent->size || sizes[j]) {
                    api->kprintf(ATTR_RED, os32_msg(M_DUPLICATE), ent->path);
                    return PKG_ERR_CORRUPT;
                }
#endif
                positions[j] = info->data_offset + offset;
                sizes[j] = ent->size;
                break;
            }
        }
        offset += ent->size;
    }
    for (i = 0; i < PLATFORM_BOOT_COUNT; i++) {
        if (positions[i]) continue;
        api->kprintf(ATTR_RED, os32_msg(M_LACKS_FILE), platform_boot_entries[i]);
        return PKG_ERR_CORRUPT;
    }
    return 0;
}
