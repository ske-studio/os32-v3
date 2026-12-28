# PowerMac の GUI ゲスト受入

`PPC_C_GUI=1` の像は `/etc/system.cfg` の `"GUI": 1` で gshell から始まる。

## 製品 HDD の受入

`python3 -B -m tests.infra.ci run --check ppc_gui_product --gate weekly --mutate`。
mac99 の 7450 と 7400 を順に使い、icount 無しで製品 CD の cdinst から空の IDE HDD に
Normal を導入する。HDD 単独で起動し、`os32gui` → Start → Programs → t5a_display.bin
から sh を開く。端末で ver・ls・tick、exit 後の再入力、入れ子の sh から親と端末への復帰を確認する。
Start → CUI mode の確認で戻る。

[段 G3 の手順](../../decisions/ppc/PPC_GUI_SHLIB_DESIGN.md) に従い、PNG は各段で開いて読む。
File Manager・edit_gui・Settings・about、日本語の入力と保存、一覧・エディタ・端末の
ホイール、開閉前後の mem、再入場、`os32gui on` 後の再起動と `os32gui off` も確認する。
CD と Minimal では gshell が見つからず CUI へ戻る。以下の guiprob は別の試験。


[詳細8 の M2-統合](../../decisions/gui/GFX_LIB2_D8_DESIGN.md) を確かめる。
製品の ISO には試行用の guiprob が入らないため、受入用の gshell と guiprob を別の出力先に組む。

## 候補の ISO と pc98emu への受け渡し

依頼元は候補の完全な SHA を `candidate` に設定する。候補のクリーンな作業木の直下で、
[ビルド環境と週次の実行条件](../../08_build.md) §8-4 に従い、両クロスツール
(`CROSS_DIR`、`PPC_CROSS_DIR`)、Rust、フォント、媒体用ツールを揃える。
pc98emu で組む場合も同じ手順を使う。

```sh
set -e
test "$(git rev-parse HEAD)" = "$candidate"
test -z "$(git status --porcelain)"
d=build/out/ppc-gui
make -j6 ARCH=ppc PLATFORM=powermac IMAGE=powermac KB_OUT=$d PPC_USER_OUT=$d/user PPC_C_GUI=1 PPC_GUI_TRIAL=m2 KB_ROOT_BINS=$d/user/c-gui/guiprob.bin $d/boot.iso
sha256sum "$d/boot.iso"
```

この make が通る事は、週次の検査 `ppc_gui_media` が見る。

PM は依頼番号、候補 SHA、専用の `boot.iso` の受け渡し先と上で得た SHA-256 を
pc98emu に伝える。通常の起動確認用の媒体と区別する。受け手は同じ候補の作業木で、
`iso` に受領した ISO のパス、`expected` に依頼の SHA-256 を設定する。
手元で続けて試す場合も、組んだ ISO とその値を使う。

WSL の実行には Python 3、Pillow、QMP の PNG 採取に対応する `qemu-system-ppc`、
seabios、`/usr/share/qemu/openbios-ppc` とディスク上の書き込み可能な `TMPDIR` が要る。
pc98emu では依頼間と週次を合わせた QEMU の上限 2 本のうち 1 枠を実行者が確保する。
`acc.sh` の PowerMac 段など 2 本を使う間は待つ。週次と共通の
`~/art/tools/.qemu.lock` を使い、次の台本の起動に `flock ~/art/tools/.qemu.lock` を前置する。
台本は mac99 の 7450、7455 を順に 1 本ずつ走らせる。終了後に枠を返す。

```sh
set -e
test "$(git rev-parse HEAD)" = "$candidate"
printf '%s  %s\n' "$expected" "$iso" | sha256sum -c -
out=$(mktemp -d "${TMPDIR:?}/m2.XXXXXX")
echo "$out"
python3 -B tools/ops/ppc_gui_accept.py --iso "$iso" --out "$out"
```

片方だけなら `--cpu 7450` または `--cpu 7455` を付ける。CPU ごとの出力先は毎回新しくする。
両 CPU の合否、`result.json` の SHA-256 と証跡の所在を依頼番号、候補 SHA とともに返す。

## 判定

- 子の guiprob は初回の PAINT で 176×74 のクライアントを白く塗る。A を押すと全面を無効にし、
  全面への青塗りを (32,32) から 32×32 にクリップして全面を COMMIT する。
  A を放すと同じ 32×32 だけを無効にし、試験用に矩形外も含めて私有面全体を黒く塗る。
  部分 COMMIT で青だけが黒に変わり、矩形外の白が残ることを確かめる。
- 再び A を押すと 240×120 に広げる。確定 Configure の画面座標と寸法を WIN_CLIENT_RECT と照合し、
  PAINT の矩形と右・下の拡張域を含む白地を確かめる。左ボタンを押したまま 32×32 を黒く再描画し、
  撮影後に QMP でマウスを外す。キーボードだけが残りボタンが解放されたことを確かめる。
- Ctrl と Pause で STOP を送る。親が EXEC_KIND_ABORTED を確認し、WM を動かす。
  その後、親は小さい窓を 1 枚出して A を待つ (窓の無いアプリは進まない、U136)。
  枠を含む旧窓全体がデスクトップ色に戻った画像を採ってから A で CUI へ進む。
  ここまでの各領域は静止ポインタ (319,199) の 10×16 だけを除き、全画素を比較する。
- Esc でリモートシェルを抜け、`/bin/guiprob.bin full` を実行する。800×600 の上端の保護行 64 行を除き、
  白地と (200,150) から 400×300 の黒矩形を全画素で照合する。x で明示的に閉じる。
  `M2 CLOSED` の後、子が z を待つ間に、起動前のプロンプト 56×16 と同じ画素が戻ることを確かめる。
  z で子を終了させ、`/bin/guiprob.bin cui` が実行でき、次のプロンプトも一致することを確かめる。

CPU 名のディレクトリに判定と観測値 (result.json)、各段の PNG、serial.log と qemu.log を残す。
領域の `box` は画面座標、`diff` は領域内の不一致を囲む矩形 (一致なら null)。判定に失敗すると
終了値は 1 で、可能なら failure.png も残す。

## カーソルの層の受入 (詳細5 の 5d-2)

[詳細5](../../decisions/gui/GFX_LIB2_D5_DESIGN.md) の 5d-2 の両機種で同じ手順 (Start → Run... で `gxfull` を起動) を PowerMac で通すには、
上の guiprob の受入の像とは別に、通常版の gshell を入れた像を組む。`PPC_C_GUI=1` の gshell は
`c_gui_accept` でデスクトップの直後に guiprob を起動するので、gshell だけ `PPC_C_GUI=0` で組んで差し替える
(カーネルの WM の起動は `PPC_C_GUI=1` のまま)。1 本目の make を先に回す (2 本目は gshell を組み直さない)。

```sh
out=build/out/ppc-5d2
gui=$out/desktop/gshell.bin
make -j10 ARCH=ppc PLATFORM=powermac IMAGE=powermac PPC_USER_OUT=$out/desktop PPC_C_GUI=0 "$gui"
make -j10 ARCH=ppc PLATFORM=powermac IMAGE=powermac KB_OUT=$out PPC_C_GUI=1 KB_GUI_BINS="$gui" \
  KB_ROOT_BINS="$out/user/gxfull.bin" all
```
