# G4 で Rage 128 のドライバを初めて動かす日の手順

> 上位: [TASK_PPC_REALHW](TASK_PPC_REALHW.md)、設計は [RAGE128_DRV_DESIGN](../../decisions/ppc/RAGE128_DRV_DESIGN.md)

> 状態: **計画 (2026-12-28)** — コードを読んで書いた案。実機ではまだ始めていない。始めるのはユーザーの合図の後。

> 完了の基準: B・C・D1・E1・F の見え方がそろい、最後の起動が今までの画面 (OF-fb) に戻る

> 読んだ木: main 1a247e3e9。その後の版 (c13d6aff3 以降) は 3D と動画の重ね合わせを持つので、使う像で G の見え方が変わる (§5)。機体: PowerMac3,3、Rage 128 Pro (1002:5046)、1920x1200、モニターは EIZO EV2455 (アナログ)。HDD は `hd1` (OF では `ultra1`)。
> 略号: R/ = `sys/dev/video/rage128/`、P/ = `sys/platform/powermac/`。**ノ** = 実機ノートのセッション (LAN の rshell・LOG・カメラ)、**ユ** = ユーザー (G4 の鍵盤・画面・電源)。
> 組んでも動かしてもいない。「確かめた」はコードを読んだ事、実機の値は全部見込み。

## 0. 画面が映らなくなった時の戻し方 (上から順に試す)

| # | する事 | 誰 | なぜ戻るか (根拠) |
|---|---|---|---|
| 1 | **何もせず 15 秒待つ** (`gfxmode test`・`dpms`・`gamma` と Settings → Screen の試しの間) | — | 試しは鍵か 10 秒で閉じ、元の行へ戻す (`userland/system/gfxmodes.c`)。戻りは文字の画面の `init` が既定の行を書き直す (R/`r128_v1.c`) |
| 2 | LAN の rshell で `reboot` (画面は見ない。返事が無くても 1 回打つ) | ノ | 表示と rshell は別。`GFX=of_fb` は部品を読む**前**に書いて同期済み (P/`rage128_boot.c` の 1 回きりの書き戻し) なので、次の起動は必ず今までの画面。再起動は sync → 止める口 → リセット (`sys/kern/sys.c`) |
| 3 | rshell が 30 秒返らない → 電源ボタンを長押しで切り、入れ直す | ユ | OF がカードを組み直す (見込み)。設定は 2 と同じ理由で of_fb。TFTP の台本が走れば何も打たない。起動の時に fsck が走り得る |
| 4 | 台本が走らない → 電源を入れてすぐ `Command+Option+O+F` → `boot ultra1:2,\LOADER.ELF` | ユ | G4_PROCEDURE の「実機の結果」で 2 回通った道。NVRAM は書かない |
| 5 | HDD から上がらない → 網からの起動 (LOADER.ELF を TFTP) → `fsck hd1`、だめなら `losetup` → `cdinst` で入れ直し | ノ+ユ | 網の root は書けないので 1 回きりの書き戻しが必ず失敗し、Rage 128 は読まれない (P/`rage128_boot.c` の 1 回きりの書き戻し)。画面は of_fb |

- 画面が黒くても OS は動いている場合がある: `init` は失敗すると消灯したまま返る (R/`r128_v1.c`)。この時 LOG に `[rage128] init step=flush rc=…` か `step=mode`、続いて `FB off step=target`。→ 2。
- CPU が止まると、その後の行は残らない。LAN に必ず届くのは `[rage128] diag end rc=0` まで (その後 300 ms 送る、P/`rage128_boot.c`)。最後の行がこれなら、止まったのは引き取りの中。

## 1. 決まり

- **B で画面が出たら、C 以降は同じ起動のまま続ける。** 新しく増える物は 1 段に 1 つなので、止まった時は最後に打った命令で分かる。再起動するのは、止まった時・見え方が崩れた時・段 G の前だけ。
- **Rage 128 で上がるのは毎回 1 回きり**。再起動した後に続きをする時は、必ず `gfxmode rage128` を打ち直す。
- NVRAM は書かない。`setenv` を打たない。同じ所で 2 回止まったら、その日は終わり。止まったら先に画面全体を撮る (OF の絵が残る = 消灯の前、真っ黒 = 消灯〜点灯の間)。
- ユーザーは `Esc` を押さない (rshell を開いたままにする)。ユーザーがするのは、画面を見る事、E の段のマウス、戻し方の 3・4 だけ。
- `gfxmode test` は鍵を押さず 10 秒待つ (結果は `timeout`)。Enter を押すと保存の問いが出て、鍵盤の入力待ちで止まる (`userland/shell/cmd_sys.c`)。

## 2. Rage 128 で上げる時の型 (段 B と、止まった後の続き。全部ノ)

| 順 | 打つ・見る | 正しい結果 | 違った時 |
|---|---|---|---|
| 1 | `gfxmode rage128` | `GFX=rage128` を含む緑の 1 行 | 使い方が出る = 像が古い。止める |
| 2 | LOG の採取を新しいファイルで始めてから `reboot` | 台本で HDD から上がる | 戻し方 3 |
| 3 | LOG を見る | `[rage128] output_match=1` → 値の行 → `[rage128] edid … removed=0` → `[rage128] diag end rc=0` → `[rage128] takeover window=94000000 shadow=2304000` → `ring ok` か `cce pio ok` → 文字の画面にプロンプトが戻り、リモートから打った `ver` に返事が来る | 下の表 |
| 4 | カメラで画面全体を 1 枚 | 起動の絵の後、今までと同じ文字の画面 | 戻し方 |
| 5 | `cat /etc/system.cfg` | `GFX=of_fb` (1 回きりが効いた) | `rage128` のまま = 止めて PM へ |

| LOG の行 | 意味 | する事 |
|---|---|---|
| `[rage128] one-shot write failed, not loading` | root に書けない | カードに触っていない。HDD から起動したか確かめる |
| `[rage128] no clut -> of_fb`・`no usable OF mode -> of_fb`・`diag end rc=1` | OF の出力が画面でない (telnet から起動した) | 値だけ採れた。引き取りは台本を替えてから |
| `[rage128] no OF row -> of_fb`・`compare skipped: …` | 時計の値が式に合わない | of_fb で上がる。値を PM へ。先へ進まない |
| `[rage128] invalid BAR …`・`PCI unavailable …`・`vram=…`・`map failed`・`[gfx] module init rc=…` | 機種の側か部品の読み込みで断った | of_fb で上がる。その行を PM へ |
| `[rage128] ring none`・`cce pio none` | 輪・CCE が立たず下の送り方へ落ちた | 進んでよい。控える |
| `[rage128] vblank irq none`・`vblank irq no line`・`vblank irq=… register rc=…` | 割り込みは無効 (100 ms 来ない・線が無い・登録に失敗) | 進んでよい。F は読み取りの待ちになる |

## 3. 段の一覧 (止まらなければ再起動 5 回、約 1.5 時間)

| 段 | 起動 | 確かめる事 | 進む条件 |
|---|---|---|---|
| 0 | of_fb | 新しい像・LOG が seq 0 から届く・保存済みの行を消す | `ver` の Commit が 1a247e3 |
| A | telnet から | 値だけ (カードは読むだけ、画面は灰色) | 照合の 7 行が `ok`、`match=1` |
| B | Rage | 今の大きさ (1920x1200x8) のまま引き取る | 文字が読める、`ver` が Rage128 (e216a2a55 以降の像は `rage128`) |
| C | B の続き | 文字のカーソル・塗り・写し・スクロール | `hal_test done`、絵が合う |
| D1 | 続き | 大きさの切り替え、8 bit (低い方から) | 各行が出て 10 秒で戻る |
| D2 | 続き | 16・32 bit | 色の帯の順が合う |
| E1 | 続き | GUI (8 bit)、ポインタ | 操作でき、CUI に戻れる |
| E2 | 続き | GUI (1024x768x32)、Settings → Screen | 色と位置が合う |
| F | 続き | 割り込み・帰線 | 59〜61。割り込みの合否は LOG の行で見る (段 F) |
| G | Rage | 3D の見本 (960x600、1a247e3 は CPU が描く。c13d6aff3 以降はカードの見込み) | 1 行が出る |
| 終 | of_fb | 元に戻った事 | `ver` が OF-fb (e216a2a55 以降の像は `of_fb`) |

## 4. 段ごとの表

**段 0 (of_fb のまま)**

| 誰 | 打つ命令 | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|
| ノ | `ver` | `Commit: 1a247e3`、`GFX:` に `OF-fb` と `1920x1200` (e216a2a55 以降の像は `of_fb`) | 像を入れ直す (7 章) |
| ノ | `ls /boot` | `rage128.mod` がある | 無ければ止める |
| ノ | `gfxmode set default` | `gfxmode: saved default`。**保存した行が残ると、B の最初の `init` で時計まで書く** (P/`console_text.c`) | `could not save` = 止める |
| ノ | `g3ddemo -t` | `g3ddemo: 100 … ms route=cpu` の 1 行 (G と比べる基準。重ければ ESC) | 控えて進む |

**段 A (値だけ)** — `gfxmode rage128` → `reboot` → **OF の telnet から** `boot ultra1:2,\LOADER.ELF`。OF の出力が画面でないと、部品は値を出した後に自分で降りる (R/`rage128_body.c`)。

| 控える行 (LOG の文のまま) | 見込み | 違った時 |
|---|---|---|
| `[rage128] command=%04x bar0=%08x bar2=%08x ref_kHz=%u` | bar0=94000000 bar2=90000000 ref_kHz=29500 | ref が 2950 等なら単位違い。止めて PM へ |
| `[rage128] 0008=%08x DIV_SEL=%u`、`PLL %02x=…` の 5 行、`%04x=%08x` の 17 行 | `00f8` = VRAM の量 (01000000 か 02000000)、`0040=00000000` | `0040` が 0 でない = 割り込みの危険 (6 章 5)。止める |
| `[rage128] 00b0=%08x bank=%u diff=%d first=%d` | diff=-1 (OF の色表が無い起動なので) | 控えるだけ |
| `[rage128] wraps=%u max=%u elapsed_us=%u v_cHz=%u` | v_cHz が 5989 前後、max が 1234 | 0 なら走査が止まっている。止める |
| `[rage128] rd=%u XCLK_10kHz=%u ht=%u vt=%u`、`pixel_kHz=%u h_Hz=%u v_cHz=%u match=%d` | rd=65、ht=2080、vt=1235、pixel_kHz が 153854 前後、match=1 | match=0 = 式の入力が違う。D へ進まない |
| `[rage128] %04x ok` が 7 行 (PLL・02e0・02e4・0200・0204・0208・020c) | 全部 `ok` | `want=… got=…` が 1 つでも出たら、B・C は進めるが **D は止める** (ほかの行の計算が合わない) |
| `0050=` の値 | 03000200 (カーソルの bit 16 は不問) | ほかの bit が立っていたら D を止める (6 章 6) |
| 最初の `[rage128]` の行から `diag end` までの、ノート側の受信の時刻の差 | 300 ms 以内 | 超えたら B の前に PM へ (6 章 3) |

**段 B (引き取り)** — 2 章の型。OF の出力が画面である起動で。

| 誰 | 打つ・する | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|
| ユ | 画面を見る | 起動の絵 → 文字。字の大きさ・桁は今までと同じ。ちらつき・縦の帯が無い | 黒・乱れ: 撮って戻し方 2 |
| ノ | `ver` | `GFX:` に `Rage128` と `1920x1200` (e216a2a55 以降の像は `rage128`) | `OF-fb` (同じく `of_fb`) = 引き取っていない。2 章の表 |
| ノ | `nosuchcmd` | エラーが赤い字 | 色が違う: 撮って進む (D2 の前に PM へ) |
| ノ | LOG の `ring ok`・`cce pio ok`・`ring none`・`cce pio none`・`vblank irq=… ok`・`vblank irq none`・`vblank irq no line`・`register rc` | どれが出たかを控える | どれも無く文字が出た = MMIO。進む |

**段 C (文字のカーソル・塗り・写し・スクロール)**

| 誰 | 打つ命令 | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|
| ノ | `help` | 画面が上へ送られ、行が欠けない。プロンプトのカーソルが出る | 極端に遅い (1 行 0.1 秒) = 描画が詰まっている (6 章 7)。`reboot` |
| ノ | `/host/hal_test.bin` | `backend rage128 screen 1920x1200 …`、`how fill=… copy=… expected=…` で 3 つが同じ、`pixels=1`、`overlap … pixels=1`、`hal_test done` | 3 行を控えて止める |
| ノ | `gfxdiag display`、`gfxdiag surface` | 最後が `gfxdiag display OK`・`gfxdiag surface OK` | `FAIL rc=…` を控える。文字が戻れば進む |
| ノ | `gfxdiag scroll` | `gfxdiag scroll driver=rage128 route=… rows=…` と `gfxdiag scroll OK` | 同上 |

**段 D1 (8 bit の大きさ)・D2 (深さ)** — 1 行ずつ、打って 10 秒待つ。毎回カメラ 1 枚とモニターの表示 (解像度・周波数) を控える。

| 段 | 打つ命令 (この順) | 正しい見え方 | 違った時 |
|---|---|---|---|
| D1 | `gfxmode monitor`、`gfxmode list` | `0* VGA …`。一覧に 1〜8 (8 bit)・9〜16・17〜24、`*` は 6 (1920x1200) | 行が少ない = 外された。LOG の `removed=` を見る |
| D1 | `gfxmode test 960x600` | 上半分に 8 色の帯 (赤 緑 青 黄 水 紫 白 黒)、下半分に灰色の段、四隅に白い枠、中央に `960x600 8`。モニターの表示は 1920x1200 のまま。10 秒後に文字へ戻り `gfxmode: 960x600 8bit 59.9Hz timeout, back to console (close 0)` | 戻らない: 戻し方 1 → 2。**ここで出なければ D を止める** |
| D1 | `gfxmode test 640x480` → `640x400` → `800x600` → `1024x768` → `1280x1024` → `1600x1200` | 同じ絵。640x400 は上下が黒。800x600 は絵が斜めに崩れない | 出ない行は控えて次へ。2 行続けて出なければ止める |
| D2 | `gfxmode test 16` → `gfxmode test 32` | 1920x1200 のまま、帯の色の順が同じ、灰色がなめらか | 赤と青が逆・縞: 撮って止める |
| D2 | `gfxmode test 1024x768 32` → `gfxmode test 1920x1200 32` | 同じ絵 (後者は窓の外の道) | 後者だけ出ない: 控えて進む |

**段 E1・E2 (GUI)**

| 段 | 誰 | する事 | 正しい見え方 | 違った時 |
|---|---|---|---|---|
| E1 | ノ→ユ | `os32gui`。ユがポインタを四隅へ、窓を左上・右下へ動かす、端末で `ls` | ポインタが欠けず残らない、窓の跡が残らない、字が崩れない | 撮る。操作できなければ戻し方 2 |
| E1 | ユ | Start → `CUI mode` → Yes | 文字の画面に戻り、ポインタが残らない | 黒: 戻し方 2 |
| E2 | ノ→ユ | `gfxmode set 1024x768 32` (`gfxmode: saved 1024x768-32bpp@60 …`) → `os32gui` → E1 と同じ操作 | 1024x768、色が合う | 撮って CUI へ |
| E2 | ユ→ノ | Settings → Screen で 960x600 を試す (保存しない) → CUI → `gfxmode set default` | 10 秒で戻る。`saved default` | 戻し方 1 |

**段 F (割り込み)・G (3D)**

| 段 | 打つ命令 | 正しい見え方・控える物 | 違った時 |
|---|---|---|---|
| F | `gfxmode vblank` を 3 回 | `gfxmode: N vblanks per second`、N が 59〜61。LOG の `[rage128] step=4` と `vblank irq=… ok` を控える。`none`・`no line`・`register rc` は割り込み無効 (帰線はレジスタを読む)、どの行も無ければ未判定。N だけでは割り込みの合格にしない (1a247e3 の像が出すのは `none` の行だけ) | `vblank is not available on this device`・N が外れる: 控える |
| G の前 | `gfxmode set 960x600` → 型の 1・2 | 文字の画面が 960x600 (2 倍の字) で上がる | 出ない: 戻し方 3、次は `gfxmode set default` |
| G | `g3ddemo -t` | 回る立方体、`g3ddemo: 100 … ms route=cpu` | c13d6aff3 以降の像は `route=fixed` の見込み (実機で未確認、台帳 R128-3D-RAW)。`cpu` なら控える。1a247e3 の像で `fixed` は想定外 |
| G | `gfxdiag 3d` → `gfxmode set default` → `reboot` | `gfxdiag 3d driver=rage128 route=cpu tex=…` (c13d6aff3 以降の像の道は上の行と同じ見込み)、`gfxdiag 3d OK`。立体の場面が入った像では、間に `gfxdiag 3d volume argb8888 NOSYS` と `gfxdiag 3d volume rgba16f NOSYS` も出る (FAIL ではない)。次の起動は of_fb の 1920x1200 | `FAIL` を控える |

## 5. 手順に入れない物と、版の違い

- Rage 128 のカードの 3D: 1a247e3 の像ではスタブで、CPU の道だけ。c13d6aff3 以降は実装済み (R/`r128_3d.c`)、実機で未確認。深度つきの 3D は断られる疑いがある (台帳 R128-3D-RAW)。
- GeForce の 3D は PowerMac の配布像では試せない (U187: `MOD_geforce_SHIP := pc98`、`sys/conf/modules.mk`。PowerMac の表は rage128・geforce・of_fb の 3 行、P/`display_provider.c`)。
- 動画の重ね合わせ (1a247e3 の像ではスタブ。c13d6aff3 以降は実装済み R/`r128_overlay.c`、実機で未確認。この手順では見ない)。
- 2 つ目の画面 (`heads` = 1)、`gfxmode diag` (PowerMac のカーネルは読まない)。値だけを出して引き取らない設定、送り方 (輪・CCE・MMIO) や割り込みを段ごとに止める設定も無い。

## 6. コードを読んで見つけた、実機で危ない所

| # | 所 | 起きる事 | 確かめた事 / 推測 | 実機の前に直すか |
|---|---|---|---|---|
| 1 | R/`r128_mode.c`、R/`r128_pkt.c` | **最初の引き取り (B) で、輪 (バスの主・DMA)・microcode・描画部のリセット・割り込みまで一度に始まる。**「値 → 引き取り → 描画 → 割り込み」の順に分けられない | 確かめた: 点灯のたびに輪 → CCE → MMIO の順で試し、続けて割り込みを始める。分ける設定は無い | **直す** (起動の設定で上限を決める口。無いと B で止まった時に原因が 4 つから絞れない) |
| 2 | R/`r128_irq.c`、P/`rage128_boot.c` | 割り込みの成否は LOG の行で分かる: `step=4` の `vblank irq=… ok` が成功、`none`・`no line`・`register rc` は無効、無記録は未判定 (1a247e3 の像が出すのは `none` だけ) | 確かめた | 直さない |
| 3 | P/`rage128_boot.c`、P/`link_log.c` | 300 ms で値の行 (約 40 行) を送り切れないと、B で止まった時に値が欠ける | 確かめた: 1 回 256 byte を開く・書く・返事の往復で送る。推測: 足りるか | A の時刻を見て決める |
| 4 | R/`r128_send_ring.c` | 再起動の前に止める口は、輪が立った時だけ登録。CCE・MMIO で割り込みだけ動いている時は、許しを立てたままリセットへ行く | 確かめた。推測: 機械ごとのリセットなら無害 | 軽い直し (任意) |
| 5 | R/`r128_irq.c` | 割り込みの許しは bit 0 だけ替える。OF がほかの bit を立てていたら、線が下がらず止まり得る | 推測。A の `0040=` で分かる | 直さない (A で 0 を見る) |
| 6 | R/`r128_mode.c`、R/`r128_clock.c` | 元の行へ戻す時、0050 を bit 16 以外作り直す。OF が立てていた bit は消える | 確かめた。推測: 複合同期などが立っていれば、戻った後の絵が変わる | 直さない (A の `0050=` を見る) |
| 7 | R/`r128_2d.c`、R/`r128_pkt.c` | 文字の 1 行ごとに描画の空きを最大 100 ms 待つ。詰まると 1 行ごとにリセットを繰り返し、極端に遅くなる (止まってはいない) | 確かめた | 直さない (rshell で `reboot`) |
| 8 | R/`r128_v1.c` | `init` が失敗すると消灯のまま。画面は黒、OS は動く | 確かめた | 直さない (0 章) |
| 9 | R/`r128_send_ring.c`、P/`rage128_boot.c` (GMAC は P/`gmac_dma.c` で換算) | 輪と GART の表に物理の番地をそのまま書く。バスの番地が違う機体では輪を読めない | 推測。始動の確かめ (R/`r128_send_ring.c`) で落ちて `ring none` → PIO になる見込み | 直さない |
| 10 | P/`rage128_boot.c`、R/`rage128_body.c` | OF の telnet から起動すると引き取らない (値だけ出る) | 確かめた。A はこれを使う | 直さない。台本を 2 本用意する |

## 7. 準備・所要・先に聞く事

| 実機ノートへ渡す物 | 中身 |
|---|---|
| 像 | main 1a247e3e9 の PowerMac の製品像 (KAPI v122、ABI の世代 9)。`/boot/rage128.mod`・`/bin/gfxmodes.bin`・`gfxdiag.bin`・`g3ddemo.bin`・`/sys/lib/libos32g3d.shlib` が入っている事。形式の変わる版なので、HDD は網から起動して `losetup` → `cdinst` で入れ直す (中身は消える) |
| 先に通す事 (PM) | 同じ像・同じ命令の列を QEMU (ati-vga) で 1 回。CCE は動かない見込み |
| hostdrv (`/host`) | `hal_test.bin` (DEBUG の物なので HDD に無い)、`boot.log` を写す置き場 |
| agent | os32-g4-agent・os32-g4-bootp を起動の前から。LOG は seq 0 から、起動ごとにファイルを分け、受信の時刻を付ける |
| TFTP の台本 | (a) OF の出力を画面に残して `boot ultra1:2,\LOADER.ELF` (B から後)、(b) telnet から同じ行 (A) |
| 記録の置き場 | 段ごとに LOG・rshell の写し・写真。PM へは `~/os32-tmp/run/rage-g4/<段>/` |

- 所要: 止まらなければ再起動 5 回 (段 0、A、B、G、終わり)。約 1.5 時間 (見込み)。止まった時の電源の入れ直しは別。
- ユーザーに先に聞く事:
  1. TFTP の台本で上げた時、OF の出力は画面か telnet か。電源を入れるだけで台本が走るか (B から後は画面、A は telnet が要る)。
  2. HDD を新しい像で入れ直してよいか、いつするか (中身は消える)。
  3. 6 章 1 (最初の引き取りで輪・CCE・割り込みが一度に始まる) を先に直すか、このまま行くか。
  4. G4 の前に居られる時間 (約 1.5 時間)。「同じ所で 2 回止まったら終わり」でよいか。
  5. 3D は 960x600 で時間を採る、でよいか (640x400 まで下げるか)。1a247e3 の像は CPU、c13d6aff3 以降はカードの道の見込み。
