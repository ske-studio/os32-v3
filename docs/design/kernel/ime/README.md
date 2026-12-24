# kernel/ime/ — 設計
> 状態: **現行 (2026-10-31)** — 出所: DEP_DIR_D2_DESIGN・MEMMAP_V3・SLIM_KERNEL_DESIGN (D1 で移した)
ソース: `kernel/ime/`

### fep_module

- sys/kern/ime/fep_module.cのshift getterとfallback/関数表をinputへ。`getkey_wait(1)`→負値→abort_check、con_sink時の生バイト、拡張キー除外を維持。fep.mod import名・世代は変更しない。

| 段 | 内容 |
|---|---|
| FD 起動 (SQLITE_ONLY、D21) / 実失敗 (MINIMAL、D26) | SQLITE_ONLY は `db_*` 公開・FEP は §5-6 の**API 別 stub**。MINIMAL は `db_open` が `OS32_ERR_NOSYS` 系の 1 値 |

| 問い | 決定 / 案 |
|---|---|
| **未搭載時の stub (API 別)** — SQLITE_ONLY・MINIMAL で効く | `ime_is_active` = 0、`ime_get_mode` = 0、`ime_set_mode` / `ime_toggle` / `ime_set_render` = 無操作、`ime_switch_dict` = `OS32_ERR_NOSYS`、`ime_feed_key(k)` = **素通し (無入力の負値もそのまま返す、T4c-2の実装契約を保持)**、`ime_getkey` / `ime_getchar` = 生のキー入力に落とす (ブロッキング)、**`ime_trygetkey` = `kbd_trygetkey()` の生キー (非ブロッキング、無ければ −1)、`ime_trygetchar` = その文字** (CUI エディタの `vz_kbhit` が `ime_trygetkey` を回している `apps/edit/sys_keyboard.c:27`、`ime.c:851`)、`ime_user_*` = `OS32_ERR_NOSYS`。スロット順は維持 |

### ime

`static int ime_candidate_key(u8 ascii, u8 scancode)`
`return ime_input_key(ascii, scancode);`。g_imeと候補表示staticは元ファイルに残す

- [候補確定と透過キーの配送](ime_delivery.md): 共有の確定列・1件保留、取消と park/resume の契約。
- [辞書の接続の内部契約](ime_store.md): core と FEP が共有する型・定数・誤りの意味、接続の寿命。
- [2 接続と検索の合成・切替](ime_dict.md): システム辞書 RO と学習 DB RW、候補の合成、S/M/L の切替、回復、停止と再開。
- [学習 DB](ime_user_store.md): `/etc/fep_user.db` の置き場・形・検査と作成。
- [辞書のメタ情報の KAPI](ime_dict_info.md): `ime_dict_info` の 20 キー、byte で切る返し方、誤り。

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
