# G4 で Rage 128 のドライバを初めて動かす日の手順

> 上位: [TASK_PPC_REALHW](TASK_PPC_REALHW.md)、設計は [RAGE128_DRV_DESIGN](../../decisions/ppc/RAGE128_DRV_DESIGN.md)
> 状態: **計画 (2026-12-28、r3)** — コードを読んで書いた案。実機の Rage 128 ではまだ始めていない。始めるのはユーザーの合図の後。
> 完了の基準: B〜E (段 1)、段 2・3 の見直し、F (段 4)、G の見え方がそろい、最後の起動が今までの画面 (OF-fb) に戻る
> 読んだ木: main 62deb4483 (int-1228g、KAPI v123、ABI の世代 10)。機体: PowerMac3,3、Rage 128 Pro (1002:5046)、1920x1200、モニターは EIZO EV2455 (アナログ)。HDD は `hd1` (OF では `ultra1`)。**NVRAM の既定の起動先は HDD** (ユーザーが書き換えた)。電源か `reboot` だけで HDD から上がり、OF の出力は画面 (見込み)。TFTP の台本と OF の telnet は使わない。
> 略号: R/ = `sys/dev/video/rage128/`、P/ = `sys/platform/powermac/`。**ノ** = 実機ノートのセッション (LAN の rshell・LOG・カメラ)、**ユ** = ユーザー (G4 の鍵盤・画面・電源)。「段 N」= `RAGE128_STEP` の値。組んでも動かしてもいない。「確かめた」はコードを読んだ事、実機の値は全部見込み。

## 0. 画面が映らなくなった時の戻し方 (上から順に試す)

| # | する事 | 誰 | なぜ戻るか (根拠) |
|---|---|---|---|
| 1 | **何もせず 15 秒待つ** (`gfxmode test`・`dpms`・`gamma` と Settings → Screen の試しの間) | — | 試しは鍵か 10 秒で閉じ、元の行へ戻す (`userland/system/gfxmodes.c`)。戻りは文字の画面の `init` が既定の行を書き直す (R/`r128_v1.c`) |
| 2 | LAN の rshell で `reboot` (画面は見ない。返事が無くても 1 回打つ) | ノ | 表示と rshell は別。`GFX=of_fb` は部品を読む**前**に書いて同期済み (P/`rage128_boot.c` の `pm_rage128_load`) なので、次の起動は必ず今までの画面。`RAGE128_STEP` は残るが、Rage 128 を読まない起動では使われない |
| 3 | rshell が 30 秒返らない → 電源ボタンを長押しで切り、入れ直す。**何も打たない** | ユ | 既定の起動先が HDD なので、そのまま今までの画面 (of_fb) で上がる。OF がカードを組み直す (見込み)。起動の時に fsck が走り得る |
| 4 | 上がらない → 電源を入れてすぐ `Command+Option+O+F` → `boot ultra1:2,\LOADER.ELF` | ユ | G4_PROCEDURE の「実機の結果」で通った道 |
| 5 | HDD から上がらない → OF で `boot enet:192.168.2.12,LOADER.ELF,192.168.2.201,192.168.2.12` → `fsck hd1`、だめなら `losetup` → `cdinst` で入れ直し | ユ+ノ | 網の root は書けないので 1 回きりの書き戻しが必ず失敗し、Rage 128 は読まれない。画面は of_fb |

- 画面が黒くても OS は動いている場合がある: `init` は失敗すると消灯したまま返る (R/`r128_v1.c`)。LOG に `[rage128] init step=flush rc=…` か `step=mode`、続いて `FB off step=target`。→ 2。
- CPU が止まると、その後の行は残らない。値の行は引き取りの**前**に LAN へ出る。必ず届くのは `[rage128] step=N` → `[rage128] diag end rc=0` まで (その後 300 ms 送る)。最後の行がこれなら、止まったのは引き取りの中。**段 N で止まり、段 N−1 で通っていれば、原因は N で増えた 1 つ** (2: CCE の microcode と PIO、3: 輪 = バスの主と GART、4: 割り込み)。

## 1. 決まり

- **1 回の起動で増やすのは 1 つ。** 段 1 の起動で B〜E を続けて通し、次の起動から 2 → 3 → 4 と 1 つずつ上げる。上げた起動で見直すのは 3 章の「見直し」の列だけ。**段を下げて続けてよい**: 段 N で止まったら、戻し方の後に N−1 の設定で上げ直し、残り (その段でできる物) を続ける。同じ段で 2 回止まったら、その段より上はその日は終わり。
- **Rage 128 で上がるのは毎回 1 回きり**。起動のたびに 2 章の型 (`gfxmode rage128 N`) を打ち直す。
- NVRAM はこれ以上書かない。`setenv` を打たない。止まったら先に画面全体を撮る (OF の絵が残る = 消灯の前、真っ黒 = 消灯〜点灯の間)。ユーザーは文字の画面で `Esc` を押さない (rshell を開いたままにする)。ユーザーがするのは、画面を見る事、E・G の GUI の操作、戻し方の 3・4 だけ。
- `gfxmode test` は鍵を押さず 10 秒待つ (結果は `timeout`)。Enter を押すと保存の問いが出て、鍵盤の入力待ちで止まる (`userland/shell/cmd_sys.c`)。

- **「値だけ採って引き取らない」起動は、この手順では作れない。** 前の版は、OF の telnet から起動すると出力が画面でないので部品が降りる作りを使っていた。鍵盤で OF に入って `boot ultra1:2,\LOADER.ELF` を打つと、出力は画面なので引き取りまで進む。値は引き取りの前に LAN へ出るので、段 1 の LOG で見る。

## 2. Rage 128 で上げる時の型 (毎回。全部ノ)

段は `gfxmode rage128 <1〜4>` で書く (`userland/shell/cmd_sys.c` の `cmd_gfxmode`: `RAGE128_STEP` を引用符なしの数で書き、続けて `GFX=rage128` を書く)。段を省いた `gfxmode rage128` は保存済みの値のまま。1〜4 のほかは使い方が出て何も書かない。

| 順 | 打つ・見る | 正しい結果 | 違った時 |
|---|---|---|---|
| 1 | `gfxmode rage128 N` | `GFX=rage128` を含む緑の 1 行 | 赤い字 = 書けない。使い方が出る = 像が古いか N が 1〜4 でない。止める |
| 2 | `cat /etc/system.cfg` | `"RAGE128_STEP":N` (引用符なしの数、N が今から上げる段) と `"GFX":"rage128"`。**ここで違えば `reboot` しない** | 打ち直す。直らなければ止めて PM へ |
| 3 | LOG の採取を新しいファイルで始めてから `reboot` | 何も打たずに HDD から上がる | 戻し方 3 |
| 4 | LOG を見る | `[rage128] output_match=1` → 値の行 → `edid … removed=0` → **`[rage128] step=N`** → `diag end rc=0` → `takeover window=94000000 shadow=2304000` → 送り方と割り込みの行 (下の表) → `FB text ready generation=` | `step=` が N と違う = 先へ進まず `reboot` |
| 5 | カメラで画面全体を 1 枚、`cat /etc/system.cfg` | 今までと同じ文字の画面。`GFX` が `of_fb` (1 回きりが効いた) | `rage128` のまま = 止めて PM へ |

| 段 | 送り方の行 (R/`r128_pkt.c` の `r128_send_start`) | 割り込みの行 (R/`r128_irq.c` の `r128_irq_start`) |
|---|---|---|
| 1 | 何も出ない (MMIO) | 何も出ない (4 より下では始めない) |
| 2 | `[rage128] cce pio ok`。`cce pio none` = MMIO へ落ちた (3D は出ない。控えて、段 3 へは上げない) | 何も出ない |
| 3 | `[rage128] ring ok`。`ring none` = CCE へ落ちた (控えて進む。段 2 と同じ動き) | 何も出ない |
| 4 | 段 3 と同じ | 必ず 1 行: `vblank irq=N ok` / `vblank irq none` (100 ms 来ない) / `vblank irq no line` (線が引けない) / `vblank irq=N register rc=…` (登録の失敗)。`ok` 以外は控えて進む (F は読み取りの待ちになる) |

| そのほかの LOG の行 | 意味 | する事 |
|---|---|---|
| `[rage128] one-shot write failed, not loading` | root に書けない | カードに触っていない。HDD から起動したか確かめる |
| `no clut -> of_fb`・`no usable OF mode -> of_fb`・`diag end rc=1` | OF の出力が画面でない | 引き取らずに of_fb で上がる (値だけ採れた)。止めて PM へ (起動の道を見直す) |
| `no OF row -> of_fb`・`compare skipped: …`・`invalid BAR …`・`PCI unavailable …`・`vram=…`・`map failed`・`[gfx] module init rc=…` | 時計の値が式に合わない、または機種の側か部品の読み込みで断った | of_fb で上がる。その行を PM へ。先へ進まない |

## 3. 段の一覧 (止まらなければ再起動 5 回、約 1 時間 45 分)

| 起動 | 設定 | 新しく増える物 | この起動でする事 | 見直し (上げた段で) | 進む条件 |
|---|---|---|---|---|---|
| 0 | of_fb (今の起動) | — | 像・LOG の確かめ、保存済みの行を消す | — | `ver` の Commit が 62deb44 |
| 1 | 段 1 | 引き取りと MMIO の描画 | 値の照合 (LOG) → B → C → D1 → D2 → E1 → E2 | — | 文字・`hal_test done`・GUI。D1 へは値の照合が合った時だけ |
| 2 | 段 2 | CCE (microcode、PIO) | 見直し → **G (カードの 3D)** | `help` のスクロール、`hal_test` | `cce pio ok`、G の見え方 |
| 3 | 段 3 | 輪 (バスの主、GART) | 見直し → G の 2 行だけ | `help`、`hal_test`、`gfxdiag 3d`、`g3ddemo -t` | `ring ok`、同じ見え方 |
| 4 | 段 4 | 帰線の割り込み | 見直し → F → (時間が余れば) H 動画の重ね合わせ | GUI (E1 の操作だけ) | `vblank irq=N ok`、59〜61 |
| 終 | of_fb | — | 元に戻った事、`gfxmode set default` | — | `ver` が OF-fb |

## 4. 段ごとの表

**起動 0 (of_fb のまま)**

| 誰 | 打つ命令 | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|
| ノ | `ver`、`ls /boot` | `Commit: 62deb44`、`GFX:` に `OF-fb` と `1920x1200`。`rage128.mod` がある | 像を入れ直す (7 章) |
| ノ | `gfxmode set default` | `gfxmode: saved default`。**保存した行が残ると、B の最初の `init` で時計まで書く** (P/`console_text.c`) | `could not save` = 止める |
| ノ | `g3ddemo -t` | `g3ddemo: 100 … ms route=cpu` の 1 行 (G と比べる基準。重ければ ESC) | 控えて進む |

**起動 1 (段 1) の LOG: 値の照合 (D1 へ進む条件)** — 2 章の型を `gfxmode rage128 1` で。値の行は引き取りの前に出るので、画面が出なくても残る。B・C は値が合わなくても進めてよい。

| 控える行 (LOG の文のまま) | 見込み | 違った時 |
|---|---|---|
| `[rage128] command=%04x bar0=%08x bar2=%08x ref_kHz=%u` | bar0=94000000 bar2=90000000 ref_kHz=29500 | ref が 2950 等なら単位違い。止めて PM へ |
| `[rage128] 0008=%08x DIV_SEL=%u`、`PLL %02x=…` の 5 行、`%04x=%08x` の 17 行 | `00f8` = VRAM の量 (01000000 か 02000000)、`0040=00000000` | `0040` が 0 でない = 段 4 へ上げない (6 章 4) |
| `[rage128] 00b0=%08x bank=%u diff=%d first=%d` | diff=0 (OF の色表と同じ。-1 は色表が無い) | 控えるだけ |
| `[rage128] wraps=%u max=%u elapsed_us=%u v_cHz=%u` | v_cHz が 5989 前後、max が 1234 | 0 なら走査が止まっている。止める |
| `[rage128] rd=%u XCLK_10kHz=%u ht=%u vt=%u`、`pixel_kHz=%u h_Hz=%u v_cHz=%u match=%d` | rd=65、ht=2080、vt=1235、pixel_kHz が 153854 前後、match=1 | match=0 = 式の入力が違う。D へ進まない |
| `[rage128] %04x ok` が 7 行 (PLL・02e0・02e4・0200・0204・0208・020c) | 全部 `ok` | `want=… got=…` が 1 つでも出たら、B・C は進めるが **D は止める** (ほかの行の計算が合わない) |
| `0050=` の値 | 03000200 (カーソルの bit 16 は不問) | ほかの bit が立っていたら D を止める (6 章 5) |
| `[rage128] step=1` | 1 | 1 でない = 段 1 のつもりで上の段が動いている。B の後すぐ `reboot` し、型の 2 を見直す |
| 最初の `[rage128]` の行から `diag end` までの、ノート側の受信の時刻の差 | 300 ms 以内 | 超えたら控えて PM へ (6 章 2。止まった時に値が欠ける) |

**起動 1 (段 1): B 引き取り → C 文字と描画**

| 段 | 誰 | 打つ・する | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|---|
| B | ユ | 画面を見る | 起動の絵 → 文字。字の大きさ・桁は今までと同じ。ちらつき・縦の帯が無い | 黒・乱れ: 撮って戻し方 2 |
| B | ノ | `ver`、`nosuchcmd` | `GFX:` に `Rage128` と `1920x1200`。エラーが赤い字。LOG に `cce`・`ring`・`vblank` の行が無い | `OF-fb` = 引き取っていない。色が違う: 撮って進む (D2 の前に PM へ) |
| C | ノ | `help` | 画面が上へ送られ、行が欠けない。プロンプトのカーソルが出る | 極端に遅い (1 行 0.1 秒) = 描画が詰まっている (6 章 6)。`reboot` |
| C | ノ | `/host/hal_test.bin` | `backend rage128 screen 1920x1200 …`、`how fill=… copy=… expected=…` で 3 つが同じ、`pixels=1`、`overlap … pixels=1`、`hal_test done` | 3 行を控えて止める |
| C | ノ | `gfxdiag display`、`gfxdiag surface`、`gfxdiag scroll` | `gfxdiag display OK`・`gfxdiag surface OK`、`gfxdiag scroll driver=rage128 route=… rows=…` と `gfxdiag scroll OK` | `FAIL rc=…` を控える。文字が戻れば進む |
| C | ノ | `gfxdiag 3d` | `gfxdiag 3d driver=rage128 route=cpu tex=…`、`gfxdiag 3d OK` (段 1 ではカードの 3D は出ない) | `route=fixed` = 段が 1 でない。LOG の `step=` を見る |

**起動 1 の続き: D1 (8 bit の大きさ)・D2 (深さ)・E1・E2 (GUI)** — D は 1 行ずつ、打って 10 秒待つ。毎回カメラ 1 枚とモニターの表示 (解像度・周波数) を控える。

| 段 | 誰 | 打つ命令・する事 (この順) | 正しい見え方 | 違った時 |
|---|---|---|---|---|
| D1 | ノ | `gfxmode monitor`、`gfxmode list` | `0* VGA …`。一覧に 1〜8 (8 bit)・9〜16・17〜24、`*` は 6 (1920x1200) | 行が少ない = 外された。LOG の `removed=` を見る |
| D1 | ノ | `gfxmode test 960x600` | 上半分に 8 色の帯 (赤 緑 青 黄 水 紫 白 黒)、下半分に灰色の段、四隅に白い枠、中央に `960x600 8`。モニターの表示は 1920x1200 のまま。10 秒後に文字へ戻り `gfxmode: 960x600 8bit 59.9Hz timeout, back to console (close 0)` | 戻らない: 戻し方 1 → 2。**ここで出なければ D を止める** |
| D1 | ノ | `gfxmode test 640x480` → `640x400` → `800x600` → `1024x768` → `1280x1024` → `1600x1200` | 同じ絵。640x400 は上下が黒。800x600 は絵が斜めに崩れない | 出ない行は控えて次へ。2 行続けて出なければ止める |
| D2 | ノ | `gfxmode test 16` → `gfxmode test 32` → `gfxmode test 960x600 32` → `gfxmode test 1920x1200 32` | 帯の色の順が同じ、灰色がなめらか (最後は窓の外の道) | 赤と青が逆・縞: 撮って止める。960x600 32 が出ないと G の窓は 640x400 で |
| E1 | ノ→ユ | `os32gui`。ユがポインタを四隅へ、窓を左上・右下へ動かす、端末で `ls` → Start → `CUI mode` → Yes | ポインタが欠けず残らない、窓の跡が残らない、字が崩れない。文字の画面に戻る | 撮る。操作できない・黒: 戻し方 2 |
| E2 | ノ→ユ | `gfxmode set 960x600 32` (`gfxmode: saved 960x600-32bpp@60 …`) → `os32gui` → E1 と同じ操作 → Settings → Screen で 640x400 を試す (保存しない) → CUI | 960x600 (2 倍の大きさ)、色が合う。試しは 10 秒で戻る | 撮って CUI へ。戻し方 1 |

**起動 2 (段 2): 見直し → G カードの 3D** — 型を `gfxmode rage128 2` で (段 3 は `3`)。見直しは `help` と `/host/hal_test.bin` (C と同じ見え方。段 1 と `how` の 3 つの値が同じ事)。段 3 の起動では G の上 2 行だけを繰り返す (頂点が GART から読まれる道に替わる、`userland/lib/g3d/g3d_list.c`)。

| 順 | 誰 | 打つ・する | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|---|
| G1 | ノ | `gfxdiag 3d` | `gfxdiag 3d driver=rage128 route=fixed tex=2x1024`、`gfxdiag 3d OK` (64x64 に赤と緑の三角を重ね、手前の赤と地の色を読み戻す = 奥行きと色) | `route=cpu` = CCE が立っていない。`FAIL (16,16) want=… got=…` を控える (色の並びか奥行き)。文字が戻れば進む |
| G2 | ノ | `g3ddemo -t` (`help` で画面を送った**直後**に打つ) | 全画面。最初の 1 枚で前の文字が残らない・絵が上下にずれない (スクロール直後の消し)。市松の立方体が回る。`g3ddemo: 100 … ms route=fixed`。終わると文字の画面が元どおり | `route=cpu` = 面がカードに入らなかった (自動で CPU へ)。絵が崩れる・戻らない: 撮って `reboot` → 段を下げる |
| G3 | ノ→ユ | `gfxmode set 960x600 32` → `os32gui` → 端末で `g3ddemo` (窓) | 見る順: **表裏** (立方体の裏の面が透けない、面が欠けない) → **色** (市松が白と色、地が暗い青。赤と青が逆でない) → **奥行き** (奥の面が手前に出ない、ちらつかない) | 撮る。窓だけ崩れて GUI が動く = 控えて窓を閉じる。出ない・重い時は `gfxmode set 640x400 32` で同じ手順 (G2 を小さくするには、型の前に `gfxmode set 960x600` を打った起動が +1 回、任意) |
| G4 | ユ | 窓を閉じる → 別の窓を動かす、端末で `ls`、ポインタを動かす | **直後の GUI の色が元どおり** (色の mask が戻った。字・枠・ポインタの色が欠けない) | 色が欠ける・1 色だけ出ない = mask が残った。撮って CUI → `reboot` (6 章 8) |
| G5 | ユ→ノ | Start → `CUI mode` → `help` | 文字の画面が元どおり、送りが崩れない | 戻し方 2 |

**起動 4 (段 4): 見直し → F → H (時間が余れば) → 終わり** — 型を `gfxmode rage128 4` で。

| 段 | 誰 | 打つ命令 | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|---|
| 見直し | ノ→ユ | `os32gui` → E1 の操作 → CUI | E1 と同じ。画面の切り替えが帰線に合い、ちらつかない | 固まる = 割り込みの線が下がらない (6 章 4)。戻し方 2 → 段 3 で続ける |
| F | ノ | `gfxmode vblank` を 3 回 | `gfxmode: N vblanks per second`、N が 59〜61。LOG に `vblank irq=N ok` | `vblank is not available on this device`・N が外れる: 控える |
| H | ノ→ユ | `gfxdiag overlay -t 5` (時間が余れば。段 3 の後ろでもよい) | 縞の裏の上に 160×120 のこまが 9 場面 (yuy2・yv12・i420・nv12・端の 2 つ・鍵・動き・消し)、鍵か 5 秒で次へ。`gfxdiag overlay driver=rage128 fmt=yuy2 route=layer` など 4 行 (見込み: nv12 だけ `cpu`) と `gfxdiag overlay OK`。ユが色 (赤と青)・ずれ・端の切れ方・消した後の残りを見る | `FAIL <段> rc=…` を控える。絵が残る・文字が戻らない: 戻し方 2。文字が落ちた時の表示は重ね合わせを消してから出す (P/`console_text.c`) |
| 終 | ノ | `gfxmode set default` → `cat /etc/system.cfg` → `reboot` → `ver` | `GFX` が `of_fb`、`GFXMODE` が無い (`RAGE128_STEP` は 4 のまま残る。無いのと同じ)。次の起動は `OF-fb` の 1920x1200 | `Rage128` のまま = 止めて PM へ |

## 5. まだ無いので手順に入れない物

- `RAGE128_STEP` を消す命令 (4 にすれば無いのと同じ)。値だけを出して引き取らない起動 (telnet が前提だったのでやめた。値は段 1 の LOG で見る)。
- 32 bit の全画面の 3D: 文字の画面は必ず 8 bit なので、文字の画面から打つ `g3ddemo` は 16 bit の面に描いて CPU が写す。32 bit はカードの 3D を GUI の窓で見る (G3)。 プログラムの 3D (`g3ddemo -p`): Rage 128 は断る (R/`r128_3d.c` の `walk`)。「装置が無い」の文が出る。打たない。
- 動画 (MPEG) の復号をカードに任せる道 (`gfxdiag video`・`mpeg` は打たない)。重ね合わせは H の `gfxdiag overlay` だけ。GeForce の 3D は PowerMac では使えない (部品が `MOD_geforce_ON := pc98`)。2 つ目の画面 (`heads` = 1)、`gfxmode diag` (PowerMac のカーネルは読まない) も無い。

## 6. コードを読んで見つけた、実機で危ない所

| # | 所 | 起きる事 | 確かめた事 / 推測 | 手当て |
|---|---|---|---|---|
| 1 | P/`rage128_boot.c`、`userland/shell/cmd_sys.c` | 値を引き取りの前に見て止まる道が無くなった (A をやめた)。段の数字が違っても、分かるのは LOG の `step=N` で、その時はもう始まっている | 確かめた | 再起動の前に `cat` で数字を見る (型の 2) |
| 2 | P/`rage128_boot.c`、P/`link_log.c` | 300 ms で値の行 (約 40 行) を送り切れないと、止まった時に値と `step=` が欠ける | 確かめた: 1 回 256 byte を開く・書く・返事の往復で送る。推測: 足りるか | 起動 1 の時刻を見る |
| 3 | R/`r128_send_ring.c` | 再起動の前に止める口は、輪が立った時だけ登録。段 4 で `ring none` の時は、割り込みの許しを立てたままリセットへ行く | 確かめた。推測: 機械ごとのリセットなら無害 | 直さない |
| 4 | R/`r128_irq.c` | 割り込みの許しは bit 0 だけ替える。OF がほかの bit を立てていたら、線が下がらず止まり得る | 推測。起動 1 の `0040=` で分かる | 0 でなければ段 4 へ上げない |
| 5 | R/`r128_mode.c`、R/`r128_clock.c` | 元の行へ戻す時、0050 を bit 16 以外作り直す。OF が立てていた bit は消える | 確かめた。推測: 複合同期などが立っていれば、戻った後の絵が変わる | 起動 1 の `0050=` を見る |
| 6 | R/`r128_2d.c`、R/`r128_pkt.c` | 文字の 1 行ごとに描画の空きを最大 100 ms 待つ。詰まると 1 行ごとにリセットを繰り返し、極端に遅くなる (止まってはいない) | 確かめた | rshell で `reboot` |
| 7 | R/`r128_send_ring.c`、P/`rage128_boot.c` | 輪と GART の表に物理の番地をそのまま書く。バスの番地が違う機体では、輪は始動の確かめで落ちて `ring none` になる見込みだが、**3D の頂点の面 (GART) は確かめが無い** | 推測。段 3 で初めて通る | 段 3 の G1・G2 で絵が崩れたら段 2 に下げる |
| 8 | R/`r128_3d.c` の `r128_3d_emit`、R/`r128_scale.c` の `r128_engine_use` | 3D の後に 2D へ戻す時、3D の色の mask (1d44)・1748・書き込みの mask を戻す。送りが途中で失敗すると 3D のままで返り、後の文字・GUI の色が欠け得る | 確かめた: 戻しは最後の 1 回。推測: 失敗した時の見え方 | G4 で見る。欠けたら `reboot` |
| 9 | R/`r128_3d.c` の `clear`・`state`、R/`r128_3d_state.c` | 深さの面の幅 (8 画素の単位)・番地、切り抜きの座標 (y と x の並び)、表裏と比べ方の表は、資料から起こした値で、動かした事が無い | 推測。QEMU の ati-vga は CCE を持たないので実機が初めて | G1 の読み戻しと G3 の見る順で分ける。模様と 16 bit の面のバイトの並び (PowerPC は逆。頂点は lib が並べ替える) で色が入れ替わり得るのも G3 の「色」で見る |
| 10 | `userland/lib/g3d/g3d_list.c` の `g3d_e_open` | 面が VRAM に入らないと黙って CPU の道になる。全画面 (1920x1200) は 16 bit の色と深さで約 9.2 MB、空きは VRAM − 2.5 MB | 確かめた (式)。推測: 16 MB なら入る | `route=` を必ず控える |
| 11 | R/`r128_v1.c`、R/`rage128_body.c` | `init` の失敗は消灯のまま (OS は動く)。OF の出力が画面でない起動では引き取らない (値だけ)。NVRAM を替えた後の出力が画面かは、この日に初めて分かる | 確かめた (コード)。推測 (出力) | 0 章。`no clut` が出たら PM へ |

## 7. 準備・所要・先に聞く事

| 実機ノートへ渡す物 | 中身 |
|---|---|
| 像 | main 62deb4483 の PowerMac の製品像 (KAPI v123、ABI の世代 10)。`/boot/rage128.mod`・`/bin/gfxmodes.bin`・`gfxdiag.bin`・`g3ddemo.bin`・`/sys/lib/libos32g3d.shlib` が入っている事。形式の変わる版なので、HDD は網から起動して `losetup` → `cdinst` で入れ直す (中身は消える) |
| 先に通す事 (PM) | 同じ像・同じ命令の列を QEMU (ati-vga) で 1 回: `gfxmode rage128 1` → `cat` → `reboot` で LOG に `step=1` が出る事。CCE は動かない見込み |
| hostdrv (`/host`) | `hal_test.bin` (DEBUG の物なので HDD に無い)、`boot.log` を写す置き場 |
| agent | os32-g4-agent・os32-g4-bootp を起動の前から。LOG は seq 0 から、起動ごとにファイルを分け、受信の時刻を付ける。起動ごとに LOG・rshell の写し・写真を残し、PM へは `~/os32-tmp/run/rage-g4/<起動>/` |
| 起動 | 電源か `reboot` だけ (既定の起動先は HDD)。TFTP の台本と telnet は用意しない。os32-g4-bootp は戻し方 5 のためだけ |

- 所要: 止まらなければ再起動 5 回 (起動 1・2・3・4・終わり。起動 0 は今のまま)。約 1 時間 45 分 (見込み。起動 1 が 45 分、2 が 25 分、3・4 が 15 分ずつ、H は +10 分)。段を下げた上げ直し・G2 を小さくする起動・電源の入れ直しは別。
- ユーザーに先に聞く事:
  1. HDD を新しい像で入れ直してよいか、いつするか (中身は消える)。
  2. G4 の前に居られる時間 (約 1 時間 45 分)。足りなければ、段 3・4 を別の日に回してよいか (段 2 までで B〜E と G は見られる)。カードの 3D の窓は 960x600x32 で始め、出なければ 640x400x32 に下げる、でよいか。
