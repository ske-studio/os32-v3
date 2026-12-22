/* Kana accumulation, commitment and conversion key processing. */

/* ======================================================================== */
/*  かなバッファへのローマ字出力追記 (共通処理)                              */
/* ======================================================================== */

static void append_rk_output(void);
#include "ime_post.inc"

static void append_rk_output(void)
{
    int olen = (int)kstrlen(g_ime.rk.output);
    if (g_ime.kana_len + olen <= (int)sizeof(g_ime.kana_buf) - 1) {
        kmemcpy(g_ime.kana_buf + g_ime.kana_len, g_ime.rk.output, olen);
        g_ime.kana_len += olen;
        g_ime.kana_buf[g_ime.kana_len] = '\0';
        spell_segment();
    } else {
        g_ime.raw_off = 1;
    }
}

/* ======================================================================== */
/*  確定処理                                                                 */
/* ======================================================================== */

/* かなバッファの内容を確定出力バッファにコミット (無変換確定) */
static void commit_kana_direct(void)
{
    if (ime_rk_flush_n(&g_ime.rk)) {
        append_rk_output();
    }

    if (g_ime.kana_len > 0) {
        if (g_ime.mode == IME_MODE_KATAKANA) {
            ime_hira_to_kata(g_ime.kana_buf);
        }
        kmemcpy(g_ime.commit_buf, g_ime.kana_buf, g_ime.kana_len);
        g_ime.commit_len = g_ime.kana_len;
        g_ime.commit_pos = 0;
        g_ime.commit_buf[g_ime.commit_len] = '\0';
        g_ime.kana_buf[0] = '\0';
        g_ime.kana_len = 0;
    }
    ime_rk_init(&g_ime.rk);
    ime_spell_reset();
}

/* 変換候補を確定する (残りかなはバッファに保持) */
static void commit_candidate(void)
{
    if (g_ime.candidate_idx < g_ime.result_count) {
        int len = (int)kstrlen(g_ime.results[g_ime.candidate_idx].kanji);
        kmemcpy(g_ime.commit_buf, g_ime.results[g_ime.candidate_idx].kanji, len);
        g_ime.commit_len = len;
        g_ime.commit_pos = 0;
        g_ime.commit_buf[g_ime.commit_len] = '\0';

        /* 学習: ユーザーが選択した候補を記録 */
        fep_store_learn(&g_ime.store,
                       g_ime.results[g_ime.candidate_idx].yomi,
                       g_ime.results[g_ime.candidate_idx].kanji);
    }

    /* 最長一致: 変換対象部分だけ消費し、残りをバッファ先頭に移動 */
    if (g_ime.convert_len > 0 && g_ime.convert_len < g_ime.kana_len) {
        int remaining = g_ime.kana_len - g_ime.convert_len;
        int i;
        for (i = 0; i < remaining; i++) {
            g_ime.kana_buf[i] = g_ime.kana_buf[g_ime.convert_len + i];
        }
        g_ime.kana_len = remaining;
        g_ime.kana_buf[remaining] = '\0';
    } else {
        g_ime.kana_buf[0] = '\0';
        g_ime.kana_len = 0;
    }

    spell_consume(g_ime.convert_len);
    g_ime.converting = 0;
    g_ime.candidate_idx = 0;
    g_ime.result_count = 0;
    g_ime.convert_len = 0;
}

#include "ime_candidate_commit.inc"

/* ======================================================================== */
/*  IME コアロジック: キー処理                                               */
/* ======================================================================== */

static inline int ime_input_key(u8 ascii, u8 scancode);

static int candidate_next(u8 ascii, u8 scancode)
{
    if (ascii >= ASCII_PRINT_FIRST && ascii <= ASCII_PRINT_LAST) {
        if (g_ime.kana_len || (ascii >= 'a' && ascii <= 'z')) {
            (void)ime_input_key(ascii, scancode);
        } else if (ime_rk_append(&g_ime.rk, (char)ascii)) {
            STATIC_ASSERT(sizeof(g_ime.commit_buf) >= sizeof(g_ime.results[0].kanji)
                          + sizeof(g_ime.rk.output) - 1, ime_candidate_symbol_capacity);
            int len = (int)kstrlen(g_ime.rk.output);
            if (g_ime.commit_len + len >= (int)sizeof(g_ime.commit_buf)) return 1;
            kmemcpy(g_ime.commit_buf + g_ime.commit_len, g_ime.rk.output, len + 1);
            g_ime.commit_len += len;
        }
        return 1;
    }
    return -1;
}

#include "ime_bunsetsu.inc"

/* 変換候補表示中。確定した列を先に読み手へ渡す。 */
static inline int ime_candidate_key(u8 ascii, u8 scancode)
{
    int n;
    int target;
    int max_page;

    /* 1..9 キーのハンドリング (CANDLIST 中のみ有効) */
    if (g_ime.state == IME_ST_CANDLIST && ascii >= '1' && ascii <= '9') {
        n = ascii - '0';
        target = g_ime.page * g_ime.per_page + (n - 1);
        if (target < g_ime.result_count) {
            g_ime.candidate_idx = target;
            ime_candidate_commit();
            return 1;
        }
        return 0;
    }

    /* Space キー (次候補送り) */
    if (scancode == KEY_SPACE) {
        g_ime.candidate_idx++;
        if (g_ime.candidate_idx >= g_ime.result_count) {
            g_ime.candidate_idx = 0;
        }
        /* 表示ページを同期 */
        g_ime.page = g_ime.candidate_idx / g_ime.per_page;
        preedit_draw();
        return 0;
    }

    /* Down または XFER キー (変換キー) */
    if (scancode == KEY_DOWN || scancode == KEY_XFER) {
        if (g_ime.state == IME_ST_CONVERT) {
            /* 候補リストウィンドウ展開 */
            candlist_save();
            g_ime.state = IME_ST_CANDLIST;
            g_ime.page = g_ime.candidate_idx / g_ime.per_page;
            /* 3行+インライン1行で計4行を保護 */
            tvram_set_scroll_reserve(4);
            preedit_draw();
        } else {
            /* CANDLIST 中は次候補 */
            g_ime.candidate_idx++;
            if (g_ime.candidate_idx >= g_ime.result_count) {
                g_ime.candidate_idx = 0;
            }
            g_ime.page = g_ime.candidate_idx / g_ime.per_page;
            preedit_draw();
        }
        return 0;
    }

    /* Up キー (前候補) */
    if (scancode == KEY_UP) {
        if (g_ime.state == IME_ST_CONVERT) {
            /* リスト展開して前候補 */
            candlist_save();
            g_ime.state = IME_ST_CANDLIST;
            g_ime.candidate_idx = (g_ime.candidate_idx == 0) ? (g_ime.result_count - 1) : (g_ime.candidate_idx - 1);
            g_ime.page = g_ime.candidate_idx / g_ime.per_page;
            tvram_set_scroll_reserve(4);
            preedit_draw();
        } else {
            /* CANDLIST 中は前候補 */
            g_ime.candidate_idx = (g_ime.candidate_idx == 0) ? (g_ime.result_count - 1) : (g_ime.candidate_idx - 1);
            g_ime.page = g_ime.candidate_idx / g_ime.per_page;
            preedit_draw();
        }
        return 0;
    }

    /* RollDown / Right (次ページ) */
    if (scancode == KEY_ROLLDOWN || scancode == KEY_RIGHT) {
        if (g_ime.state == IME_ST_CANDLIST) {
            max_page = (g_ime.result_count - 1) / g_ime.per_page;
            if (g_ime.page < max_page) {
                g_ime.page++;
                g_ime.candidate_idx = g_ime.page * g_ime.per_page;
                preedit_draw();
            }
        }
        return 0;
    }

    /* RollUp / Left (前ページ) */
    if (scancode == KEY_ROLLUP || scancode == KEY_LEFT) {
        if (g_ime.state == IME_ST_CANDLIST) {
            if (g_ime.page > 0) {
                g_ime.page--;
                g_ime.candidate_idx = g_ime.page * g_ime.per_page;
                preedit_draw();
            }
        }
        return 0;
    }

    /* Return (確定) */
    if (scancode == KEY_RETURN) {
        ime_candidate_commit();
        return 1;
    }

    /* ESC / BS (キャンセル / 畳む) */
    if (ascii == ASCII_ESC || scancode == KEY_BS) {
        if (g_ime.state == IME_ST_CANDLIST) {
            /* CANDLIST -> CONVERT に戻す (リストを畳む) */
            candlist_clear();
            g_ime.state = IME_ST_CONVERT;
            tvram_set_scroll_reserve(1); /* 1行保護に戻す */
            preedit_draw();
        } else {
            /* 変換自体をキャンセル */
            g_ime.state = IME_ST_INPUT;
            g_ime.converting = 0;
            g_ime.candidate_idx = 0;
            g_ime.result_count = 0;
            g_ime.convert_len = 0;
            preedit_draw();
        }
        return 0;
    }

    /* その他のキーは候補確定後にフォールスルー */
    ime_candidate_commit();
    return candidate_next(ascii, scancode);
}

/* === 通常入力中 (IME_ST_INPUT) の操作 ===
 * 戻り値は ime_process_key と同じ。 */
static inline int ime_input_key(u8 ascii, u8 scancode)
{
    int count;

    /* 変換開始 (最長一致法) */
    if ((scancode == KEY_SPACE || scancode == KEY_XFER) && (g_ime.kana_len > 0 || g_ime.rk.n_wait)) {
        int try_len;
        char saved_char;

        if (ime_rk_flush_n(&g_ime.rk)) {
            append_rk_output();
        }

        if (bun_start()) return 0;

        /* 完全一致するまで末尾を 1 字ずつ縮める */
        try_len = g_ime.kana_len;
        while (try_len > 0) {
            saved_char = g_ime.kana_buf[try_len];
            g_ime.kana_buf[try_len] = '\0';

            count = fep_store_search(&g_ime.store, g_ime.kana_buf,
                                    g_ime.results, IME_MAX_RESULTS);

            g_ime.kana_buf[try_len] = saved_char;

            if (count > 0) {
                g_ime.result_count = count;
                g_ime.candidate_idx = 0;
                g_ime.converting = 1;
                g_ime.state = IME_ST_CONVERT;
                g_ime.convert_len = try_len;
                preedit_draw();
                return 0;
            }

            /* 1文字分戻る (UTF-8後続バイトをスキップ) */
            try_len--;
            while (try_len > 0 && UTF8_IS_CONT((u8)g_ime.kana_buf[try_len])) {
                try_len--;
            }
        }

        /* 全く一致なし: かなのまま確定 */
        commit_kana_direct();
        preedit_clear();
        return 1;
    }

    /* Enter: かなバッファを直接確定 */
    if (scancode == KEY_RETURN) {
        if (g_ime.kana_len > 0 || g_ime.rk.preedit[0] != '\0') {
            commit_kana_direct();
            preedit_draw(); /* Keep the ON indicator even when nothing was committed. */
            return 1;
        }
        return -1;
    }

    /* ESC: かなバッファをクリア */
    if (ascii == ASCII_ESC) {
        if (g_ime.kana_len > 0 || g_ime.rk.preedit[0] != '\0') {
            g_ime.kana_buf[0] = '\0';
            g_ime.kana_len = 0;
            ime_rk_init(&g_ime.rk);
            ime_spell_reset();
            preedit_draw();
            return 0;
        }
        return -1;
    }

    /* Backspace: かなバッファ末尾削除 */
    if (scancode == KEY_BS) {
        if (g_ime.rk.preedit[0] != '\0') {
            int plen = (int)kstrlen(g_ime.rk.preedit);
            if (plen > 0) {
                g_ime.rk.preedit[plen - 1] = '\0';
                g_ime.rk.n_wait = (kstrcmp(g_ime.rk.preedit, "n") == 0);
            }
            spell_trim();
            preedit_draw();
            return 0;
        }
        if (g_ime.kana_len > 0) {
            utf8_delete_last((u8 *)g_ime.kana_buf);
            g_ime.kana_len = (int)kstrlen(g_ime.kana_buf);
            spell_trim();
            preedit_draw();
            bun_feed();
            return 0;
        }
        return -1;
    }

    /* 10gatsu の数字を次の読みに含めない。 */
    if (ascii >= '0' && ascii <= '9' && !g_ime.kana_len &&
        !g_ime.rk.preedit[0] && !g_ime.rk.n_wait) {
        g_ime.commit_buf[0] = (char)ascii;
        g_ime.commit_buf[1] = 0;
        g_ime.commit_pos = 0;
        g_ime.commit_len = 1;
        return 1;
    }

    /* 英字/記号: ローマ字変換 */
    if (ascii >= ASCII_PRINT_FIRST && ascii <= ASCII_PRINT_LAST && scancode != KEY_SPACE) {
        spell_append((char)ascii);
        if (ime_rk_append(&g_ime.rk, (char)ascii)) {
            append_rk_output();
            preedit_draw();
            bun_feed();
            return 0;
        }
        preedit_draw();
        return 0;
    }

    /* その他のキー: 透過 */
    return -1;
}

/*
 * 戻り値: 1=commit_bufに確定データあり, 0=未確定, -1=キーを消費せず透過
 */
static int ime_process_key(int keydata)
{
    u8 scancode = (u8)((keydata >> 8) & SCANCODE_KEY);
    u8 ascii = (u8)(keydata & 0xFF);

    if (g_ime.converting == IME_BUNSETSU) return bun_key(ascii, scancode);
    if (g_ime.kana_len || g_ime.rk.preedit[0]) {
        if (scancode == KEY_F9) return 0;
        if (scancode == KEY_NFER || scancode == KEY_F6 || scancode == KEY_F7 ||
            scancode == KEY_F8 || scancode == KEY_F10) {
            post_start(scancode);
            return 0;
        }
    }
    if (g_ime.state == IME_ST_POST) {
        /* Only a pending spelling (my): there is no reading to convert. */
        if (!g_ime.kana_len && (scancode == KEY_SPACE || scancode == KEY_XFER)) return 0;
        if (ascii == ASCII_ESC || scancode == KEY_BS ||
            scancode == KEY_SPACE || scancode == KEY_XFER) {
            g_ime.state = IME_ST_INPUT;
            g_ime.post_buf[0] = 0;
            preedit_draw();
            if (ascii == ASCII_ESC || scancode == KEY_BS) return 0;
            return ime_input_key(ascii, scancode);
        }
        if (scancode == KEY_RETURN) {
            commit_post();
            preedit_draw();
            return 1;
        }
        if (ascii >= ASCII_PRINT_FIRST && ascii <= ASCII_PRINT_LAST) {
            commit_post();
            if (ascii >= '0' && ascii <= '9') {
                g_ime.commit_buf[g_ime.commit_len++] = ascii;
                g_ime.commit_buf[g_ime.commit_len] = 0;
                preedit_draw();
            } else {
                (void)ime_input_key(ascii, scancode);
            }
            return 1;
        }
        return -1;
    }
    if (g_ime.state != IME_ST_INPUT)
        return ime_candidate_key(ascii, scancode);
    return ime_input_key(ascii, scancode);
}

