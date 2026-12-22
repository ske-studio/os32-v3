/* Two readings and a sentence whose ninth segment crosses byte 255. */
#define KKC_HOST
#include "keys.c"

#define IME_COUNT_TEXT_COLS 6
#define IME_CAND_LABEL_COLS 2
#define IME_CAND_COL_WIDTH 26
static int ime_display_cols(void) { return 80; }
static int ime_display_preedit_row(void) { return 24; }
#include "ime_bunsetsu_render.inc"

static int drawn, reversed;
static int put_cell(int x, int y, u32 cp, u8 attr)
{
    drawn++;
    if (attr & BUN_REVERSE) reversed++;
    return 2;
}
static const IME_Render screen = {.putw = put_cell};

static int words, chars, merged;
int kkc_add_word(Kkc *k, const u8 *y, u32 a, const u8 *s, u32 b)
{
    if (a == 3 && b == 3 && !kstrcmp((const char *)s, "亜")) words++;
    return 1;
}

static int enabled, failure, conversions, segment, long_sentence;
Kkc *ime_kkc_active(void) { return enabled ? (Kkc *)&enabled : NULL; }
int ime_kkc_pending(void) { return 0; }
void ime_kkc_ensure(void) {}
int kkc_feed(Kkc *k, const u8 *kana, u32 bytes)
{
    chars = bytes / 3;
    return failure == 1 ? KKC_E_FULL : (int)bytes / 3;
}
int kkc_convert(Kkc *k, const u8 *cut, KkcSeg *out, u32 max)
{
    conversions++;
    if (failure == 2) return KKC_E_FULL;
    merged = cut[1] == 2 ? 1 : cut[2] == 2 ? 2 : 0;
    int n = chars - !!merged;
    for (int i = 0; i < n; i++) {
        int start = i + (merged && i >= merged);
        out[i] = (KkcSeg){start, start + 1 + (merged == i + 1)};
    }
    return n;
}
int kkc_cands(Kkc *k, u32 i)
{
    segment = i;
    return 11;
}
#define WORD "一二三四五六七八九十"
int kkc_text(const Kkc *k, u32 i, char *out, u32 cap)
{
    const char *s = long_sentence ? WORD : merged == segment + 1 ? "愛情" :
                    i == 10 ? "ア" : segment ? (i ? "居る" : "井") :
                    merged == 2 && i == 1 ? "阿" : i == 9 ? "九" : i ? "亜" : "あ";
    if (kstrlen(s) >= cap) return KKC_E_FULL;
    kstrcpy(out, s);
    return kstrlen(s);
}

int kkc_head(const Kkc *k, u32 i, char *y, u32 a, char *s, u32 b)
{
    kstrcpy(y, i >= 9 ? "" : segment ? "い" : "あ");
    kstrcpy(s, i >= 9 ? "" : segment ? (i ? "居" : "井") : i ? "亜" : "あ");
    return 0;
}

static int move_focus(int scan)
{
    mods = gui ? 0 : SHIFT_SHIFT;
    int ok = send_key((scan << 8) | (gui << 16), "");
    mods = 0;
    return ok;
}

#define CHECK(x) do { if (!(x)) return __LINE__; } while (0)
int probe(void)
{
    for (gui = 0; gui <= 1; gui++) {
        g_ime.mode = IME_MODE_HIRAGANA;
        g_ime.per_page = 9;
        enabled = 1;
        CHECK(type_keys("ai ") && key(KEY_SPACE) && move_focus(KEY_RIGHT));
        CHECK(key(KEY_XFER) && key(KEY_DOWN) && move_focus(KEY_LEFT));
        CHECK(g_ime.state == IME_ST_CONVERT && g_ime.candidate_idx == 1);
        CHECK(send_key(KEY_RETURN << 8, "亜居る") && learns == 2);
        CHECK(!kstrcmp(learned_y, "い") && !kstrcmp(learned_k, "居"));
        learns = scans = words = 0;
        CHECK(type_keys("ai ") && key(KEY_RIGHT) && bun.count == 1);
        g_ime.render = &screen;
        drawn = reversed = 0;
        CHECK(bun_draw(0) == 4 && drawn == 2 && reversed == 2);
        CHECK(key(KEY_LEFT) && bun.count == 2 && scans == 1 && words == 1);
        CHECK(send_key(KEY_RETURN << 8, "あ井") && !learns);
        CHECK(type_keys("aia ") && key(KEY_SPACE) && move_focus(KEY_RIGHT));
        CHECK(key(KEY_RIGHT) && move_focus(KEY_LEFT) && g_ime.candidate_idx == 2);
        CHECK(move_focus(KEY_RIGHT) && send_key(KEY_DOWN << 8, "亜愛情") && learns == 1);
        learns = 0;
        CHECK(type_keys("aia ") && send_key(KEY_DOWN << 8, "あ") && bun.first == 1);
        CHECK(key(KEY_RIGHT) && key(KEY_F10) && send_key(KEY_RETURN << 8, "ia"));
        CHECK(type_keys("aia ") && move_focus(KEY_RIGHT) && send_key(KEY_DOWN << 8, "あ井"));
        CHECK(send_key(ASCII_ESC, "") && send_key(KEY_RETURN << 8, "あ") && !learns);
        const int post[] = {KEY_NFER, KEY_F6, KEY_F7, KEY_F8, KEY_F9, KEY_F10};
        const char *forms[] = {"あい", "あい", "あイ", "あｲ", "あ井", "あi"};
        for (int list = 0; list <= 1; list++) {
            for (int j = 0; j < 6; j++) {
                CHECK(type_keys("ai ") && move_focus(KEY_RIGHT));
                if (list) CHECK(key(KEY_UP));
                CHECK(key(post[j]) && g_ime.state == IME_ST_CONVERT);
                CHECK(send_key(KEY_RETURN << 8, forms[j]) && !learns);
            }
            CHECK(type_keys("ai ") && key(KEY_F7) && key(KEY_SPACE) && !g_ime.candidate_idx);
            CHECK(send_key(KEY_RETURN << 8, "あ井") && !learns);
            CHECK(type_keys("ai ") && key(KEY_UP) && key(KEY_UP));
            CHECK(send_key(KEY_RETURN << 8, "ア井") && !learns);
            CHECK(type_keys("ai ") && key(KEY_UP) && move_focus(KEY_RIGHT));
            CHECK(bun.focus == 1 && key(KEY_UP) && send_key('h', "あ井"));
            CHECK(key(KEY_BS));
        }

        scans = words = 0;
        CHECK(type_keys("ai") && key(KEY_XFER) && key(KEY_UP));
        CHECK(scans == 1 && words == 1);
        CHECK(key(KEY_RIGHT) && g_ime.candidate_idx == 9);
        CHECK(key(KEY_LEFT) && g_ime.candidate_idx == 0);
        CHECK(key(KEY_UP) && g_ime.candidate_idx == 10);
        CHECK(key(KEY_XFER) && g_ime.candidate_idx == 0);
        CHECK(key(KEY_SPACE) && send_key('2', "") && bun.focus == 1);
        CHECK(key(KEY_SPACE) && send_key('.', "亜居る。"));
        CHECK(type_keys("ai ") && send_key(',', "あ井、"));
        CHECK(type_keys("ai ") && send_key('1', "あ井1"));
        CHECK(type_keys("ai ") && send_key('h', "あ井") && type_keys("a"));
        CHECK(send_key(KEY_RETURN << 8, "は"));
        CHECK(type_keys("ai ") && key(KEY_UP) && send_key(ASCII_ESC, ""));
        CHECK(g_ime.state == IME_ST_CONVERT && key(KEY_BS) && send_key(KEY_RETURN << 8, "あい"));
        CHECK(type_keys("ai ") && key(KEY_XFER) && key(KEY_BS) && send_key(ASCII_ESC, ""));
        CHECK(send_key(KEY_RETURN << 8, "あい"));
        learns = 0;
        long_sentence = 1;
        for (int j = 0; j < 2; j++) {
            CHECK(type_keys("aaaaaaaaaa "));
            drawn = reversed = 0;
            CHECK(bun_draw(0) == 72 && drawn == 36 && reversed == 10);
            CHECK(send_key(j ? 'h' : KEY_RETURN << 8, WORD WORD WORD WORD WORD WORD WORD WORD));
            CHECK(g_ime.converting && bun.focus == 8 && !g_ime.rk.preedit[0]);
            if (j) CHECK(send_key(ASCII_ESC, "") && send_key(KEY_RETURN << 8, "ああ"));
            else CHECK(send_key(KEY_RETURN << 8, WORD WORD));
        }
        long_sentence = 0;
        CHECK(!learns);
        for (failure = 0; failure <= 2; failure++) {
            enabled = failure != 0;
            conversions = 0;
            CHECK(type_keys("kyou ") && send_key(KEY_RETURN << 8, "今日"));
            CHECK(conversions == (failure == 2));
        }
        failure = learns = 0;
        if (gui) CHECK(ime_feed_key((1 << 16) | (KEY_RIGHT << 8)) == KEY_RIGHT << 8);
    }
    return 0;
}
