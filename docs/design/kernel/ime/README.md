# kernel/ime/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D2_DESIGN・MEMMAP_V3・SLIM_KERNEL_DESIGN (D1 で移した)
ソース: `kernel/ime/`

### 鍵盤ごとの操作

PC-98 と PowerMac の CUI・GUI はローマ字入力を使う。Shift+Space で入・切し、Enter で確定する。
USB は共通の JIS 配列で、半角/全角では切り替えない。Apple のかなと英数は繰り返し押しても同じ状態になる。

| PC-98 のキー | 役目 | USB の JIS (109) | Apple の JIS | US・Apple の US |
|---|---|---|---|---|
| (専用キー無し) | FEP 入・切 | Shift+Space | **かな 0x90 = 入、英数 0x91 = 切**。Shift+Space も可 | Shift+Space |
| XFER (0x35) | 変換・次の候補 | 変換 0x8A → sc 0x35。Space も可 | 無い → Space | Space |
| NFER (0x51) | 無変換 (ひらがな) | 無変換 0x8B → sc 0x51。F6 も可 | 無い → F6 | F6 |
| f･7〜f･10 | カタカナ・半角・英字 | F7〜F10 (0x40〜0x43 → sc 0x68〜0x6b) | 同じ | 同じ |
| カナ (0x72) | lock (GUI のマウスキー) | カタカナひらがな 0x88 → sc 0x72 | 無い (かな 0x90 も今は lock を反転させる。マウスキーの側の見直しは本線、ユーザー決定 2026-12-26) | 無い |
| かなの刻印 | **使わない** (両機種ともローマ字だけ) | 同じ | 同じ | 同じ |
| ー 、 。 「 」 | `-` `,` `.` `[` `]` | 同じ刻印 | 同じ刻印 | `]` `\` の刻印の位置 (US の刻印と 1 つずれる) |

### fep_module

- sys/kern/ime/fep_module.cのshift getterとfallback/関数表をinputへ。`getkey_wait(1)`→負値→abort_check、con_sink時の生バイト、拡張キー除外を維持。fep.mod import名・世代は変更しない。

| 段 | 内容 |
|---|---|
| SQLITE_ONLY / 実失敗 (MINIMAL、D26) | SQLITE_ONLY は `db_*` 公開・FEP は §5-6 の**API 別 stub**。MINIMAL は `db_open` が `OS32_ERR_NOSYS` 系の 1 値 |

| 問い | 決定 / 案 |
|---|---|
| **未搭載時の stub (API 別)** — SQLITE_ONLY・MINIMAL で効く | `ime_is_active` = 0、`ime_get_mode` = 0、`ime_set_mode` / `ime_toggle` / `ime_set_render` = 無操作、`ime_feed_key(k)` = **素通し (無入力の負値もそのまま返す、T4c-2の実装契約を保持)**、`ime_getkey` = 生のキー入力に落とす (ブロッキング)、**`ime_trygetkey` = `kbd_trygetkey()` の生キー (非ブロッキング、無ければ −1)** (CUI エディタの `vz_kbhit` が `ime_trygetkey` を回している `apps/edit/sys_keyboard.c:27`、`ime.c:851`)、`ime_user_*` = `OS32_ERR_NOSYS`。スロット順は維持 |

### ime

`static int ime_candidate_key(u8 ascii, u8 scancode)`
`return ime_input_key(ascii, scancode);`。g_imeと候補表示staticは元ファイルに残す

- [候補確定と透過キーの配送](ime_delivery.md): 共有の確定列・1件保留、取消と park/resume の契約。
- [辞書の接続の内部契約](ime_store.md): core と FEP が共有する型・定数・誤りの意味、接続の寿命。
- [候補の合成](ime_dict.md) は学習 DB と kkc.dic を使う。回復、停止と再開もここに記す。
- [学習 DB](ime_user_store.md): `/etc/fep_user.db` の置き場・形・検査と作成。
- [辞書のメタ情報の KAPI](ime_dict_info.md): `ime_dict_info` の表示項目、byte で切る返し方、誤り。

### 末尾の行の保護 (スクロールの予約)

未確定の表示はコンソールの最下行、候補の一覧はその上の 3 行に出す。アプリの出力のスクロールに巻き込まれないよう、
`tvram_set_scroll_reserve(行数)` (`sys/kern/console/console.c`) で下から数えた行をスクロールの対象から外す。

| 状態 | 予約 |
|---|---|
| 日本語入力が切 | 0 (全行をスクロール) |
| 入 (入力中・変換中・後変換) | 1 |
| 候補の一覧を開いている間 | 4 (一覧 3 + 未確定 1) |

- 一覧を閉じる経路 (確定・取消・モード変更・`ime_cancel_input`) は、予約を 1 か 0 に戻し、下の文字を元に戻す。
- コンソールの折り返しは `CONSOLE_LAST_ROW` (= 行数 − 1 − 予約) で判定する。新しい出力の経路も最下行を直に使わない。
- 予約が 0 から 1 になる時に論理カーソルが最下行に在れば、先に 1 行スクロールしてカーソルを上げる。
  入力中の行を未確定の表示が上書きしないため。
