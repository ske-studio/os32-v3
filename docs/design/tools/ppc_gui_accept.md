# PowerMac の GUI ゲスト受入

[詳細8 の M2-統合](../../decisions/gui/GFX_LIB2_D8_DESIGN.md) を手元で確かめる。
製品の出力と分けて、受入用の gshell と guiprob を入れた像を組む。
リポジトリの直下で実行する。Python 3、Pillow と QEMU の PowerPC 版が要る。

```sh
d=build/out/ppc-gui
make -j6 ARCH=ppc PLATFORM=powermac IMAGE=powermac KB_OUT=$d PPC_USER_OUT=$d/user PPC_C_GUI=1 PPC_GUI_TRIAL=m2 KB_ROOT_BINS=$d/user/c-gui/guiprob.bin $d/boot.iso
python3 -B tools/ops/ppc_gui_accept.py --iso "$d/boot.iso" --out "$TMPDIR/guest"
```

mac99 の 7450、7455 を順に 1 台ずつ起動する。片方だけなら `--cpu 7450` または
`--cpu 7455` を付ける。CPU ごとに新しい出力先を使う。

- 親の guiprob が窓を持つ子を起動する。初回の PAINT で白く塗る。USB の A を押したら
  32×32 だけ無効にし、面全体の黒塗りを PAINT 矩形でクリップして COMMIT する。矩形の内側だけが黒に変わることを見る。
  A を放すと client を 240×120 に広げる。確定の Configure と PAINT、拡張した部分の表示を確かめる。
- 左ボタンを押したままマウスを外す待ちに入る。再描画を撮ってから QMP で外し、
  キーボードだけが残りボタンが解放されたことを確かめる。Ctrl と Pause で STOP を送り、
  親で子の終了種別が EXEC_KIND_ABORTED になったことを確かめる。
- CUI に移ったら Esc でリモートシェルを抜け、`/bin/guiprob.bin full` を打って単独で全画面を開く。白地に黒い矩形を撮り、
  x で閉じて `/bin/guiprob.bin cui` が実行できることと、次のプロンプトの画素が全画面の前と一致することを確かめる。

`--out` の下の CPU 名のディレクトリに判定と観測値 (result.json)、各段の PNG、
serial.log と qemu.log を残す。判定に失敗すると終了値は 1 で、可能なら failure.png も残す。
