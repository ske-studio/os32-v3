/* Each segment ends at a byte offset in both buffers. A partially
 * deleted segment keeps its entire spelling until the last kana goes. */
static void ime_spell_reset(void)
{
    g_ime.seg_n = g_ime.raw_len = g_ime.raw_off = 0;
    g_ime.post_buf[0] = 0;
}

static void spell_append(char c)
{
    if (g_ime.raw_off) return;
    if (g_ime.raw_len == sizeof(g_ime.raw_buf) - 1) {
        g_ime.raw_off = 1;
        return;
    }
    g_ime.raw_buf[g_ime.raw_len++] = c;
}

static void spell_segment(void)
{
    if (g_ime.raw_off) return;
    int i = g_ime.seg_n++;
    g_ime.seg_kana[i] = g_ime.kana_len;
    g_ime.seg_raw[i] = g_ime.raw_len - kstrlen(g_ime.rk.preedit);
}

static void spell_trim(void)
{
    if (!g_ime.kana_len && !g_ime.rk.preedit[0]) {
        ime_spell_reset();
        return;
    }
    if (g_ime.raw_off) return;
    /* BS removes one character. Only the final segment can disappear. */
    if (g_ime.seg_n > 1 && g_ime.seg_kana[g_ime.seg_n - 2] == g_ime.kana_len)
        g_ime.seg_n--;
    int n = g_ime.seg_n;
    if (n) g_ime.seg_kana[n - 1] = g_ime.kana_len;
    /* The tail may also hold letters that romkana dropped (the s of "sky"),
     * so a pending BS removes the last letter instead of recounting. */
    if (g_ime.rk.preedit[0]) g_ime.raw_len--;
    else g_ime.raw_len = n ? g_ime.seg_raw[n - 1] : 0;
}

static void spell_consume(int bytes)
{
    if (!g_ime.kana_len && !g_ime.rk.preedit[0]) {
        ime_spell_reset();
        return;
    }
    if (g_ime.raw_off) return;
    int n = 0;
    while (n < g_ime.seg_n && g_ime.seg_kana[n] <= bytes) n++;
    int raw = n ? g_ime.seg_raw[n - 1] : 0;
    g_ime.raw_len -= raw;
    for (int i = 0; i < g_ime.raw_len; i++)
        g_ime.raw_buf[i] = g_ime.raw_buf[i + raw];
    g_ime.seg_n -= n;
    for (int i = 0; i < g_ime.seg_n; i++) {
        g_ime.seg_kana[i] = g_ime.seg_kana[i + n] - bytes;
        g_ime.seg_raw[i] = g_ime.seg_raw[i + n] - raw;
    }
}

/* U+30A1..U+30F6. Voiced and semi-voiced kana take two UTF-8 characters. */
static void post_halfwidth(const char *kata)
{
    static const char half[][2 * UTF8_LEN3 + 1] = {
        "ｧ","ｱ","ｨ","ｲ","ｩ","ｳ","ｪ","ｴ","ｫ","ｵ",
        "ｶ","ｶﾞ","ｷ","ｷﾞ","ｸ","ｸﾞ","ｹ","ｹﾞ","ｺ","ｺﾞ",
        "ｻ","ｻﾞ","ｼ","ｼﾞ","ｽ","ｽﾞ","ｾ","ｾﾞ","ｿ","ｿﾞ",
        "ﾀ","ﾀﾞ","ﾁ","ﾁﾞ","ｯ","ﾂ","ﾂﾞ","ﾃ","ﾃﾞ","ﾄ","ﾄﾞ",
        "ﾅ","ﾆ","ﾇ","ﾈ","ﾉ",
        "ﾊ","ﾊﾞ","ﾊﾟ","ﾋ","ﾋﾞ","ﾋﾟ","ﾌ","ﾌﾞ","ﾌﾟ","ﾍ","ﾍﾞ","ﾍﾟ","ﾎ","ﾎﾞ","ﾎﾟ",
        "ﾏ","ﾐ","ﾑ","ﾒ","ﾓ","ｬ","ﾔ","ｭ","ﾕ","ｮ","ﾖ",
        "ﾗ","ﾘ","ﾙ","ﾚ","ﾛ","ﾜ","ﾜ","ｲ","ｴ","ｦ","ﾝ","ｳﾞ","ｶ","ｹ"
    };
    char *out = g_ime.post_buf;
    const u8 *p = (const u8 *)kata;
    while (*p) {
        utf8_decode_t d = utf8_decode(p);
        u32 index = d.codepoint - UCS_KATAKANA_FIRST;
        const char *s = NULL;
        if (index < sizeof(half) / sizeof(half[0])) s = half[index];
        else if (d.codepoint == 0x30fc) s = "ｰ";
        else if (d.codepoint == 0x3001) s = "､";
        else if (d.codepoint == 0x3002) s = "｡";
        else if (d.codepoint == 0x300c) s = "｢";
        else if (d.codepoint == 0x300d) s = "｣";
        int len = s ? (int)kstrlen(s) : d.bytes_used;
        kmemcpy(out, s ? s : (const char *)p, len);
        out += len;
        p += d.bytes_used;
    }
    *out = 0;
}

static void post_start(u8 key)
{
    if (key == KEY_F10 && g_ime.raw_off) return;
    if (ime_rk_flush_n(&g_ime.rk)) {
        append_rk_output();
        if (key == KEY_F10 && g_ime.raw_off) {
            preedit_draw();
            return;
        }
    }
    if (key != KEY_F10) {
        ime_rk_init(&g_ime.rk);
        spell_trim();
    }
    if (g_ime.state == IME_ST_CANDLIST) {
        candlist_clear();
        tvram_set_scroll_reserve(1);
    }
    g_ime.converting = 0;
    g_ime.result_count = g_ime.candidate_idx = g_ime.convert_len = 0;
    if (key == KEY_F10) {
        kmemcpy(g_ime.post_buf, g_ime.raw_buf, g_ime.raw_len);
        g_ime.post_buf[g_ime.raw_len] = 0;
    } else if (key == KEY_F8) {
        char kata[sizeof(g_ime.kana_buf)];
        kstrcpy(kata, g_ime.kana_buf);
        ime_hira_to_kata(kata);
        post_halfwidth(kata);
    } else {
        kstrcpy(g_ime.post_buf, g_ime.kana_buf);
        if (key == KEY_F7) ime_hira_to_kata(g_ime.post_buf);
    }
    g_ime.state = g_ime.post_buf[0] ? IME_ST_POST : IME_ST_INPUT;
    preedit_draw();
}

static void commit_post(void)
{
    kstrcpy(g_ime.commit_buf, g_ime.post_buf);
    g_ime.commit_len = kstrlen(g_ime.commit_buf);
    g_ime.commit_pos = 0;
    g_ime.kana_buf[0] = g_ime.kana_len = 0;
    ime_rk_init(&g_ime.rk);
    ime_spell_reset();
    g_ime.state = IME_ST_INPUT;
}
