# sys/kern/console/console.c — テキストコンソールの表示とカーソル

> 状態: **現行 (2026-11-13)**

文字出力と論理カーソルを管理し、表示操作を backend に渡す。
GUI や V86 からの復帰時にも表示状態を整える。

## 落とし穴

- V86 が変更したカーソル状態を戻さないと、古い位置で点滅が残りうる。
  可視状態は CSRFORM の DC ビットで制御し、論理位置と同期する
  (`sys/kern/console/console.c`, `sys/kern/console/console.c` の `console_hw_cursor_enable()`)。
  V86 の CUI 復帰は `sys/platform/pc98/legacy/v86_io.c` の `gfx_state_for_os32()` から表示復元へ進む。
  復元は `sys/platform/pc98/display.c` の `display_restore_98()` でカーソルも再設定する。
  V86 復帰時のカーソル同期を直接守る専用試験は確認できていない。

## 内部設計と契約 (D1)

- `console_keep` は GUI 端末と起動ログに順に積む。`shell_putchar` と両機種の USB の記録専用出力が使う。
- `shell_print`・`shell_print_utf8`・`console_write` は `console_tee` で同じ記録を行い、`rshell_active` または `boot_serial_mirror` の間は `port_putchar` にも順に渡す。
- PowerMac は割り込み中の描画を避ける。停止する例外では最初の診断の前に `pm_console_halt` で描画先を外し、直列への写しを有効にする。復帰する例外ではどちらも変えない。

- consoleのrshell_activeはconsoleが保持（KAPI setterも維持）。con_sinkへの複写・描画抑止と独立、PC-98 の改行変換は serial_putchar に任せる。複写を一括putsに置換しない。

|所有者|残す状態・責務|呼ばれる文脈|
|---|---|---|
|sys/kern/console/console.c|cursor_x/y、scroll reserve、UTF-8処理、描画抑止、sink/bootlog/rshellの順序|起動前景・通常前景、既存診断の割込み側呼出しも待ち追加なし|

```c
/* sys/kern/console/console.cの例。抑止と論理状態の所有者は変えない。 */
void tvram_scroll(void) { con_backend_scroll(TVRAM_ROWS - g_scroll_reserve); }
/* clear: sink通知→GUIならreturn→backend_clear→cursor_x/y=0→sync */
/* cursor_sync: v86ならreturn→con_backend_cursor_at(cursor_x,cursor_y) */
```

- start時sink_disable→kbd_inject_discard→GUIだった場合だけclear→enableを保存。clearはV86でも書く現挙動を勝手に抑止しない。
- 起動ループは GUI シェルを載せる前に `console_text_gdc_stop()` (sink を有効)、CUI シェルの前に `console_text_gdc_start()` を呼ぶ。両機種で同じ (PC-98 は `sys/platform/pc98/kernel.c` の `pc98_shell_loading`、PowerMac は `sys/platform/powermac/shell_loop_ops.c` の `prepare`)。GUI 中に sink が有効でないと、全画面の子の表示で親の DRAW が退避されず、子の終了で PowerMac の FB が文字の画面に作り直される (req306)。gfx-powermac-shell が PowerMac の切替を検査する。

- `shell_putchar`・`shell_print` は ESC 列を解釈せず通常の文字として描画する。mirror/sink/bootlog へは元の byte 列を送る。console-cui-route-host が ESC 列の描画と mirror の byte 列を検査する。
