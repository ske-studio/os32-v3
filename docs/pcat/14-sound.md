# PC/AT の音

> 状態: **現行 (2026-12-25)** — PC/AT の PCM の装置 (AC'97、Sound Blaster 16、ES1370) の事実と、OS32 の snd2 の口への載せ方を持つ。未確認は [未] で示す。

## 要点

- PC/AT には標準の音の装置が無い。PC-98 の CS4231・86 音源、PowerMac の AWACS のどれとも違うので、PCM の後端 (`SndBackend`) を装置ごとに 1 本書く。snd2 から上は共有で使う。
- FM 音源は無い。曲はソフト OPNA (`opna.mod`) が PCM に描く今の道を使う。組み方の条件を広げるほか、PCM の後端が **22050 Hz・S16LE・ステレオ**を受ける事が要る。
- QEMU で最初に作る候補は Intel の AC'97 (`-device AC97`)。PCI で、DMA が 32 bit、割り込みの原因が読める。ISA の SB16 は 8237 の口も要る。
- 実機の VT8235 はコーデックの側が同じで、制御器 (DMA とコーデックへの道) が Intel と違う。コーデックの部分だけを共有し、制御器は 2 本に分ける。
- HD Audio は範囲外 (後述)。

## 3 機種の違い

|項目|PC-98|PowerMac|PC/AT|
|---|---|---|---|
|PCM の後端|`pcm.mod` (CS4231)、`pcm86.mod` (86 音源)|`awacs.mod`|AC'97 (Intel)、AC'97 (VIA)、SB16、ES1370|
|DMA|8237 (奇数ポート、`sys/dev/dma/dma8237.c`)、86 は FIFO|DBDMA|PCI の装置が自分で読む。SB16 だけ 8237|
|進みの見方|割り込みと位置|`tick_pcm_set` からのポーリング|割り込みと位置。番号の無い時は tick|
|形|装置ごと|44100・22050 Hz、S16、ステレオ|AC'97 の線の上は 48000 Hz が確実で、ほかは VRA か作り直しが要る。`SndCaps` には 22050 Hz を必ず出す|
|FM|OPN 系の実物 (`fm.mod`) かソフト OPNA|無し|無し。ソフト OPNA|
|ブザー|`platform_buzzer_on`・`off` (`sys/platform/pc98/system.c`)|`sys/platform/powermac/snd_boot.c` (PCM の矩形波)|8254 のカウンタ 2 と 61h。[13-power-reset](13-power-reset.md) が持つ|

## ハードウェアの事実

### AC'97 のコーデック (両方の制御器で共通)

出典は AC'97 2.3 [1]、番号の照合は FreeBSD の `ac97.h` [2]。レジスタは 16 bit。

|番地|物|使い方|
|---|---|---|
|00h|リセット|何か書くと既定へ戻る|
|02h|主の音量|左 bit12:8、右 bit4:0。1 段 1.5 dB の減衰、bit15 = 消音。既定は消音|
|18h|PCM の音量|左 bit12:8、右 bit4:0。08h が 0 dB、bit15 = 消音。既定は消音|
|26h|電源と準備|bit0 ADC、1 DAC、2 アナログ、3 基準の電圧。1 で準備ができた印|
|28h|拡張の一覧|bit0 = VRA (可変の周波数) が在る|
|2Ah|拡張の制御|bit0 = VRA を使う|
|2Ch|前の DAC の周波数|VRA の時に Hz の値を書き、読み戻した値が本当の値|
|7Ch・7Eh|メーカーの番号|採取に使う|

手順 [1]:

1. 制御器の側で AC-link のリセットを解き、コーデックの準備の印を待つ。
2. 26h の下位 4 bit が全部 1 になるまで待つ。**どのレジスタへの書き込みも、これより後**。
3. 既定へ戻すなら 00h に書き、もう一度 26h を待つ。
4. 02h と 18h の消音を解く。
5. 28h の bit0 が在れば、2Ah の bit0 を立ててから 2Ch に Hz の値を書き、読み戻す。違う値が返れば、その周波数は出せない。VRA が 0 の間は 2Ch は 48000 に固定される。

周波数の約束: snd2 に周波数を変える仕組みは無く、`snd2_validate_open` は `SndCaps` の形との一致だけを見る。ソフト OPNA は 22050 Hz・16 bit・2ch・S16LE が無いと開けない (`soft_opna.c` の `soft_output`)。
VRA が 22050 Hz を受けないコーデックでは、後端の中で作り直すか、VIA なら DXS の回路を使う。48000 Hz だけ、または 44100 Hz だけの後端にはしない。

### Intel の制御器 (82801AA、8086:2415。QEMU の `AC97`)

QEMU の文書は「Intel 82801AA AC97 互換」とする [3]。QEMU 10.2.1 の `info pci` でも 8086:2415 [11]。

BAR0 (NAMBAR、I/O) はコーデックのレジスタがそのまま見える窓。BAR1 (NABMBAR、I/O) が DMA の側 [4]。

|NABMBAR の番地|幅|名前|事実|
|---|---|---|---|
|10h|32|PO_BDBAR|記述子の表の物理番地 (8 バイト境界)|
|14h|8|PO_CIV|今の項目 (0〜31)、読み出しだけ|
|15h|8|PO_LVI|最後の有効な項目|
|16h|16|PO_SR|bit0 停止、1 最後に達した、2 最後の割り込み、3 項目の終わりの割り込み、4 FIFO のエラー。2〜4 は 1 を書いて消す|
|18h|16|PO_PICB|今の項目の残りの数。データシートは同じ欄で DWORD と標本の両方の語を使う [4]。記述子の長さと同じ 16 bit の標本 (左右を別に数える) と読むのが自然だが [未]。FreeBSD は PICB を読まず、CIV × 期間の長さで位置を出す [5]|
|1Bh|8|PO_CR|bit0 走行、1 リセット、2 最後の割り込み、3 FIFO の割り込み、4 項目の終わりの割り込み|
|2Ch|32|GLOB_CNT|bit1 = 1 でリセットを解く、bit2 = 起こす|
|30h|32|GLOB_STA|bit8 = 主のコーデックの準備|
|34h|8|ACC_SEMA|コーデックを読む前に読む鍵|

- 記述子は 32 項目、1 項目 8 バイト: 番地と、「標本の数 (下位 16 bit) + bit31 = 終わりに割り込む + bit30 = 尽きた時に 0 を送る (0 なら最後の標本を続ける)」。長さが 16 bit の標本の単位なのは FreeBSD の `ich_filldtbl`、bit30 の意味は NetBSD の `ICH_DMAF_BUP` [5]。
- 止める時は走行を落とし、停止の印を待ち、リセットの bit を立てて消えるのを待つ [5]。
- ICH4 以降は I/O の窓を有効にする手順が別に在る [5]。最初の的は 82801AA だけにする。

環は 1 枚の連続の面を期間ごとの項目に分け、32 項目に繰り返し並べる。LVI を CIV の 1 つ手前へ進め続ければ止まらない。位置は CIV と PICB から求め、読む間に CIV が動いたら読み直す。PICB の単位は、期間の頭で読んだ値を記述子の長さと比べて段の最初に決める。

### VIA の制御器 (VT8235、1106:3059、rev 50h)

出典はデータシート [6] と FreeBSD の `via8233.c` [7]。

- BAR0 が I/O 256 バイトで、コーデックの窓は無い。80h の 32 bit (bit22:16 = コーデックの番地、bit23 = 読む (0 は書く)、15:0 = 値、bit24 = 使用中、bit25 = 主のコーデックの値が有効) を使う。
  - 書く時: bit24 が消えるのを待ってから書く。**後で bit25 を待たない**。
  - 読む時: bit24 が消えるのを待つ → 読む印を付けて書く → bit24 が消えるのを待つ → bit25 が立つのを待つ → 下位 16 bit を読む。
  - 番地の欄をデータシートは「Index [7:1]」と書き、FreeBSD はバイトの番地 (02h など) をそのまま 16 bit 上げて入れる。**食い違う**ので、最初に 7Ch・7Eh を読んで確かめる [未]。
- 設定空間 40h の bit0 = 主のコーデックの準備、41h = AC-link の制御 (80h 有効、40h リセットを解く、20h 同期)。08h と 04h の呼び名は**食い違う**: データシートは 08h = コーデックの求めに応じて送る (可変の周波数)、04h = 3D の道の線 3・4、FreeBSD のヘッダは VRATE と SGD。FreeBSD は CCh を書いて準備を待つ。
- 出力の道は 2 種類。DXS (0xh・1xh・2xh・3xh) は 4 本の別々の流れで、本ごとに周波数を変える回路を持つ。多チャネル (40h) は 1 本で周波数の回路が無い。

|番地 (道の基点から)|物|
|---|---|
|+0|状態 (bit0 = 印の項目の終わり、1 = 最後、2 = 停止、7 = 動作中)|
|+1|制御 (80h 開始、40h 終了、20h 最後から先頭へ戻る、08h 一時停止、下位が割り込みの許可)|
|+2・+3|DXS の左右の音量 (0 = 0 dB、3Fh = 消音)|
|+4|記述子の表の番地。読むと今の位置|
|+8|DXS だけ: 止まる項目 (31:24) + 形 (bit21 = 16 bit、bit20 = ステレオ) + 周波数 (19:0)|
|+Ch|今の項目 (31:24) と残りのバイト (23:0)|

- DXS の周波数はデータシートの式 (2^20 ÷ 48000 × Hz) のままだと、48000 Hz で 100000h になり、ステレオの bit20 に入る。48000 Hz は FFFFFh (既定値) を書く。FreeBSD は `FFFFFh × (Hz ÷ 48) ÷ 1000` で求める。
- 多チャネルは +2・+3・+8 の意味が違う。+2 (42h) が形: bit7 = 16 bit、bit6:4 = チャネルの数。+8 (48h) が止まる項目 (31:24) と線の割り当て: 3:0 = 線 3、7:4 = 線 4 に送る標本の番号。S16 のステレオは 42h = A0h、48h = FF000021h。
- 記述子は 8 バイト: 番地と「bit31 = 表の終わり、bit30 = 印と割り込み、23:0 = **バイト**の数」。Intel は標本の数なので、式を共有しない。
- FreeBSD の注記では、DXS の周波数の回路が動く板は少ない [7]。多チャネルの道とコーデックの VRA を先に作り、22050 Hz を VRA が受けない板だけ DXS か後端での作り直しにする。
- データシートは設定空間の Bus Master の bit を 0 に固定と書くが、FreeBSD はこの bit を立てる手順を呼ぶ。立てても害は無い。
- 状態の「停止の位置」の bit は、データシートが 10h、FreeBSD のヘッダが 40h と**食い違う**。使わない。

### Sound Blaster 16 (ISA)

出典は Creative のプログラミングの手引き [8]。基点は 2x0h で、x = 2 なら 220h。QEMU の `sb16` の既定は 220h・IRQ 5・DMA 1 と 5 (10.2.1 の `-device sb16,help` [11])。

|番地|物|
|---|---|
|2x4h・2x5h|ミキサの番号・値|
|2x6h|リセット|
|2xAh|読み出し|
|2xCh|書き込み。読んで bit7 = 0 なら書ける|
|2xEh|読めるデータの印 (bit7)。読むと 8 bit の割り込みを消す|
|2xFh|読むと 16 bit の割り込みを消す|

1. リセット: 2x6h に 1 → 3 µs → 0 → 2xEh の bit7 を待ち、2xAh が AAh。約 100 µs で終わる。
2. 版: DSP の 4.xx が 16 bit の出力を持つ。QEMU の既定は 1029 = 405h で 4.05 [11]。
3. ミキサ 80h が IRQ (bit0 = 2、1 = 5、2 = 7、3 = 10)、81h が DMA (bit0・1・3 = 0・1・3、bit5・6・7 = 5・6・7)。82h が割り込みの原因 (bit0 = 8 bit、1 = 16 bit、2 = MPU-401)。手引きは 80h・81h をアプリが書かないよう求める。OS32 は読んで使う。
4. 再生: 8237 を自動の繰り返しで張る → 41h と周波数の上位・下位 → B6h (16 bit、自動) → 30h (S16、ステレオ) → 長さの下位・上位。長さは左右を合わせた 16 bit の標本の数 − 1 で、snd2 の期間 (フレーム) からは `2 × フレーム − 1`。
5. 止める: D9h で今の期間の終わりに自動が終わる。すぐ止める時はリセットを使う。

16 bit の DMA は番号 5〜7 で、番地と長さを語の単位で渡す。面は 64 KiB をまたげない ([HW2] と同じ)。PC/AT の 8237 のポートの表は [06-dma](06-dma.md) が持つ。

### ES1370 (1274:5000)

[ES1370_DESIGN](../decisions/sound/ES1370_DESIGN.md) が回路の事実を持つ: BAR0 の I/O 64 バイト、DAC2、AK4531 のミキサ。QEMU の文書に `ES1370` が載っている [3]。
QEMU の PowerMac で音を確かめるために作る (DECISIONS U212)。設計書は今の後端の口 (`sys/hal/sound/snd2_int.h` の `SND_HAL2_ABI`) に書き直す。

### 範囲外

- **HD Audio**: コーデックの部品の木を読んで出口までの道を組む必要があり、板ごとに違う。QEMU の pc でも KM400 でも AC'97 を選べるので作らない。
- Adlib (OPL2)・GUS: OPNA と互換が無く、ソフト OPNA で足りる。
- 録音: 今の `SND2_KIND_PCM_OUT` は出力だけ。

## OS32 で要る実装

|要る物|今ある口|使い回せる物|新しく書く物|
|---|---|---|---|
|PCM の後端|`sys/hal/sound/snd2_int.h` の `SndBackend`、`snd2_register`|流れ・混ぜ・音量・KAPI (`sys/hal/sound/`)|装置ごとの関数 (次の表)|
|AC'97 のコーデック|なし|—|読み書きの 2 関数を受ける共通の小さな部品。Intel と VIA で使う|
|Intel の制御器|`struct pci_driver`、DMA の池|`pcm_cs4231.c` の割り込みと位置の扱いを手本|部品 1 本|
|VIA の制御器|同上|コーデックの部品|部品 1 本|
|SB16|`dma_contract.h`、`dma8237_math.c`|64 KiB の検査と式|8237 の PC/AT の表、16 bit の番号、DSP|
|ソフト OPNA|`opna_module_contract.h` の `opna_module_need`、`soft_opna.c`|`opna.mod`、リズムの包み|`MOD_opna_ON` と `PC98_DEVICES` の条件の切り分け。既定の PCM の装置が 22050 Hz・S16LE・2ch を出す事。`platform_machcfg_seed` の `snd_flags` に `SND2_DEV_SOFT_CPU`。FM の設定が `none`・`hw` なら開かない|
|FM の実物の口|`fm_contract.h`|—|作らない。absent の提供者に落とす|
|起動の結び付け|`awacs.mod` の `snd_boot.c`|PowerMac の形|候補の装置を順に試す所|

`SndBackend` の関数と装置の対応:

|関数|Intel|VIA (多チャネル)|SB16|
|---|---|---|---|
|`caps`|22050 Hz を含む形、期間、環の長さ|同じ|同じ。41h で周波数を選べる|
|`hw_open`|環を取り 32 項目を張る。2Ch を読み戻す|表を張る。形と口の割り当て|リセット、版、8237|
|`hw_start`|BDBAR・LVI・割り込み・走行|表の番地、自動・開始|41h → B6h|
|`hw_pos`|CIV と PICB|+Ch の項目と残りのバイト|8237 の残り|
|IRQ の受け手 (口ではなく装置の中)|SR を読み、立った bit を書き戻す。自分の物だけ処理する|+0 を同じ形で|82h の bit1 を見て 2xFh を読む|
|`hw_stop`|走行を落とす、リセット|終了、停止を待つ|D9h かリセット|
|`hw_release`|停止を確かめ、環と表を返す。確かめられなければ隔離して負を返す|同じ|同じ。8237 のマスクも|
|`hw_volume`|コーデックの 18h|コーデックの 18h|ミキサ|

IRQ の受け手を除く 7 つは、どれが欠けても `snd2_register` が断る。`dsp_*` は NULL でよい。既定の装置は `default_priority` の大きい方、同じなら先に登録した方。
登録のほかに、割り込みの受け手か tick から `snd2_advance(dev)` を呼ぶ結び付けが要る (手本は `sys/dev/sound/cs4231/pcm_hw.c`・`sys/dev/sound/awacs/awacs_hw.c`)。呼ばないと最初の環だけで止まる。PCI の線は共有なので、装置の IRQ の受け手が、自分の要因でない時は「処理していない」と返す事が要る。
音の装置の行数の見積りは無い (2026-11-23 の見積りの範囲の外)。

## 確かめ方

|場所|確かめられる事|
|---|---|
|QEMU pc|`-audiodev wav` でファイルに落とし、周波数・左右・途切れをホストで比べる。`AC97`・`sb16`・`ES1370` の 3 種|
|実機だけ|VIA の制御器 (QEMU の pc に無い)、コーデックの違いと VRA、音量の向き、割り込みの共有|

引数の例は [15-machines](15-machines.md)。

## 未確認

1. QEMU の `AC97` の VRA の有無と、22050 Hz を受けるか。
2. KM400 の板に載るコーデックの種類 (VT1612A か、ほかの会社の物か)。
3. DXS の周波数の回路が的の板で動くか。
4. ソフト OPNA の計算の重さが的の CPU で足りるか。PC-98 と PowerMac の実績から余ると見込むが測っていない。
5. VIA の多チャネルの道の口の割り当て (48h) と、80h の番地の欄の入れ方を的の板で確かめる事。
6. Intel の PICB の単位。

## 出典

1. Intel Audio Codec '97 Component Specification、Rev 2.3 (2002-04)、§5 (レジスタ)。Intel の公開物 (写しは Wayback)。
2. FreeBSD `sys/dev/sound/pcm/ac97.h`・`ac97.c` (release/14.3.0)。
3. QEMU の文書 "i440fx PC" (master)。<https://www.qemu.org/docs/master/system/i386/pc.html>
4. Intel 82801AA/82801AB Datasheet、290655-003 (1999-06)、§12.1.10・§12.1.11・§12.2 (Table 12-3)。<https://web.archive.org/web/2006/http://www.intel.com/design/chipsets/datashts/29065503.pdf>
5. FreeBSD `sys/dev/sound/pci/ich.c`・`ich.h` (release/14.3.0)、NetBSD `sys/dev/pci/auich.c`・`sys/dev/pci/auichreg.h` (39e07532)。
6. VIA VT8235、Rev 1.22 (2002-10)、Dev17 Fn5 と I/O Base 0 Registers – Audio Scatter / Gather DMA。<https://bitsavers.org/components/viaTechnologies/VT8235_V-Link_Client_South_Bridge_200210.pdf>
7. FreeBSD `sys/dev/sound/pci/via8233.c`・`via8233.h` (release/14.3.0)。
8. Creative Labs, Sound Blaster Series Hardware Programming Guide、2 章・3 章。<https://pdos.csail.mit.edu/6.828/2018/readings/hardware/SoundBlaster.pdf>
9. NetBSD `sys/dev/isa/sbdsp.c`・`sbreg.h` (39e07532)。SB16 の手順の照合に使える BSD の実装。
10. VIA VT1612A、Rev 1.0 (2002-10)。<https://bitsavers.org/components/viaTechnologies/VT1612A_Stereo_AC97_Codec_with_SPDIF_200210.pdf>
11. QEMU 10.2.1 (Debian `qemu-system-ppc`) の `-device <型>,help` と、ゲストを動かさずに見た `info pci` (2026-12-25)。i386 版では見ていない。
