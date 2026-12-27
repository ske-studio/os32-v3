# gfxmode の一覧・モニタ情報・試験表示

ソース: `userland/system/gfxmodes.c`、`userland/shell/cmd_sys.c`

PC-98 と PowerMac のシェルは [同じ引数](../../../07_shell.md#gfxmode-list-と-test) を gfxmodes.bin に渡す。描画を開始して有効なアダプタの head 0 を調べ、終了してから文字を出す。

`gfxmode monitor` の行頭は 0 から始まる端子番号。例えば `0* VGA` は端子 0 が表示中。`gfxmode list [bpp] on <n>` は端子 n で使えるモードに絞る。端子は保存しない。

- `gfxmode test <bpp>|<WxH> [bpp] [Hz] on <n>` は monitor の端子番号 n で試す。終了時に元の端子とモードへ戻り、保存する場合も端子番号は残さない。
- `gfxmode second <n> <WxH> [bpp] [Hz]` は 2 つ目の画面を端子 n に出し、キー入力か 10 秒で閉じる。
- `gfxmode vblank` は 1 秒間の垂直帰線の回数を表示する。非対応なら `gfxmode: vblank is not available on this device` と表示する。
- `gfxmode gamma <r> <g> <b>` は赤・緑・青を各 0〜100 % で指定する。例えば `gfxmode gamma 100 70 70` は緑と青を弱める。
- `gfxmode dpms standby|suspend|off` は画面の省電力状態を試す。gamma と dpms はキー入力か 10 秒で終了し、ガンマは直線、電源はオンに戻る。失敗時は操作名とエラー番号を表示する。

- list は現在の接続の推奨番号と全形式の行を取得する。conn_mask が 0 または現在の接続と重なる行を残し、深さで絞る。垂直周波数は小数第 1 位へ丸める。
- monitor は表示中と接続を検出した端子ごとに、固定・範囲不明・EDID・申告を区別する。クロック上限 0 は不明を表す。申告は引数をすべて検査してから MON_CLK を空にし、MON_H・MON_V・MON_CLK の順で保存する。none も MON_CLK から消す。
- test は深さだけなら現在と同じタイミング、解像度指定なら set と同じ選択を使う。失敗時も描画を閉じる。Enter で見えたと答え、シェルの保存確認にも同意すると同じ引数で set を呼ぶ。
