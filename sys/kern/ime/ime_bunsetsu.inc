/* Rust keeps only the current candidate list. Keep the chosen surfaces in
 * segment order so moving focus never discards an earlier choice. */
#include "kkc.h"

static struct {
    KkcSeg seg[KKC_MAX_SEG];
    u8 choice[KKC_MAX_SEG];
    int first, focus, count;
    int offset[KKC_MAX_SEG + 1];
    char text[2 * IME_COMMIT_CAP];
    struct {
        char yomi[37], surf[32];
    } head[KKC_MAX_SEG];
    KkcSeg initial[KKC_MAX_SEG];
    int initial_count;
    char original[2 * IME_COMMIT_CAP];
    u8 cut[KKC_MAX_CHARS + 1];
} bun;

static void bun_feed(void)
{
    Kkc *k = ime_kkc_active();
    if (k) kkc_feed(k, (const u8 *)g_ime.kana_buf, g_ime.kana_len);
}

static void bun_focus(int i)
{
    bun.focus = i;
    g_ime.result_count = kkc_cands(ime_kkc_active(), i);
    /* The preceding path can reorder even with its boundaries fixed. */
    if (bun.choice[i] == KKC_MAX_CAND) {
        char text[IME_COMMIT_CAP];
        bun.choice[i] = 0;
        for (int j = 0; j < g_ime.result_count; j++) {
            if (kkc_text(ime_kkc_active(), j, text, sizeof(text)) > 0 &&
                !kstrcmp(text, bun.text + bun.offset[i])) {
                bun.choice[i] = j;
                break;
            }
        }
    }
    g_ime.candidate_idx = bun.choice[i];
    g_ime.page = g_ime.candidate_idx / g_ime.per_page;
}

static void bun_head(int i, int index)
{
    if (kkc_head(ime_kkc_active(), index, bun.head[i].yomi, sizeof(bun.head[i].yomi),
                 bun.head[i].surf, sizeof(bun.head[i].surf)) < 0)
        bun.head[i].yomi[0] = 0;
}

/* Stage the suffix until every surface fits. convert invalidates the
 * Rust list even on failure, so retain the last successful constraints. */
static int bun_convert(Kkc *k, const u8 *cut, int from)
{
    KkcSeg seg[KKC_MAX_SEG];
    char text[sizeof(bun.text)];
    int count = kkc_convert(k, cut, seg, KKC_MAX_SEG);
    if (count <= from) return 0;
    int base = bun.offset[from], off = base;
    for (int i = from; i < count; i++) {
        if (kkc_cands(k, i) <= 0) return 0;
        int n = kkc_text(k, 0, text + off, sizeof(text) - off);
        if (n <= 0 || n >= IME_COMMIT_CAP) return 0;
        off += n + 1;
    }
    kmemcpy(bun.text + base, text + base, off - base);
    kmemcpy(bun.cut, cut, sizeof(bun.cut));
    for (int i = bun.first; i < from; i++) bun.choice[i] = KKC_MAX_CAND;
    bun.count = count;
    for (int i = from; i < count; i++) {
        bun.seg[i] = seg[i];
        bun.offset[i + 1] = bun.offset[i] + kstrlen(text + bun.offset[i]) + 1;
        bun.choice[i] = 0;
        kkc_cands(k, i);
        bun_head(i, 0);
    }
    return 1;
}

static void bun_resize(int delta)
{
    int i = bun.focus, end = bun.seg[i].end + delta;
    if (end <= bun.seg[i].start || end > bun.seg[bun.count - 1].end) return;
    u8 cut[KKC_MAX_CHARS + 1] = {0};
    for (int j = 1; j < end; j++) cut[j] = 2;
    for (int j = 0; j < i; j++) cut[bun.seg[j].end] = 1;
    cut[end] = 1;
    Kkc *k = ime_kkc_active();
    if (!bun_convert(k, cut, i))
        kkc_convert(k, bun.cut, bun.seg, KKC_MAX_SEG);
    bun_focus(i);
}

static int bun_add(void *ctx, const char *yomi, const char *surf)
{
    int n = kkc_add_word(ctx, (const u8 *)yomi, kstrlen(yomi),
                         (const u8 *)surf, kstrlen(surf));
    return n == KKC_E_FULL ? -1 : 0;
}

static int bun_start(void)
{
    static const u8 cut[KKC_MAX_CHARS + 1];
    Kkc *k = ime_kkc_active();
    if (!k || kkc_feed(k, (const u8 *)g_ime.kana_buf, g_ime.kana_len) <= 0)
        return 0;
    fep_store_user_scan(&g_ime.store, g_ime.kana_buf, bun_add, k);
    if (!bun_convert(k, cut, 0)) return 0;
    bun.first = 0;
    bun.initial_count = bun.count;
    kmemcpy(bun.initial, bun.seg, bun.count * sizeof(KkcSeg));
    kmemcpy(bun.original, bun.text, bun.offset[bun.count]);
    bun_focus(0);
    g_ime.convert_len = 0;
    g_ime.converting = IME_BUNSETSU;
    g_ime.state = IME_ST_CONVERT;
    preedit_draw();
    return 1;
}

static int bun_replace(const char *text, int n, int index)
{
    int i = bun.focus;
    int tail = bun.offset[i + 1];
    int delta = bun.offset[i] + n + 1 - tail;
    int end = bun.offset[bun.count];
    if (n <= 0 || end + delta > (int)sizeof(bun.text)) return 0;
    if (delta > 0) {
        for (int j = end - 1; j >= tail; j--) bun.text[j + delta] = bun.text[j];
    } else if (delta < 0) {
        for (int j = tail; j < end; j++) bun.text[j + delta] = bun.text[j];
    }
    kmemcpy(bun.text + bun.offset[i], text, n + 1);
    for (int j = i + 1; j <= bun.count; j++) bun.offset[j] += delta;
    bun.choice[i] = g_ime.candidate_idx = index;
    g_ime.page = index / g_ime.per_page;
    return 1;
}

static int bun_select(int index)
{
    char text[IME_COMMIT_CAP];
    int n = kkc_text(ime_kkc_active(), index, text, sizeof(text));
    if (!bun_replace(text, n, index)) return 0;
    bun_head(bun.focus, index);
    return 1;
}

static void bun_close_list(void)
{
    if (g_ime.state != IME_ST_CANDLIST) return;
    candlist_clear();
    tvram_set_scroll_reserve(1);
    g_ime.state = IME_ST_CONVERT;
}

static int bun_byte(int pos)
{
    int b = 0;
    for (int j = bun.seg[bun.first].start; j < pos; j++)
        b += utf8_decode((const u8 *)g_ime.kana_buf + b).bytes_used;
    return b;
}

static void bun_post(u8 key)
{
    bun_close_list();
    if (key == KEY_F9) return; /* Reserved in the single-segment key map. */
    int i = bun.focus;
    int start = bun_byte(bun.seg[i].start), end = bun_byte(bun.seg[i].end);
    char *text = g_ime.post_buf;
    if (key == KEY_F10) {
        if (g_ime.raw_off) return;
        /* Include the whole spelling of any partially covered group. */
        int a = 0, b = 0;
        for (int j = 0; j < g_ime.seg_n; j++) {
            b = g_ime.seg_raw[j];
            if (g_ime.seg_kana[j] <= start) a = b;
            if (g_ime.seg_kana[j] >= end) break;
        }
        kmemcpy(text, g_ime.raw_buf + a, b - a);
        text[b - a] = 0;
    } else {
        char kana[IME_KANA_CAP];
        kmemcpy(kana, g_ime.kana_buf + start, end - start);
        kana[end - start] = 0;
        if (key == KEY_F7 || key == KEY_F8) ime_hira_to_kata(kana);
        if (key == KEY_F8) post_halfwidth(kana);
        else kstrcpy(text, kana);
    }
    if (bun_replace(text, kstrlen(text), 0)) bun.head[i].yomi[0] = 0;
}

static int bun_changed(int i)
{
    const char *p = bun.original;
    for (int j = 0; j < bun.initial_count; j++) {
        if (bun.initial[j].start == bun.seg[i].start && bun.initial[j].end == bun.seg[i].end)
            return kstrcmp(p, bun.text + bun.offset[i]) != 0;
        p += kstrlen(p) + 1;
    }
    return 1;
}

/* Consume the corresponding reading too, so ESC after a split cannot
 * reintroduce text already delivered to the application. */
static void bun_commit(int limit)
{
    bun_close_list();
    int i = bun.first;
    g_ime.commit_pos = g_ime.commit_len = 0;
    for (; i < limit; i++) {
        int n = bun.offset[i + 1] - bun.offset[i] - 1;
        if (g_ime.commit_len + n >= (int)sizeof(g_ime.commit_buf)) break;
        if (bun_changed(i) && bun.head[i].yomi[0] && kstrcmp(bun.head[i].yomi, bun.head[i].surf))
            fep_store_learn(&g_ime.store, bun.head[i].yomi, bun.head[i].surf);
        kmemcpy(g_ime.commit_buf + g_ime.commit_len, bun.text + bun.offset[i], n);
        g_ime.commit_len += n;
    }
    int bytes = bun_byte(bun.seg[i - 1].end);
    g_ime.commit_buf[g_ime.commit_len] = 0;
    g_ime.kana_len -= bytes;
    for (int j = 0; j <= g_ime.kana_len; j++)
        g_ime.kana_buf[j] = g_ime.kana_buf[j + bytes];
    spell_consume(bytes);
    bun.first = i;
    if (i < bun.count) {
        bun_focus(i);
    } else {
        g_ime.state = IME_ST_INPUT;
        g_ime.converting = g_ime.result_count = g_ime.candidate_idx = 0;
    }
    preedit_draw();
}

static int bun_key(u8 ascii, u8 scan)
{
    int list = g_ime.state == IME_ST_CANDLIST;
    int index = g_ime.candidate_idx;
    if (scan == KEY_NFER || (scan >= KEY_F6 && scan <= KEY_F10)) {
        bun_post(scan);
    } else if (g_ime.key_shift && (scan == KEY_LEFT || scan == KEY_RIGHT)) {
        bun_close_list();
        int i = bun.focus + (scan == KEY_LEFT ? -1 : 1);
        if (i >= bun.first && i < bun.count) bun_focus(i);
    } else if (list && ascii >= '1' && ascii <= '9') {
        int i = g_ime.page * g_ime.per_page + ascii - '1';
        if (i < g_ime.result_count && bun_select(i)) {
            bun_close_list();
            if (bun.focus + 1 < bun.count) bun_focus(bun.focus + 1);
        }
    } else if (!list && (scan == KEY_UP || scan == KEY_XFER)) {
        candlist_save();
        g_ime.state = IME_ST_CANDLIST;
        tvram_set_scroll_reserve(4);
    } else if (scan == KEY_SPACE || (list && (scan == KEY_UP || scan == KEY_DOWN || scan == KEY_XFER))) {
        int n = g_ime.result_count;
        bun_select((index + (scan == KEY_UP ? n - 1 : 1)) % n);
    } else if (!list && (scan == KEY_LEFT || scan == KEY_RIGHT)) {
        bun_resize(scan == KEY_LEFT ? -1 : 1);
    } else if (scan == KEY_LEFT || scan == KEY_RIGHT || scan == KEY_ROLLUP || scan == KEY_ROLLDOWN) {
        int page = g_ime.page + ((scan == KEY_LEFT || scan == KEY_ROLLUP) ? -1 : 1);
        int i = page * g_ime.per_page;
        if (list && i >= 0 && i < g_ime.result_count) bun_select(i);
    } else if (scan == KEY_DOWN) {
        bun_commit(bun.focus + 1);
        return 1;
    } else if (ascii == ASCII_ESC || scan == KEY_BS) {
        if (list) bun_close_list();
        else {
            g_ime.state = IME_ST_INPUT;
            g_ime.converting = g_ime.result_count = g_ime.candidate_idx = 0;
        }
    } else {
        bun_commit(bun.count);
        if (g_ime.converting || scan == KEY_RETURN) return 1;
        return candidate_next(ascii, scan);
    }
    preedit_draw();
    return 0;
}
