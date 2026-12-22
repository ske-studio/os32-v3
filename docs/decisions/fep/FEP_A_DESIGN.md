# FEP 段 A (単文節のまま直す) 設計 r2

> 出所: PM の作業置き場 `~/os32-tmp/run/fep-a/DESIGN.final.md` (2026-12-23 確定)
> 状態: **現行 (2026-12-23)** — 日本語入力の段 A (単文節のまま直す) の設計 (確定、実装中)。段の状態は FEP の索引 (docs/tasks/fep/00_INDEX.md) が持つ

依頼 PM の作業置き場の `fep-a/BRIEF.md`、採否 `ADJUDICATION.md`、sol の全文 PM の作業置き場の `fep-a-rv/REVIEW.md`。基点 main `b97b327e0` (KAPI v106)。印: **測** = ホストで測った (Python の SQLite、学習は空、台本は PM の作業置き場の `fep-a/scripts/`)、**見** = 見積もり、**推** = 推測、**読** = コードを読んだだけ。
前提: 前景 1 本・協調切替 (U71)。GPL の物は使わない。**45 文・148 語は案を選ぶのに使った文で、別の文での確かめではない** (数語の差は「差が無い」と読む)。

## r1→r2 の変更
| ID | 変更 |
|---|---|
| M (PM の追加) | 辞書の元を 4 案で測り直し、**本案を Mozc の公開辞書に替えた** (§2)。IPADIC 13 本は足さない。`gen_preload16.py` の直しは要らなくなった |
| R4 | 表は `PRIMARY KEY(yomi,kanji) WITHOUT ROWID`・索引なし。順は `ORDER BY cost,kanji`。続き読み (?2) を削る。`FepConn.prefix` を消す範囲に `ime_conn.c` の `fep_conn_close` を足した (sol §3)。PM の a1_wr.db を測り直した (§2・§3) |
| R5・sol §6・§7 | cost_scale の文字列を変えないだけでは足りない (R4 で古い fep.mod の SQL が用意できない)。**辞書の置き場を `/db/fep_m.db` に替え**、更新の順に依らず動くようにした (§6) |
| R1・sol §3 | 候補の表示中の次の字は `ime_candidate_commit` の後 `ime_input_key` を呼び、**必ず 1 を返す** (§3) |
| R2・sol §4 | 綴りの置き場を 128 に。上限と、1 綴りで 2 字の片方が消えた時の規則を決めた (§4) |
| R3 | gshell の `COMMIT_MAX` 128 → 256、`fep.rs` を A3 の一覧に (§4・§9) |
| R6 | 助詞の後の Enter、確定直後の . , 数字の動きを打ち方に書いた (§3) |
| R7・sol §4 | 後変換中の入切・モード替え・STOP・入力先の変更・持ち主の終了、カタカナモードの F6、修飾つきの F キー、ESC (§4) |
| R8・sol §5 | 登録の引数の契約、成功の条件、IO・NOSYS の文言、「up to 10 kana」(§5) |
| R9・sol §10 | GUI の 1 枚目の読みの置き場と、取消・結果・登録後の変換までの試験 (§5・§10) |
| R10・sol §2 | S・L の変種は**消さない** (使い手が在る、E14)。`joyo_kanji.txt` を消す時 `tests/support/impact.py` の `revision_media_inputs` も直す |
| sol §5・§9 | PowerMac の `ime` 命令の組み立て・配備を段 A4b に (§9)。鍵盤からの IME (PPC-USB-KANA) は入れない |
| sol §2 | 生成器は (読み, 表記) の順に入れ、同じ入力から同じ checksum が出る事を試験する (§2・§10) |
| sol §9・§10 | 新しい診断は作らず `fep_meta_test.c` に節を足す。完全一致・重複・学習の優先・32 件を製品の道で見る (§10) |
| sol §12・§1・段の順 | 触る検査を段ごとに引き直した (§12)。E4・E12 の記述を直した。取り込みは A1 + A2 を先、次に A3、A4a・A4b・A5 は後 (§9) |

## 0. 8 点の答え (要約)
| # | 決める事 | 答え |
|---|---|---|
| 1 | 語彙 | 元を Mozc の公開辞書にし、コスト 6000 以下 + 今の辞書に在る語を残す。かなのままは最後。5.83 → 9.08 MB、6 語とも 1 位 (§2) |
| 2 | 完全一致 | 前方一致への分岐を外す。打ち方は「語ごとに打って Space」。候補の表示中に次の字を打つと確定して次のかなが始まる (§3) |
| 3 | 鍵 | XFER = 変換、NFER・F6 = ひらがな、F7 = カタカナ、F8 = 半角カタカナ、F10 = 半角英数。未確定が無い時は全部今どおり透過。CTRL の組は入れない (§4) |
| 4 | 単語登録 | `ime user add <読み> <表記>` と GUI の Start →「Add Word...」。KAPI 末尾に `ime_user_add` 1 本 (v107)。置き場は既存の `dict_user` (§5) |
| 5 | 学習 DB | dict_id は `mozc-oss` に替わる。学習 DB は 1 行の直しでそのまま使える (§6) |
| 6 | 配布・池・待ち | HDD と NORMAL2.PKG が +3.3 MB (古い辞書を消した後)。池は変わらない。Space 1 回の頁の読み込みは最悪 37 → 5 (§7) |
| 7 | 段 B | 残る: 鍵の表・後変換・単語登録の口・学習 DB・元データ (`assets/mozc/`)。置き換わる: fep_m.db・生成器・縮めて探す輪 (§8) |
| 8 | 段・試験 | 6 段 (A1・A2・A3・A4a・A4b・A5、各 半日〜1 日)。登録検査を 2 本新設、ゲストの診断に節を足す (§9〜§12) |

## 1. 実物の確認 (依頼・前段の報告との食い違い)
| # | 依頼・文書の前提 | 実物 |
|---|---|---|
| E1 | 語彙の穴は CSV の不足と閾値 | それだけではない。IPADIC 26 本を閾値なしで足しても今のコストの付け方 (`normalize_costs` tools/fep_to_sqlite.py) では「今日」は完全一致で 15 位 (測) |
| E4 | 前段「語を足すだけなので学習はそのまま」 | 学習 DB は format_version・kind・dict_id・pos_table_version・created を照合する (sys/kern/ime/ime_user_store.c の `user_meta`)。dict_id が違うと INVAL で**学習が止まる** (行は消えない、変換は続く)。`fep_meta_probe` (sys/kern/fep_boot.c) は cost_scale を完全一致で照合する |
| E5 | F9 = 全角英数 | `unicode_to_ank` (lib/utf8.c) が全角英数を半角の字で描く。画面で見分けが付かない (読) |
| E6 | 両機種で受入 | PowerMac の USB のカナ・IME は未実装 (docs/tasks/DEFERRED_TESTS.md の `3. 持越し (決定)`)。`ime` の命令も今は PC-98 だけ組んでいる (build/sources/ownership.mk の `OWN_COMPILE`) |
| E7 | 触る検査に変換・辞書の物が在る | 登録に在るのは ime_input_ops (tests/registry.toml)・ime_result (週次専用)・wm_ime_guard (週次専用) だけ |
| E8 | 進行中の KAPI v107 | 手元の枝の kapi.json は 106 か 104 (origin の枝は見ていない)。番号は取り込みの時に PM が振る |
| E11 | — | 候補の表示中に印字字を打つと、候補を確定してその字を ASCII のまま出す (sys/kern/ime/ime_convert.inc の `ime_candidate_key`、読) |
| E12 | — | SQL の LIMIT 32 は 1 回に読む行数で、候補は学習と辞書を合わせ重複を除いた後の 32 件まで (sys/kern/ime/ime_dict.c の `store_search_once`、`IME_MAX_RESULTS`)。本案の辞書は 32 件を超える読みが 35 個 (最大 84、今は 1 個、測) |
| E13 | 「きょうは → 教派」は前方一致のせい | 教派 の読みは きょうは そのもの。文節ごとに打てば完全一致でも 教派 が先に出る (測)。直るのは語ごとに打った時 |
| E14 | r1「S・L の変種を消す」 | 使い手が在る: `ime dict s\|m\|l` (userland/cmds/ime.c の `print_usage`)、`userland/diag/fep_meta_test.c` の `SYSTEM_S`、`raw_wait_test.c` の `probe`、`build/assets.mk` の `ASSETS_ALL`。残す |
| E15 | R5 の代案「cost_scale の文字列を変えなければ古いカーネルでも開く」 | 表を WITHOUT ROWID にすると、古い fep.mod の `STORE_EXACT`・`STORE_PREFIX` (ime_dict.c の `ime_user_clear`) が `rowid` を引いていて用意に失敗する (`store_prepare` が IO を返す)。文字列だけでは守れない (読) |
| E16 | Mozc の辞書に替えれば語が増える | コスト 6000 で切ると、**今の fep.db で出る (読み, 表記) 97,514 組の 64% が出なくなる** (蒸し器・南京錠・口火 など。今の読み 59,438 個の 48% が候補なし、測) |

## 2. 語彙とコスト (決める事 1)
辞書の元の比べ (測。形は全部 `PRIMARY KEY(yomi,kanji) WITHOUT ROWID`・page 1024、引き方は完全一致・`ORDER BY cost,kanji`・32 件):

| | (a) IPADIC 26 本 (r1、PM の a1_wr.db) | (b) Mozc 5500 以下 | (c) Mozc 6000 以下 | **(d) = (c) + 今の辞書の語を残す** |
|---|---|---|---|---|
| 大きさ / 行 | 9,986,048 B / 269,283 | 4,642,816 B / 130,903 | 7,029,760 B / 196,243 | **9,077,760 B / 257,984** |
| 6 語の順位 | 全部 1 位 | 全部 1 位 | 全部 1 位 | 全部 1 位 |
| 148 語: 第 1 候補 / 5 位以内 / 候補に無い | 99 / 138 / 5 | 124 / 145 / 3 | 124 / 145 / 3 | 124 / 145 / 3 |
| 今の fep.db の 97,514 組のうち出なくなる | 0 | 71,533 (73%) | 62,135 (64%) | 394 (0.4%) |
| 木に入れる元データ | CSV 13 本を足す +12,344,312 B (26 本を xz にすれば 3.86 MB) | 6500 以下の行の xz 2,742,484 B (段 B と同じ 1 本) | 同左 | 同左 + 残す行の xz 598,896 B = 3.34 MB |
| 活用語 (読みで引くだけなので今の引き方で出る) | 9 活用形が全部在る。順は 食べ 3・書い 20・行き 7 位 | 在る。よく使う動詞・形容詞 2,738 語の活用形の 90% が残る。食べ 1・書い 6・行き 1 位 | 同 94% が残る | 今の辞書の活用形は全部残る |
| 名前・新しい語 | 山本 2・太郎 4・花子 2 位、再起動・スマホ 無 | 3 つとも 1 位、再起動・スマホ 在る | 同左 | 同左 |
| dict_id と学習 DB | 変えない。直し無し | `mozc-oss` に替わる。直さないと学習が止まる (E4)。直しは 1 行 + 定数 (§6) | 同左 | 同左 |
| pos_id を使う所 | 今のまま | 読む所が無い (`IME_Result` に写すだけ、ime_dict.c の `ime_dict_search_once`)。全行 0 で入れ pos_table_version は 1 のまま | 同左 | 同左 |
| ライセンスの文 | IPADIC (NAIST + ICOT)、今のまま | 上流の LICENSE 1 本 (5,734 B) = Mozc (BSD 3 条項) + IPAdic (NAIST + ICOT) + 沖縄辞書 (Public Domain)。GPL なし | 同左 | 同左 |
| Space 1 回の頁: 語ごと 平均 / 最大 | 2.8 / 4 | 2.5 / 4 | 2.6 / 4 | 2.8 / 5 |

- (a) の測り直し (R4): r1 の 17,240,064 B の版と点・6 語は同じ (99 / 138 / 5、差が無い)。頁は同じ台本で 平均 4.7・最大 6 → 2.8・4。物差しの「Mozc の第 1 候補と合う割合」は 80.4% (Mozc 自身の案には使えない)。(b) と (c) は 148 語で差が無い。違いは残る語の数 (活用形 90% / 94%、今の語の 73% / 64% が出なくなる)。
- Mozc のコストは生のまま使い、かなのままの表記だけ +20000 (生のままだと わたし → 「わたし」が 1 位で 私 は 2 位、148 語は 111)。片仮名の +4000 は効かない (124 → 122〜123、差が無い) ので入れない。

**本案 = (d)**。理由: (1) 第 1 候補が (a) より 25 語多い (99 → 124)。(a) が外して Mozc が当てる語は 行き・食べ・天気・原因・変換・鈴木 など 30 語、逆は 6 語。(2) 木に足す元データが 12.3 MB → 3.3 MB で、段 B と同じ元になり、段 B の前後で語の順が変わらない。(3) (c) だけだと今出ている語の 6 割が出なくなる (E16) — 「足りない言葉を足す」の逆になるので、今の辞書に在る語はコストに依らず残す。

生成器 (tools/fep_to_sqlite.py を書き直す。`load_ipadic`・`normalize_costs`・常用漢字の読み込みは消す):
```python
# 入力 (新設 assets/mozc/): dictionary_oss.c6500.tsv.xz = 上流の行のうちコスト 6500 以下 (342,330 行)
#                           dictionary_oss.keep.tsv.xz  = コスト 6000 超で、今の fep.db に在る (読み,表記) の行 (77,435 行)
# 行 = 読み \t lid \t rid \t cost \t 表記。CP932 に写せない行と 31 byte 超は今どおり落とす (create_db の前)
best[(yomi, kanji)] = min(cost)                      # c6500 は cost <= cap の行だけ、keep は全部
rows = sorted((y, k, 0, min(c + (20000 if k == y else 0), 60000)) for (y, k), c in best.items())
# CREATE TABLE dict(yomi TEXT NOT NULL, kanji TEXT NOT NULL, pos_id INTEGER, cost INTEGER, PRIMARY KEY(yomi,kanji)) WITHOUT ROWID
```
- `--size`: S = cap 5500・keep なし、**M = cap 6000 + keep (配る)**、L = cap 6500 + keep。variant は S/M/L のまま (fep_boot.c の `fep_meta_probe`)。
- meta: `dict_id` = `mozc-oss`、`source_version` = 上流の commit、`cost_scale` = `mozc-raw-kana-v1`、`license`・`attribution` = `assets/mozc/LICENSE` の全文、`build_tool` = `fep_to_sqlite.py/2`。他は今のまま。
- 試作 (測): 6500 以下の xz から (c) を作って 2.0 秒、2 回作って同じ sha256 (日付を固定した時)。
- 連れて変わる物: `build/assets.mk` の `assets/fep.db` と `build/ppc-install-boot.mk` の `$(HD_DIR)/FEP.DB` の依存と引数を `assets/mozc/*.xz`・LICENSE に / `assets/joyo_kanji.txt` を消し `tests/support/impact.py` の `revision_media_inputs` と `THIRD_PARTY.md` の `THIRD_PARTY — 第三者の部品とそのライセンス` の行も消す / `assets/mozc/README.OS32` (新設: 上流の commit・取得日・sha256・絞った条件) / THIRD_PARTY.md に Mozc の行を足し、IPADIC の行は「先読み一覧の順に使う」だけに直す (`assets/ipadic/` の 13 本は `tools/g16/gen_preload16.py` が読むので残す)。

## 3. 完全一致で決める (決める事 2)
- 直す所: `store_search_once` (sys/kern/ime/ime_dict.c) の「3 字以上は `store_prefix_once` へ」の分岐を外す。消す物: `STORE_PREFIX`・`USER_PREFIX`、`prefix_key`〜`store_prefix_once` の全部、`store_prepare` の prefix の用意、`FepConn.prefix` と `ime_conn.c` の `fep_conn_close` の後始末の 1 つ。旧い入口の `SQL_EXACT`・`SQL_PREFIX` は rowid を使わず呼び手も無いので触らない (読)。
- SQL (R4): `STORE_EXACT` = `SELECT kanji,pos_id,cost FROM dict WHERE yomi=?1 AND kanji IS NOT NULL ORDER BY COALESCE(cost,0),kanji LIMIT 32`。今の表 (rowid 有り) でも新しい表でも通るので A1 は辞書より先に入れられる。`USER_EXACT` も ?2 の句を削る。続き読み (`ime_dict.c` の「続きを読む」の分岐) を消す — 辞書も `dict_user` も (読み, 表記) が一意なので、32 行ずつ 1 回読めば重複を除いた後も 32 件が埋まる。
- 縮めて探す輪 (ime_convert.inc の `ime_input_key`) は変えない。**語ごとに打つ**のが段 A の打ち方: 「きょう」Space → 今日。文節ごとに「きょうは」と打つと 教派 が出る (E13)。文を一度に打った時の文節の一致は 5〜6% で前後とも変わらない (測) — 段 B が直す。
- 打ち方の変化: (a) 読みが全部合う語だけが出る (今は 3 字以上で読みの先頭が合う長い語が混ざる)。(b) 読みを途中まで打って長い語を出す使い方 (とうき → 東京) は出来なくなる。
- **候補の表示中の次の字** (E11、R1): `ime_candidate_key` の末尾 (印字字の分岐) を「`ime_candidate_commit()` (状態・一覧・表示を畳む、ime_candidate_commit.inc) → 印字字なら `ime_input_key(ascii, scancode)` を呼び戻りを捨てる → **1 を返す**」にする。1 を返すと `ime_feed_key` が確定列の 1 バイト目を返し (ime.c)、gshell の `feed` が続きを引く (fep.rs)。0 を返すと確定列が残り次の打鍵が捨てられる。印字字でない鍵は今どおり -1。
- その後の動き (R6): 助詞は未確定に残るので Enter が要る (「今日」の後 `ha` → 今日 が出て「は」が未確定 → Enter)。確定の直後の `.` `,` 数字も同じく未確定に入り (。 、 数字)、Enter で出る。入力中に打った時と同じ動き。`docs/tasks/fep/01_UI_CANDIDATE.md` §3 の行を書き直す。

## 4. 鍵の表 (決める事 3、文節の伸縮は段 B)
状態に `IME_ST_POST` (3、新設) を足す。scancode は sys/include/kbd.h (XFER 0x35、NFER 0x51、F6〜F10 0x67〜0x6B の定義)。

| 鍵 | 未確定なし | 入力中 | 後変換 (POST) | 変換中・一覧 |
|---|---|---|---|---|
| Space | 空白 (今どおり) | 変換 (今どおり) | 通常の変換へ | 次の候補 (今どおり) |
| XFER | 透過 | **変換 (新)** | 通常の変換へ | 一覧 (今どおり) |
| NFER・F6 | 透過 | **ひらがな** | ひらがな | 候補をやめて ひらがな |
| F7 / F8 / F10 | 透過 | **カタカナ / 半角カタカナ / 半角英数 (打った綴り)** | 同左 (種類を替える) | 候補をやめて同左 |
| F9 | 透過 | 何もしない (食う) | 同左 | 同左 |
| Enter | 透過 | かなで確定 (今どおり) | 表示のまま確定 (**学習しない**) | 確定 (今どおり) |
| BS・ESC | 透過 | 今どおり | 入力中に戻る | 今どおり |
| 印字字 | ローマ字 | ローマ字 | 確定して次のかなへ (1 を返す) | §3 |

- 後変換の対象は未確定の全部 (打ちかけの n は `ime_rk_flush_n` で締め、他の打ちかけは F6〜F8 では捨て、F10 では綴りに含める)。
- **綴りの持ち方** (R2)。`IME_State` (ime.h) に新設: `char raw_buf[128]; u8 seg_kana[128], seg_raw[128]; u8 seg_n, raw_len, raw_off; char post_buf[256]; u8 post_kind;`。綴りは `ime_rk_append` の出力 1 回 (かな 1〜2 字、ime_romkana.c) ごとのまとまりに付く: まとまりの綴り = 前の出力の後に打った字のうち、出力の後に打ちかけとして残った字 (`rk.preedit`) を除いた分。促音 `tt` は っ に `t`、`nk` は ん に `n`。
  - 上限: `raw_buf` が満ちたら記録を止め (`raw_off` = 1)、未確定が空になるまで F10 は何もしない。かなの側は今どおり (入らない出力は捨てる、ime_convert.inc の `append_rk_output`) で、その時も `raw_off` = 1。
  - 途中で切れた時 (BS が `kya` → きゃ の ゃ を消す、語の確定がまとまりの中で切れる): **綴りは残った側に全部付く** (き に `kya`)。まとまりのかなが全部消えたら綴りも捨てる。
  - 出力の上限: F8 は濁点を 2 字に分けるので最大でかなの 2 倍 = 254 byte、`commit_buf[256]` (ime.h) に収まる。GUI の受け皿 `COMMIT_MAX` (userland/gshell/src/fep.rs) は 128 なので **256 に上げる** (R3)。
- 後変換の確定は `post_buf` をそのまま出す (新設 `commit_post`)。`commit_kana_direct` のカタカナ化 (ime_convert.inc) を通さないので、**カタカナモードでも F6 はひらがな** (R7)。
- 後変換中の切替 (R7): SHIFT+SPACE (`ime_toggle` の切、ime.c) は見えている `post_buf` を確定してから切る。`ime_set_mode` のモード替えは変換中と同じく入力中に戻す (ime.c)。
- 捨てる所 (sol §4): `ime_cancel_input` (ime.c — STOP・入力先の変更・持ち主の終了が通る) と、確定・ESC の取消で、綴り (`seg_n`・`raw_len`・`raw_off`) と POST を 0 に戻す。新設 `ime_spell_reset` を 1 か所に置いて呼ぶ。
- ESC: 届く所では BS と同じ。PC-98 の CUI のシェルの行編集では ESC は行の取消として IME より先に取られる (シェルは Action で受ける userland/shell/ui.c の `shell_run`、sys/input/input_policy.c の `capture_terminal`、読) — 今の未確定の ESC と同じ届き方で、段 A では変えない。**戻る鍵は BS を正**とし、受入で CUI と GUI の両方の ESC と BS を記録する。
- 両機種で同じ scancode (読): USB は `hid_jp_compat_sc[]` (sys/input/keymaps/hid_jp.c) が F6〜F10 → 0x67〜0x6B、変換 (HID 0x8a) → 0x35、無変換 (0x8b) → 0x51。Apple の 英数・かな は IME の切・入の Action で食われ (`hid_jp_actions`、sys/hal/input/kbd_merge.c の `input_capture_ime`) NFER にはならない。変換・無変換の無い鍵盤は Space と F6 で同じ操作が出来る。
- 既存の鍵との衝突 (読): IME は scancode だけを見るので、**未確定が有る間は修飾つきでも F6〜F10 を食う** (GUI の `feed` は修飾を渡さない fep.rs)。WM が先に取る SHIFT+SPACE (input.rs)・SHIFT+F10・GRPH+F4 (kbdnav.rs の `shortcut`)・デバッグの F1〜F5 (input.rs) は今どおり。t5a_display の F9・F10 = コピー・貼り付け (guest.rs) は未確定が無い時だけ届く。CUI の既定の表では F キーは keydata で届く (input_policy.c の `policy_read`)。input.rs は触らない。
- 入れない物: CTRL+U/I/O/P (Mac の CUI は CTRL+U が行の取消、input_policy.c の `term`)、CTRL+XFER (入切は SHIFT+SPACE が両機種に在る)。表示は `preedit_draw` (sys/kern/ime/ime_render.inc) に POST の枝を足し `post_buf` を変換中と同じ色で出す。

## 5. 単語登録 (決める事 4)
| 物 | 中身 |
|---|---|
| KAPI (末尾 1 本、v107) | `{"name": "ime_user_add", "ret": "int", "args": ["const char *yomi", "const char *kanji"], "target": "ime_user_add_facade"}` を `sys_time_set` の後ろへ。スキル os32-kapi-add に従う |
| 引数の契約 (R8) | どちらかが NULL・写せない (`copy_caller_cstr`、ime_dict_api.inc の `ime_user_delete_facade` と同じ)・`utf8_decode` (lib/utf8.h の `utf8_eq32`) が通らない → `OS32_ERR_INVAL`。読み = U+3041〜3096 と ー だけ、1〜31 byte (**かな 10 字まで**)。表記 = 1〜31 byte、U+0020 未満と U+007F なし。字形が有るかは見ない (辞書の語と同じ表示の道) |
| 戻り | 0 = `dict_user` に行が入った (SQLite の DONE) / `OS32_ERR_INVAL` / `OS32_ERR_NOSYS` = FEP が無い・学習 DB が開いていない (`store_ready` ime_dict.c が 0、`user.learn` が無い) / `OS32_ERR_IO` = 1 回開き直しても書けない |
| 部品の口 | `FepModuleApi` (sys/kern/ime/fep_module.h の `FEP_MODULE_OPS_VERSION`) の末尾に `int (*user_add)(const char *yomi, const char *kanji);`、`FEP_MODULE_API_SLOTS` 25 → 26、`FEP_MODULE_OPS_VERSION` 7 → 8。常駐側は `fep_module.c` に stub (NOSYS) と中継 (既にある他の口と同じ形)、部品側は `fep_body.c` の `ime_boot_connections` の隣 |
| 新設の関数 | `ime_user_add_facade` (ime_dict_api.inc)、`int fep_store_user_add(FepStore *s, const char *yomi, const char *kanji)` (ime_dict.c。`fep_store_learn` と同じ `dict_learn_once` を呼び、黙って戻らずに上の戻りを返す)。表 `dict_user` は変えない |
| 効き方 | 登録 = その読みで一番新しい確定と同じ行 → `USER_EXACT` の順でその読みの第 1 候補。後で別の候補を確定すればそちらが先 (学習と同じ) |
| CUI | `ime user add <読み> <表記>` → `Entry added.`。誤り: `ime: reading must be hiragana, up to 10 kana`・`ime: word must be 1 to 31 bytes`・`ime: user dictionary is not available`・`ime: cannot write the user dictionary (rc=%d)`。一覧・削除は既存の `ime user list`・`delete`。`print_usage` (userland/cmds/ime.c) に 1 行、clear の行に「登録した語も消える」と足す (同じ表)。両機種で同じ文言 |
| GUI | Start に「Add Word...」を Settings... の次に足す (userland/gshell/src/startmenu.rs、`ROOT_ITEMS` 6 → 7)。`open_wm_input` (modal.rs) を 2 回: `Reading (hiragana)` → `Word`。用途 `WM_PURPOSE_WORD_YOMI`・`WM_PURPOSE_WORD_KANJI` (新設)。**1 枚目の読みは modal.rs の状態に新設の `word_yomi: [u8; 32]`・`word_yomi_len` に写し** (R9)、2 枚目の OK で `ime_user_add` を呼んで 0 に戻す。どちらの取消でも捨てる。結果は `open_wm_message` で `Word added` か CUI と同じ誤りの文 (`ime: ` を除く) |

## 6. 学習 DB・dict_id・更新の順 (決める事 5)
- 学習の行は (読み, 表記) の文字列で辞書に依らない。dict_id が `mozc-oss` に替わるので、`user_meta` の照合 (ime_user_store.c) を「今の辞書の dict_id **か** `FEP_DICT_ID` (`ipadic-2.7.0`、ime_store.h)」の 1 行に直す。今の `/etc/fep_user.db` は書き替えずにそのまま読める。pos_table_version は 1 のまま (pos_id は全行 0)。
- cost_scale: `FEP_DICT_COST_SCALE` (ime_store.h) を `mozc-raw-kana-v1` に書き替える。fep_boot.c の `fep_meta_probe` は触らない。
- **置き場を替える** (R5、E15): `IME_DICT_PATH` (sys/kern/ime/ime.h) を `/db/fep_m.db` に。配備 (userland/deploy.yaml の `/db/` の guest の行)・PowerMac の導入 (tools/ppc/install_packages.py の `installer_packages`、tests/infra/ppc_install_media.py の `verify`) も同じ名前に。ホストの生成物の名前 `assets/fep.db` は変えない。S・L の名前 (ime_store.h の `FEP_DICT_PATH_S`) は配っていないので変えない。

| 更新の途中の組み合わせ | 起きる事 | 戻し方 |
|---|---|---|
| 古いカーネル + 新しい全体 (順を逆にした) | 古いカーネルは残っている `/db/fep.db` を開くので今までどおり動く | boot を入れて再起動 |
| 新しいカーネル + 古い全体 (boot だけ入れた) | `/db/fep_m.db` が無い → 起動の表示 `[services] SQLITE_ONLY: no FEP dictionary` (fep_boot.c の `fep_boot_start`)。IME だけが使えず、シェル・SQLite・hsync は動く | 全体の hsync → 再起動 |
| どちらでも | `/etc/fep_user.db` は触られない。hsync の KAPI の門 (userland/system/hsync.c の `man_kapi_check`) には頼らない | — |

- 更新の後、古い `/db/fep.db` (5.8 MB) は残る。`rm /db/fep.db` で消せる (新しい導入には入らない)。os32-realhw-update の手順に 1 行足す。
- 置き場を替えない時の症状 (採らない): 古い fep.mod + 新しい表は SQL の用意に失敗し (E15)、起動が rollback して MINIMAL (sys/kern/sqlite_engine.c の `services_boot`) になるか、IME を入れた時に `IME: Dict load failed, FEP disabled` (ime.c) になる (どちらかは読み切っていない)。

## 7. 配布・池・待ち時間 (決める事 6)
| 物 | 前 → 後 |
|---|---|
| 辞書 | `/db/fep.db` 5,826,560 B → `/db/fep_m.db` 9,077,760 B (測、+3.25 MB。古い方を消すまでは +9.08 MB) |
| `packages/NORMAL2.PKG` (無圧縮、今 5,827,247 B) | 約 9.08 MB (見) |
| PowerMac の導入 CD `boot.iso` (今 36,028,416 B) | 約 39.3 MB (見) |
| NHD (既定 200 MB)・FD | 足りる / FD は FEP を載せていない (build/packages.yaml の fep の行) |
| hsync (実機) | シリアル 115200 は 3.2 KB/s (docs/tasks/realhw/TASK_LAN_82557.md の `1. 分かっていること`) → 9.08 MB は約 47 分 (見)。LAN 版で入れる。実機の書き込み 0.20 MB/s → 約 45 秒 (見) |
| リポジトリ | `assets/mozc/` で +3.34 MB (測)、`assets/joyo_kanji.txt` を消す |
| SQLite の池 512 KB | 変わらない (予約 192 KB、cache 辞書 16 頁 + 学習 8 頁) |
| Space 1 回の頁の読み込み (cache 16、測) | 今: 語ごと 平均 4.6・**最大 37** → 後: 平均 2.8・**最大 5** (文節ごとに打って 平均 3.2・最大 6) |
| 待ち時間 | ホストで 43 → 14 µs/回 (測)。実機・NP21/W は測っていない。頁数が減るので今より遅くならない見込み (推) |

## 8. 段 B で捨てる物を作らない (決める事 7)
| 残る物 | 置き換わる物 (段 A では最小の直しだけ) |
|---|---|
| 鍵の表と `IME_ST_POST`・綴りの持ち方 | `/db/fep_m.db` と `tools/fep_to_sqlite.py` (専用の形へ) |
| `ime user add`・KAPI `ime_user_add`・GUI の入口・`dict_user` | 縮めて探す輪 (ime_convert.inc の `ime_input_key`) と `store_search_once` |
| 学習 DB の照合の直し、置き場を替えて順に依らなくする型 | cost_scale の照合 |
| **`assets/mozc/` の元データと LICENSE** (段 B の辞書・連接の表が同じ置き場に足す) | — |

段 B への申し送り: (d) の「残す行」(今の辞書に在る語) を段 B の辞書にも入れないと、段 B で fep_m.db をやめた時に同じ 6 割が出なくなる。

## 9. ファイルごとの変更一覧と段 (各 半日〜1 日)
取り込みは A1 + A2 を先 (同じ候補か A1 → A2 の順)、次に A3、A4a・A4b・A5 は後。新しいファイルは作る段でビルド・登録に載せる。

| 段 | ファイル | 中身 |
|---|---|---|
| A1 完全一致 | sys/kern/ime/ime_dict.c・ime_conn.c・ime_store.h (`FepConn.prefix`)・ime_convert.inc、docs (ime_dict.md・01_UI_CANDIDATE.md)、新設 tests/input/ime_convert_keys.py・tests/support/fixtures/ime_convert_keys/、tests/registry.toml | §3。検査 `ime_convert_keys` を登録 |
| A2 辞書 | 新設 assets/mozc/ (xz 2 本・LICENSE・README.OS32)、tools/fep_to_sqlite.py、build/assets.mk、build/ppc-install-boot.mk、assets/joyo_kanji.txt (削除)、tests/support/impact.py、THIRD_PARTY.md、sys/kern/ime/ime.h・ime_store.h・ime_user_store.c、userland/deploy.yaml、tools/ppc/install_packages.py、tests/infra/ppc_install_media.py、新設 tests/tools/fep_dict_words.py、docs (fep_to_sqlite.md・ime_store.md・ime_user_store.md・sqlite_engine.md・08_build.md)、.claude/skills/os32-realhw-update | §2・§6。検査 `fep_dict_words` を登録 |
| A3 鍵 | 新設 sys/kern/ime/ime_post.inc (ime.c が取り込む)、ime.h、ime.c、ime_convert.inc、ime_render.inc、userland/gshell/src/fep.rs (`COMMIT_MAX`)、docs/tasks/fep/06_MISC.md・01_UI_CANDIDATE.md | §4。`.inc` なので `build/fep-common.mk` の `FEP_BODY_NAMES` は変えない |
| A4a 登録 | sdk/kapi.json、sys/kern/ime/fep_module.h・fep_module.c・fep_body.c・ime_dict_api.inc・ime_dict.c・ime_store.h、userland/cmds/ime.c、userland/diag/fep_meta_test.c (`words` の節)、docs/KAPI_SPEC.md・ime_user_store.md | §5。`make clean` → `make all` ([ABI]) |
| A4b PowerMac | build/sources/ownership.mk の `OWN_COMPILE` (`\|powermac` を足す)、build/ppc-user.mk (`osriview` と同じ形の規則を `ime`・`fep_meta_test` に)、導入の一覧 (`osriview` の載せ方に合わせる) | `ime` の命令と診断を PowerMac でも組んで配る |
| A5 GUI の入口 | userland/gshell/src/startmenu.rs・modal.rs、tools/ops/gui_gate.py の `tb` (`ROW_CUI` 4 → 5、`ROW_HALT` 5 → 6) | §5 の GUI の行 |

常駐か部品か: 中身は全部 fep.mod (部品)。常駐に入るのは既存の型どおりの `fep_module.c` の stub と中継だけ (fep_boot.c は触らない)。

## 10. 試験 (受入 → 試験と変異)
| 受入 | 試験 | 変異 (1 行) |
|---|---|---|
| 6 語が 1 位、同じ入力から同じ辞書 | `fep_dict_words` (新設、ホスト): 道具で `assets/mozc` から一時の場所に 2 回作り、`ORDER BY cost,kanji` で 6 語の 1 位・dict_id・cost_scale・行数 25 万以上・**2 回の checksum (`dict_checksum`) が同じ**・(読み, 表記) の重複 0 を見る | `+ (20000 if k == y else 0)` を外す → わたし の 1 位が崩れる / `sorted` を外す |
| 語ごとに打って変換、鍵の表、次の字、綴り | `ime_convert_keys` (新設、ime_input_ops と同じ型): 鍵の処理 + ime_romkana.c を、決まった表を返す偽の `fep_store_search` と組む。**`ime_feed_key` の道と CUI の道の両方**で、候補の表示中の印字字 → 確定の列が先・次の未確定が後・次の打鍵が捨てられない事。§4 の表の全部の升、`kya` の BS、127 字の数字、STOP の後に綴りが残らない事 | 次の字の戻りを 0 に / `KEY_XFER` を外す / 後変換の確定に学習を足す / `ime_cancel_input` から綴りの reset を外す |
| 製品の引き方 (sol §10) | `fep_meta_test words` (既存の診断に節、ゲスト): 製品の fep.mod と辞書で、kyouha + Space が完全一致の語だけ・同じ表記が 2 度出ない・学習した語が先・33 件以上の読みで 32 件、`ime_user_add` → 第 1 候補 → `delete` で戻る、誤った引数 4 種の戻り | 受入で回す (登録検査にはしない — PowerMac の試験の RAM root に辞書は載らない見込み、b97b327e0 の前例) |
| GUI の登録 (sol §10) | gui_gate の台本: Add Word → 読み → 表記 → `Word added` → Run の欄でその読みを変換して第 1 候補。1 枚目の取消・2 枚目の取消で何も入らない。誤った読みで誤りの文 | — |

## 11. 初稿の 4 欄
- **ビルドの規則と出力の置き場**: 辞書 = `assets/fep.db` (build/assets.mk、依存を直す)・PowerMac は `$(HD_DIR)/FEP.DB`、ゲストの名前は `/db/fep_m.db`。部品 = `build/out/fep/fep.mod`・`build/out/ppc-powermac/fep/fep.mod`。KAPI の生成物は A4a で clean ビルド。
- **検査の関門と所要**: 新設 2 本は gates push・main、所要は `fep_dict_words` 約 6 秒・`ime_convert_keys` 約 3 秒 (見)。触った検査は §12。A2・A4a・A4b は両機種の `make all`。
- **pc98emu の受入手順** (利用者の入口、HDD の像): (1) CUI で SHIFT+SPACE → `kyou` Space Enter → 今日、同じく watasi・toukyou・nihon・taberu・pasokon (2) `kyou` Space の後 `ha` Enter → 「今日は」、続けて `.` Enter → 「。」 (3) `pasokon` F7・F8・F10・F6・NFER・BS・ESC (4) XFER で変換、未確定なしの F9・F10 がアプリに届く (5) `ime user add おーえす OS32` → `おーえす` Space → 1 位、`ime user list`・`delete`、長すぎる読みで誤りの文 (6) GUI: Run の欄で (1)〜(3)、長い読みを F8 で確定して欠けない、Start → Add Word... (7) `fep_meta_test words` (8) 更新の前に学習した語が更新の後も先に出る、再起動して残る (9) boot だけ入れた像で `SQLITE_ONLY` の表示とシェルが動く事。PowerMac は (5) と (7) (A4b の後)。
- **像の予算**: fep.mod (今 x86 38,332 B・ppc 54,244 B) は前方一致と続き読みを消す分と足す分で差し引き +約 1 KB、.bss +約 650 B (見)。常駐 +約 60 B (見)。HDD +3.25 MB (測)。FD と SQLite の池は変わらない。

## 12. 触る既存の検査と固定 (`touched_checks.py` で段ごとに引いた。全文は `work/touched_r2.txt`)
| 段 | 直接の検査 (週次専用は別) | 固定・目印 |
|---|---|---|
| A1 | 9 件 (c_dialect・include_layers・link_layers・input_exec_command・install_replace・pc98_loop_mount ほか)、週次 wm_ime_guard | 目印なし |
| A2 | 約 20 件 (ppc_hdd_install_7450・install_replace・input_policy_abi・build_identity・collection_contract ほか)、週次 ppc_install_media・ppc_hdd_install_7400/failure/reinstall/replace・ppc_media_build・ppc_fd_media・ppc_common_compile (tests/registry.toml)。文書の検査 (docs_*) は各段 | `tests/fs/install_replace.py` の `packages` の `FEP.DB`、`ppc_install_media.py` の `verify` の `/db/fep.db` を新しい名前に。`fep_meta_test` の「ID の不一致で学習が止まる」例が `ipadic-2.7.0` を使っていないか確かめる |
| A3 | 18 件 (**ime_input_ops**・gfx2_wm_bind/commit/gx/lease/propose/resume・input_policy_abi ほか)、週次 wm_ime_guard | ime_input_ops の目印 3 本は触らない行: `if (!services_public) return input_trygetkey();`・`before terminal injection. */\n    if (con_sink_is_enabled()) return input_getkey_wait(interruptible);`・`input_shift_state() & SHIFT_SHIFT` |
| A4a・A4b | 24 件 (bootcfg・build_sources・src_owner・gfx2_draw_abi・input_exec_boundary・ppc_sndl_* ほか)、週次 **ime_result**・kapi_abi・kapi_sync・gfx2_kapi_guard・ppc_fd_boot・ppc_palette_dac | `if (!api->ime_is_active() \|\| api->ime_get_mode() != IME_MODE_HIRAGANA)` (cmds/ime.c)・`return public_api()->trygetkey();` (fep_module.c)・ownership.mk の `ppc-powermac/fep/fep_import_stubs.S\|build/out/ppc-powermac/fep/fep_imports.json` は触らない行。kapi.json の `changed_slot` は既存の行 |
| A5 | 9 件 (gfx2_wm_* 6 本ほか) | startmenu.rs の `set_kind(st, kind);`・`set_kind(st, KIND_NONE);` は触らない。gui_gate.py の `ROW_*` を直す |

## 13. 未決 (ユーザーが決める物だけ)
| # | 争点 | 推奨 |
|---|---|---|
| U-1 | 辞書の元と大きさ: (d) Mozc 6000 以下 + 今の語を残す (9.1 MB) / (c) Mozc 6000 以下だけ (7.0 MB、**今出ている語の 64% が出なくなる**) / (a) IPADIC 26 本 (10.0 MB、順が劣り木が +12.3 MB) | **(d)**。語を減らさず、順が良く、段 B と元が同じ |
| U-2 | F9 (全角英数) | **段 A では入れない**。画面で半角と見分けが付かない (E5) |
| U-3 | 候補の表示中に次の字を打った時: 確定して次のかなを打ち始める (今は ASCII のまま出る)。助詞・句読点の後の Enter は要る | **変える** |
| U-4 | GUI の登録の入口を段 A に入れるか (Start →「Add Word...」、A5) | **入れる**。メニューが 6 → 7 行になる |
| U-5 | 辞書の元が替わると、候補の並びが今と変わる (今の読みの 26% で完全一致の第 1 候補が替わる 測。例: あぶら 脂 → 油、しゃけ 社家 → 鮭。学習した語は先のまま) | **受け入れる**。148 語では当たりが 70 → 124 に増える |

## 14. 完了の基準の案
- 6 語が §11 の手順 (1) で第 1 候補に出る (PC-98、利用者の入口)。`fep_dict_words`・`ime_convert_keys` が緑、変異が赤。
- §4 の表の全部の升が `ime_convert_keys` に 1 例ずつ在る。未確定なしの F6〜F10・XFER・NFER が今どおりアプリに届く。
- 登録・一覧・削除が CUI と GUI で通り、再起動の後も残る。更新の前の学習の行が更新の後も第 1 候補に出る。更新の順を逆にしても起動する。
- 両機種の `make all` と触った検査が緑。PowerMac は `ime user add`・`fep_meta_test words` が通る (A4b)。鍵盤からの受入は PPC-USB-KANA の段に渡すと台帳に書く。

## 15. 測っていない事
- 実機・NP21/W での変換の待ち時間、9 MB の辞書の導入 (PKG・hsync の LAN 版) と PowerMac の導入検査の所要。製品の SQLite が WITHOUT ROWID の表を今の構成で開けるか (ホストの SQLite で測った)。
- fep.mod の増分 (見積もりだけ)。Mozc の上流の commit と sha256 (試作は PM の作業置き場の `fep-next/dl/mozc` の写し)。148 語の外の文での当たり。(d) で残す語のうち、Mozc のコストが高い語が候補の下の方に並ぶ読みの数。
- CUI の行編集中の ESC の届き方 (§4)、古い fep.mod + 新しい表の症状がどちらか (§6)、全体の hsync が一覧に無い `/db/fep.db` を消すか (消す作りなら、順を逆にした古いカーネルは `SQLITE_ONLY` で起動し IME だけ使えない)、PowerMac で FEP の部品と辞書が開くか。
- `ime_convert_keys` で ime.c の鍵の処理を抜き出して組めるか (ime_input_ops は読み取りの関数だけを抜き出している)。

## 確定 (2026-12-23、U86: fable r1 → Opus と sol → PM の採否 → fable r2 → Opus「数行の直しで確定」、PM が反映)
本文より以下が優先する。
- F1 (§6・§9 A2): userland/system/install.c が辞書を /hd0/db/fep.db に直書きしている (PowerMac の導入)。A2 の触る物に足し、宛先は IME_DICT_PATH と同じ値の定数 1 つにする。tests/fs/install_replace.py で宛先の名前も見る。
- F2 (§3、U-3): 候補の表示中に次の字を打った時、次のかなを始めるのは a〜z だけ。それ以外 (。 、 数字・記号) は、残りのかなが無ければ ime_rk_append の出力を commit_buf の後ろに足して一緒に確定する。残りが有る時だけ ime_input_key へ渡す。受入 (2) も「今日 + 。」→「今日。」がすぐ確定、「10がつ」で「がつ」が変換できる、に直す。
- F3 (§6): 置き場の名前は /db/fep_m.db (S・L と揃える)。r2 の仮の名前 fep2 は、この写しでは直してある。
- F4 (§12 A2): build/programs.mk の fep_dic を fep_dic: assets/fep.db に。生成器の既定の入力を assets/mozc に。
- F5 (§2): 25 語と「30 対 6」の差は、台本が外れを重複を除いて数えるため。148 語は自作の 45 文で、案選びに使った文。
- F6 (§15): hsync は一覧に無いファイルを消さない。更新した機械には古い /db/fep.db (5.8 MB) が残る。手で消してよい。S に「残す語」が無く語が減る事を文書に書く。
- A2 は「元データと生成器」「置き場と学習の照合」の 2 つに分ける。A2 の最初に、製品の SQLite で WITHOUT ROWID の表が開ける事を確かめる。
- 段の順: A1 + A2 → A3 → A4a → A4b → A5。
ユーザーの決定 (2026-12-23「段A以降もOK」): U-1〜U-5 は全部推奨どおり。実装に出した。
