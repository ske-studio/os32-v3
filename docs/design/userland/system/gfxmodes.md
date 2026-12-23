# gfxmode の一覧・モニタ情報・試験表示

ソース: `userland/system/gfxmodes.c`、`userland/shell/cmd_sys.c`

PC-98 と PowerMac のシェルは [同じ引数](../../../07_shell.md#gfxmode-list-と-test) を gfxmodes.bin に渡す。描画を開始して有効なアダプタの head 0 を調べ、終了してから文字を出す。

- list は現在の接続の推奨番号と全形式の行を取得する。conn_mask が 0 または現在の接続と重なる行を残し、深さで絞る。垂直周波数は小数第 1 位へ丸める。
- monitor は現在の接続の情報だけを読み、固定・範囲不明・EDID の記述子なし・範囲ありを区別する。クロック上限 0 は不明を表す。
- test は同じ接続の行から現在と同じタイミングを選ぶ。失敗時も描画を閉じる。設定は保存しない。
