/* Two readings and a sentence whose ninth segment crosses byte 255. */
#define KKC_HOST
#include "keys.c"

static int enabled, failure, conversions, segment, long_sentence;
Kkc *ime_kkc_active(void) { return enabled ? (Kkc *)&enabled : NULL; }
int ime_kkc_pending(void) { return 0; }
void ime_kkc_ensure(void) {}
int kkc_feed(Kkc *k, const u8 *kana, u32 bytes)
{
    return failure == 1 ? KKC_E_FULL : (int)bytes / 3;
}
int kkc_convert(Kkc *k, const u8 *cut, KkcSeg *out, u32 max)
{
    conversions++;
    if (failure == 2) return KKC_E_FULL;
    int n = long_sentence ? 10 : 2;
    for (int i = 0; i < n; i++) out[i] = (KkcSeg){i, i + 1};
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
    const char *s = long_sentence ? WORD : segment ? (i ? "居る" : "井") :
                    i == 9 ? "九" : i ? "亜" : "あ";
    if (kstrlen(s) >= cap) return KKC_E_FULL;
    kstrcpy(out, s);
    return kstrlen(s);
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
        CHECK(key(KEY_LEFT) && key(KEY_RIGHT) && key(KEY_DOWN) && key(KEY_NFER));
        for (int i = KEY_F6; i <= KEY_F10; i++) CHECK(key(i));
        CHECK(send_key(KEY_RETURN << 8, "亜居る") && !learns);

        CHECK(type_keys("ai") && key(KEY_XFER) && key(KEY_UP));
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
        long_sentence = 1;
        for (int j = 0; j < 2; j++) {
            CHECK(type_keys("aaaaaaaaaa "));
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
