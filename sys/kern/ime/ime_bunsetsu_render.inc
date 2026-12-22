/* Keep the focus visible. Drop whole segments at the left edge, clip
 * at character boundaries on the right, and leave room for (nn/nn). */
#define BUN_REVERSE 0x04
#define BUN_UNDERLINE 0x08

static int bun_draw_text(const char *text, int x, int y, int limit, u8 attr, int measure)
{
    const u8 *p = (const u8 *)text;
    while (*p) {
        utf8_decode_t d = utf8_decode(p);
        int width = unicode_to_ank(d.codepoint) ? 1 : 2;
        if (x + width > limit) break;
        if (!measure) g_ime.render->putw(x, y, d.codepoint, attr);
        x += width;
        p += d.bytes_used;
    }
    return x;
}

static int bun_draw(int x)
{
    int limit = ime_display_cols() - IME_COUNT_TEXT_COLS - 1;
    int start = bun.focus, y = ime_display_preedit_row();
    int width = 0;
    for (int i = bun.focus; i >= bun.first; i--) {
        width += bun_draw_text(bun.text + bun.offset[i], 0, y, ime_display_cols(), 0, 1);
        if (x + width > limit) break;
        start = i;
    }
    for (int i = start; i < bun.count; i++) {
        u8 attr = i == bun.focus ? ATTR_YELLOW | BUN_REVERSE : ATTR_WHITE | BUN_UNDERLINE;
        x = bun_draw_text(bun.text + bun.offset[i], x, y, limit, attr, 0);
        if (i >= bun.focus && x >= limit - 1) break;
    }
    return x;
}

static void bun_draw_candidate(int index, int x, int y, u8 attr)
{
    char text[IME_COMMIT_CAP];
    if (kkc_text(ime_kkc_active(), index, text, sizeof(text)) > 0)
        bun_draw_text(text, x + IME_CAND_LABEL_COLS, y, x + IME_CAND_COL_WIDTH, attr, 0);
}
