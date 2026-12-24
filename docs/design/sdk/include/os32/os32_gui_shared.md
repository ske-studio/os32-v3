# sdk/include/os32/os32_gui_shared.h — 設計
> 状態: **現行 (2026-10-31)** — 出所: API_CONTRACTS・DESIGN (D1 で移した)
ソース: `sdk/include/os32/os32_gui_shared.h`

### G6. システム色 (16 色固定、役割名で参照) — 確定 2026-09-04

| index | 役割 | RGB (0〜15) | 用途 |
|---|---|---|---|
| 0 | `TEXT` | 0,0,0 | 文字、枠 |
| 1 | `TITLE_ACTIVE` / `SEL_BG` | 0,0,8 | アクティブタイトル、選択背景 |
| 2 | `SHADOW` | 6,6,6 | 立体枠の影 |
| 3 | `DISABLED` | 9,9,9 | 無効文字 |
| 4 | `OK` | 0,10,0 | 成功表示 |
| 5 | `WARN` | 14,12,0 | 警告表示 |
| 6 | `FACE` / `TITLE_INACTIVE` | 12,12,12 | ボタン面、非アクティブタイトル |
| 7 | `WINDOW` / `TITLE_TEXT` | 15,15,15 | クライアント面、タイトル文字 |
| 8 | `CLOSE` / `ALERT` | 12,0,0 | 閉じるボタン、エラー |
| 9 | `LINK` | 0,10,14 | リンク、情報 |
| 10 | `ACCENT` | 12,0,12 | 強調 (アプリ任せ) |
| 11 | `LIGHT` | 14,14,14 | 立体枠のハイライト |
| 12 | `DESKTOP` | 0,8,10 | デスクトップ |
| 13 | `HIGHLIGHT` | 0,0,15 | 押下、フォーカスリング |
| 14 | `SEL_TEXT` | 15,15,15 | 選択項目の文字 |
| 15 | `EDIT_BG` | 15,15,14 | テキストボックス背景 |

白系が 7 / 11 / 14 / 15 で重なるのは、役割を分けておいて後で色だけ変えられるようにするため。
アプリは index ではなく役割名で参照する。ウィンドウ内でアプリがパレットを自由に変えることは
できない (ラスタ効果はフルスクリーン GFX の領分)。ただし G8 のリースで一部を貸す。

アプリ側の定数は [`os32_gui_shared.h`](../../../../../sdk/include/os32/os32_gui_shared.h)
の `GUI_SHM_OFFSET` / `GUI_SLOT_SIZE` を用いる。

| スロット内のブロック | 大きさ | 内容 |
|---|---|---|
| ヘッダ | 16B | `proto_version: u16`, `flags: u16` (bit0 OVERFLOW), `seq: u32`, `ring_head: u16` (アプリが書く), `ring_tail: u16` (WM が書く), `dropped: u16`, 予備 2B |
| 要求 | 512B | op ごとの構造体 (文字列は長さ前置、最大 256B) |
| 応答 | 512B | 同上 |
| イベントリング | 128 × 16B = 2KB | `Event` (T3)。WM が書き、アプリが読む |
| 引数バッファ | 8KB | 一括登録 (リストボックス 128 項目 × 40B = 5KB が 1 回で収まる) |
| 予備 | 約 5KB | 将来の追記用 |

### T4. ハンドルと所有者

- すべての ID は `index:16 | generation:16`。破棄後の再利用で generation が進み、古い ID は
  `ERR_STALE` で弾く。0 は無効。

### T5. バージョン

- SHM ヘッダの `proto_version`。WM は自分の版より新しい要求を `ERR_VERSION` で返す。
- op 番号・イベント種別・構造体は**末尾追記のみ**。

### T7. エラー

戻り値は `i32`: `>= 0` 成功 (件数やハンドル)、`< 0` は `OS32_ERR_*` の流儀で
`ERR_STALE` / `ERR_VERSION` / `ERR_FULL` / `ERR_ARG`
GetLastError は作らない。

> [要確認] 元文の ERR_ARG に対応する現行の共有エラー名は OS32_ERR_INVAL (sdk/include/os32/os32_kapi_shared.h)。

- 上限 16 (既存 `MAX_WINDOWS`)。flags は既存 `GUI_WF_*` を継承。

### U2. イベント (型付き、16B 固定) — 2026-09-05 に配置を確定

全種別を**共通ヘッダ 8B + ペイロード 8B** に揃える

C (`os32_gui_shared.h`) と Rust (`proto.rs`) は**大きさ (16)
と各フィールドのオフセット**を両方 static assert し、

共通ヘッダ (オフセット 0〜7): `kind: u8` (0) / `sub: u8` (1、種別ごとの小さな値) /
`serial: u16` (2、入力系のみ。他は 0) / `window: u32` (4、**完全な WindowId = index:16 |
generation:16**)。古いイベントは generation が合わないのでクライアントが捨てる。index の
再利用に制約は無い。

| 種別 | `sub` | ペイロード (オフセット 8〜15) | 備考 |
|---|---|---|---|
| `Paint` | 0 | `rect: {x,y,w,h: i16}` (8〜15) | G4。導出型 |
| `Configure` | 0 | `rect` (8〜15) | 位置・大きさが確定した。導出型 |
| `Close` | 0 | — | 閉じるボタン。破棄はアプリが決める |
| `Focus` | `in: 0/1` | — | |
| `Key` | `down: 0/1` | `scan: u8` (8) `ch: u8` (9) `mods: u8` (10) | U2a |
| `Text` | `len: 1〜8 \| more<<7` | `utf8: [u8; 8]` (8〜15) | U2a。全角 2 文字 + 2B。続きは `more` |
| `Pointer` | `buttons` | `x: i16` (8) `y: i16` (10) | 移動。合成される (T3) |
| `Button` | `down: 0/1` | `x: i16` (8) `y: i16` (10) `button: u8` (12) | |
| `Timer` | `id` | — | U5。導出型 |
| `Widget` | `kind` | `widget: u16` (8) `value: i32` (10、非整列) | クライアント側で合成 (U6) |
| `Modal` | 0 | `dialog: u16` (8) `result: i16` (10) | U4 |
| `Quit` | 理由 | — | WM からの終了要求。受けたら速やかに戻る |
| `Palette` | `active: 0/1` | — | G8 (末尾追記) |

FEP の確定文字列は `more` で連結するので機能は
同じ。
末尾追記のみ

決め:

- **`Key` は PC-98 スキャンコードをそのまま運ぶ**: `scan: u8` (= `KEY_*`)、`ch: u8`
  (変換後の ASCII、無ければ 0)、`mods: u8` (= `kbd_get_modifiers` のビットそのまま)、
  `down: bool`。スキャンコードは実機の定義なので将来も変わらず、ASCII の無いキーも表せる。

| 文字列 | 256B / 要求 |

色: GUI のシステム色は **16 色に固定**し、3 バックエンドで同じ見た目を保証する。
256 色はアイコン・画像にだけ使う。アイコン資産は必ず 16 色版を持つ。

- メッセージに**ポインタを載せない** (PD 切替で別アドレス空間になるため)。文字列などは
  SHM 経由で値渡し。API を切る時点でこの制約を型に埋め込む。

**型付きイベント** (enum + ペイロード、16B 固定)

## セッション要求とモーダルの結果

構造体・定数・consume の規則は `sdk/include/os32/os32_gui_shared.h` の op 65・66 の註が持つ。ここは WM 側の約束。

### セッション要求 (op 66)

- WM は要求を 1 件だけ私有の状態に置き、GUI の単独ループ (top-level) に戻ってから実行する。
  op のハンドラ・`OP_WAIT` の周期・syscall 境界のポンプから `exec_start`・VFS・`/etc/system.cfg` の更新を呼ばない。
  アプリの正常終了・CTRL+STOP・fault のどれでも要求は消えない。
- `LAUNCH` はアプリを 1 本増やす。今のアプリを終わらせないので `GUI_QUIT_REASON_REPLACE_APP` は配られない。
  実行の前に要求を消し、失敗したパスを繰り返さない。失敗は WM の MessageBox で知らせる。
- `SWITCH_CUI`・`SHUTDOWN` は全アプリへ Quit を配り、全部の回収の後に実行する。
- 確認のダイアログを出すのは Start の項目だけ。op 66・遠隔の `cui`・表示の故障からの `SWITCH_CUI` は確認なしで進む。
- `SWITCH_CUI` は `GUI=0` を `/etc/system.cfg` に書けた時だけ CUI シェルへ切り替える。書けなければ画面を戻し、GUI を続ける。
  表示の故障で抜ける時は `GUI` の値を書き換えない。
- `SHUTDOWN` は電源を切らない。画面を文字に戻して案内を出し、`sys_halt` を繰り返して戻らない (`sys_halt` 1 回は次の割り込みで戻る)。

### Quit と Modal の配送

どちらもリングが満杯でも捨てず、`dropped` に数えない。WM がスロットごとに保留を持ち、`OP_POLL` の準備と
`OP_WAIT` の周期で空きができるまで積み直す。スロットの持ち主が替わったら配らない。

### モーダル (op 64・65)

- 開いているダイアログは WM 全体で 1 枚。ほかのアプリや WM 自身の 1 枚が出ている間の `MODAL_OPEN` も `OS32_ERR_FULL`。
- 親は `arg` の窓、0 なら呼んだアプリの最前面の窓。窓が 1 枚も無ければ `OS32_ERR_STALE`。
- 結果の取得は `GUI_EV_MODAL` を受けた後に 1 回。完了を問い合わせる口は無い。取るまで同じアプリは次を開けない。
- ファイル選択のディレクトリの走査は `OP_WAIT` の周期で行い、`MODAL_OPEN` の中では行わない。
  長くて収まらない名前は表示するが選べない (切り詰めた別のパスを返さない)。
- WM 自身のダイアログは結果をスロットに残さず、用途ごとの後始末をその場で行う。

Icon16 の形式は `sdk/rust/os32api/src/gui/stub.rs` の `GuiIcon16`、描く規則は `userland/rust/libos32gui/src/icon.rs` の註にある。
