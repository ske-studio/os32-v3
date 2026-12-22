/* Rust keeps only the current candidate list. Keep the chosen surfaces in
 * segment order so moving focus never discards an earlier choice. */
#include "kkc.h"

static struct {
    KkcSeg seg[KKC_MAX_SEG];
    u8 choice[KKC_MAX_SEG];
    int first, focus, count;
    int offset[KKC_MAX_SEG + 1];
    char text[2 * IME_COMMIT_CAP];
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
    g_ime.candidate_idx = bun.choice[i];
    g_ime.page = g_ime.candidate_idx / g_ime.per_page;
}

static int bun_start(void)
{
    static const u8 cut[KKC_MAX_CHARS + 1];
    Kkc *k = ime_kkc_active();
    if (!k || kkc_feed(k, (const u8 *)g_ime.kana_buf, g_ime.kana_len) <= 0)
        return 0;
    bun.count = kkc_convert(k, cut, bun.seg, KKC_MAX_SEG);
    if (bun.count <= 0) return 0;
    bun.first = 0;
    for (int i = 0; i < bun.count; i++) {
        if (kkc_cands(k, i) <= 0) return 0;
        int off = bun.offset[i];
        int n = kkc_text(k, 0, bun.text + off, sizeof(bun.text) - off);
        if (n <= 0 || n >= (int)sizeof(g_ime.commit_buf)) return 0;
        bun.offset[i + 1] = off + n + 1;
        bun.choice[i] = 0;
    }
    bun_focus(0);
    g_ime.convert_len = 0;
    g_ime.converting = IME_BUNSETSU;
    g_ime.state = IME_ST_CONVERT;
    preedit_draw();
    return 1;
}

static int bun_select(int index)
{
    char text[sizeof(g_ime.commit_buf)];
    int n = kkc_text(ime_kkc_active(), index, text, sizeof(text));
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

static void bun_close_list(void)
{
    if (g_ime.state != IME_ST_CANDLIST) return;
    candlist_clear();
    tvram_set_scroll_reserve(1);
    g_ime.state = IME_ST_CONVERT;
}

/* Consume the corresponding reading too, so ESC after a split cannot
 * reintroduce text already delivered to the application. */
static void bun_commit(void)
{
    bun_close_list();
    int i = bun.first, bytes = 0, chars = bun.seg[i].start;
    g_ime.commit_pos = g_ime.commit_len = 0;
    for (; i < bun.count; i++) {
        int n = bun.offset[i + 1] - bun.offset[i] - 1;
        if (g_ime.commit_len + n >= (int)sizeof(g_ime.commit_buf)) break;
        kmemcpy(g_ime.commit_buf + g_ime.commit_len, bun.text + bun.offset[i], n);
        g_ime.commit_len += n;
        while (chars < bun.seg[i].end) {
            do { bytes++; } while (UTF8_IS_CONT((u8)g_ime.kana_buf[bytes]));
            chars++;
        }
    }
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
    if (scan == KEY_NFER || (scan >= KEY_F6 && scan <= KEY_F10)) return 0;
    if (g_ime.key_shift && (scan == KEY_LEFT || scan == KEY_RIGHT)) {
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
    } else if (scan == KEY_LEFT || scan == KEY_RIGHT || scan == KEY_ROLLUP || scan == KEY_ROLLDOWN) {
        int page = g_ime.page + ((scan == KEY_LEFT || scan == KEY_ROLLUP) ? -1 : 1);
        int i = page * g_ime.per_page;
        if (list && i >= 0 && i < g_ime.result_count) bun_select(i);
    } else if (scan == KEY_DOWN) {
        return 0;
    } else if (ascii == ASCII_ESC || scan == KEY_BS) {
        if (list) bun_close_list();
        else {
            g_ime.state = IME_ST_INPUT;
            g_ime.converting = g_ime.result_count = g_ime.candidate_idx = 0;
        }
    } else {
        bun_commit();
        if (g_ime.converting || scan == KEY_RETURN) return 1;
        return candidate_next(ascii, scan);
    }
    preedit_draw();
    return 0;
}
