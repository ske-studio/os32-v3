# gshell の Settings — 起動設定

> 状態: **現行 (2026-12-22)** — 受入完了。main 6d32d97 (int-1221e)。ゲストの受入は pc98emu 依頼 398。実機 Ra266 (main 1a950e2) でも GFX だけが trident から geforce に変わり、次の起動で反映された。

## 1. 「起動」ページ

Start → Settings... の 4 行目「Boot : GFX...」から、次回起動時の表示装置を選ぶ。
候補・注意・理由は `gfxmode` と同じ機種別の表を `bootcfg.c` から得る。

| ページ | 操作 | 表示と結果 |
|---|---|---|
| 親 | 4 行目で →・Space・再クリック | 編集値と行を保持。OK / Cancel は settings.db にだけ効く |
| 選択 | ↑↓・クリックで移動、Return で先頭のボタン、Esc で親へ | 保存値に *。候補外は (not set)。別の値で Save... を押すと確認へ |
| 確認 | Tab・←→ で焦点移動、Return・Space・クリックで実行、Esc で選択へ | 旧値と新値、次回反映、注意、復旧方法。既定は Back。Save で予約して選択へ |

PC-98 は auto / pc98 / pegc / cirrus / geforce / trident。geforce でも GUI が 1 なら自動起動時は pc98。
文書を使えない場合は理由を表示し Back だけを置く。PowerMac は候補がなく、GFX を使わない旨と Back だけを表示する。

## 2. 保存

Settings を開く周回に `bootcfg_get` で GFX を読む。保存予約は親と独立し、`settings::consume` が
`bootcfg_update` で最新の `/etc/system.cfg` (JSON) の GFX だけを更新する。成功時は印を移し、
失敗時は戻り値を表示して再試行できる。今の画面は変えず、自動再起動もしない。

PC-98 で装置を検出できない場合は自動で pc98 に戻る。検出しても映らない場合は
インストール FD で起動し、`mount /hd0/ hd0 ext2`、`rm /hd0/etc/system.cfg` の順に実行して
FD を抜き HDD から再起動する。起動設定はすべて既定に戻る。

初版に入れず後に回した物 (ユーザー決定 2026-11-05): 日付と時刻、システム情報、マウスキー、ダブルクリック、FEP の取り分と辞書の設定。

## 3. 受入

- host の bootcfg で一覧・注意・理由、gfx2_wm_gx で同値、確認の Back、保存予約、候補なしを確認する。
- 両機種で一覧か理由を照合し、親の編集保持と残像の有無を確認する。
- PC-98 では案内 4 行、親の Cancel 後も GFX だけが変わること、不正な文書で保存できないこと、
  再起動後の反映と auto への復帰を確認する。
