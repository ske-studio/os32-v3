# PC-9801-86 PCM FIFO の確定票

> 状態: **現行 (2026-12-21)** — 実測と挙動はすべて NP21/W rev108 の値 (pc98emu 依頼 391〜395、依頼 394 からは fmgen を直した版を含む)、実機は未確認。受入に使う NP21/W の版は「NP21/W の版」。

[確定設計 §2](../../../decisions/sound/SND_86PCM_DESIGN.md) による。コードの転記なし。NP21/W と実機の差は分けて記録する。

## 出所

|記号|版・出所・許諾と参照範囲|
|---|---|
|N|[改訂版 PC-9800 シリーズ テクニカルデータブック ハードウェア編](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=263)（1993、アスキー、印刷 p.263「割り込み」）。26/K 等の互換表を参照。86 FIFO の仕様には使わない。 仕様参照のみ、転載許諾なしとして扱う。|
|F|[FreeBSD release/4.11.0 sys/i386/isa/sound/pcm86.c](https://github.com/freebsd/freebsd-src/blob/release/4.11.0/sys/i386/isa/sound/pcm86.c) blob 11cbdee02139f0c076377c1d3537edb926222bdf、1–27 NAGAO Tadaaki、BSD 2 条項。|
|O|[OpenBSD sys/arch/luna88k/cbus/nec86hw.c](https://github.com/openbsd/src/blob/master/sys/arch/luna88k/cbus/nec86hw.c) rev 1.11（2025-07-16）blob 073573b9bfd7945ed93a6b209474a30a720ae720、1–33 NetBSD/pc98 porting staff、BSD 3 条項。異機種のため FIFO 操作の裏付けに限定。|

## 観測点

|8 bit port|資料・手本で確認した値と採用列|観測点|実測|
|---|---|---|---|
|A460|F58,1852–53 読値の bit0 を立て拡張許可。共有は §3|bit1 切離し範囲、マスク時の読値は実機で確認。bit1 は変更しない|bit1 は実機確認待ち|
|A462,464,46E|今回使う手順にない。触らない|なし|—|
|A466|F441–463 set_volume は AFh−音量(0..15) で DAC、20h/60h は録音。開始ごとに A0h（最大）を一度書き、停止時に戻さずデジタル利得を使う|初期 DAC 可聴性、R bit7 full・6 empty 候補、bit0 LR 半周期と停止時の挙動|初期 DAC は無音。満 bit7、空 bit6|
|A468|F496–515 fifo_stop/reset、468–492 fifo_start。停止・IRQ 禁止で rate→rate OR 08h→rate。bit7 run、6 録音は常に 0、5 IRQ 許可、4 要求、2..0 rate|F138,146 の公称 code 0/2=44100/22050 Hz の実測値、起動から初回消費、reset 後の空|code 0 は 44.19〜44.20 kHz、2 は 22.07 kHz|
|A46A 形式|A468 bit5=0。F472–474 は (読値 AND 88h) OR 32h で 16 bit LR、8 bit は 72h。r1 の 30h を撤回|下位 bit と左右を既知波形で確認|32h と 30h は同じ波形。32h を採用|
|A46A 閾値|F480–491 で A468 に rate、同 OR 10h、同 OR 30h の順、次に A46A に B/128−1。O841–846 も単位数−1。採用列は reset の末尾が rate なので rate を書き直さず、OR 10h → OR 30h → 閾値|値×128 説と比較。07h で残り 1024 B、7Fh で 16384 B の仮説、等号・下降通過・再発条件|(値+1)×128 B。残量が閾値を下回る時に要求|
|A46C|F59,771–790、O986–1016。32 KiB、符号付 L上 L下 R上 R下。34 12 DC FE → 12 34 FE DC|停止中の先入れ、満空の境界と録音で順序を確認|32768 B で満。L 上・L 下・R 上・R 下|
|A468 開始・ack|先入れ後 rate OR B0h。F2172,2187–90 は要求確認、補充後 bit4 を 0→1、他ビット維持|閾値上下で ack、再読、次回 IRQ、空からの再開を測る|空で IRQ 許可すると先入れでも要求が残る。bit4 を 0→1 で ack。空のままなら再発|
|OPNA 0Eh|N と F1876–1894。上位 00/01/10/11 は IRQ3/13/10/12|FM と FIFO の発生線を別々に観測|FM timer B と FIFO はともに IRQ12（slave IRR bit4）|

開始の列 (OS32 が出す順、[sys/dev/sound/pcm86/pcm86_io.c](../../../../sys/dev/sound/pcm86/pcm86_io.c) の pcm86_prepare・pcm86_run): 停止・IRQ 禁止のまま reset → A0h → 32h → |10h → |30h → 06h、先入れ 2 回、開始と IRQ 許可、直後に 1 回 ack。

|順|port|書く値|
|---|---|---|
|1 reset|A468|rate → rate OR 08h → rate|
|2 DAC|A466|A0h|
|3 形式|A46A|(読値 AND 88h) OR 32h|
|4 閾値の選択|A468|rate OR 10h → rate OR 30h|
|5 閾値|A46A|06h (896 B、224 frame)|
|6 先入れ|A46C|256 frame を 2 回 (2048 B)|
|7 開始と IRQ 許可|A468|rate OR B0h|
|8 ack|A468|rate OR A0h → rate OR B0h (1 回)|

空での再発時間は根拠にしない。等号、再発時の PIC への再配送、7Fh の上側の境目、補充と ack の順の 4 点は保留。IRQ が遅れて空になっても、1 回の補充 (256 frame、1024 B) で閾値を超えてから一度 ack し、次の下降通過で IRQ が来る。

### NP21/W の挙動 (設計と模型の期待の出所)

[確定設計 §2](../../../decisions/sound/SND_86PCM_DESIGN.md) が頼る 5 つ。どれも通常の操作で起きた。pc98emu の原記録 (依頼ごとの置き場) はこの機械に無く、下は PM が受け取った報告の要約。NP21/W の時間 (2 の 8.14〜16.28 ms など) は模型に写さない。

|#|挙動|観測|OS32 の扱い|模型の場面と変異|
|---|---|---|---|---|
|1|要求は残りが閾値を下へ通った時に立つ。ack は bit4 を 0 → 1。空のまま IRQ 許可を書くと要求が立ち、先入れでは消えない|依頼 391|開始と IRQ 許可の直後に 1 回 ack し、最初の IRQ を閾値の通過から待つ|pcm86_fifo の「start ack」|
|2|A468 bit4 の隠れ窓: 最後の A46C の書き込みから 8.14〜16.28 ms の間、bit4 は読んでも 0 (NP21/W の pcm86gen_intrq)。22050 Hz の補充の間隔 11.6 ms がこの中に入る|依頼 393 の途中報告 4 (22050 Hz の流れが開始の直後に止まった。44100 Hz は完走)。直した候補で完走|FM のタイマの旗が無い IRQ12 は FIFO の要求として、A468 を読まずに補充して ack する。旗がある時は bit4 を見る|pcm86_fifo の「hidden FIFO request」(bit4 = 0 でも旗なしは補充と ack)・「timer only」(旗ありで bit4 = 0 は補充しない)、変異 ignore_no_timer|
|3|IRQ 禁止 (bit5 = 0) にしても run が残っていれば、先に予約された最後の割込みが 1 回届く (NP21/W の pcm86_cb)。その時の bit4 は 0|依頼 393 の中間 (04・14 で曲の開始・停止のたびに unclaimed IRQ12 と irq_unexpected が 1 増えた)。依頼 395 で増えない事を確認|止めてから空を待つ間 (draining) の旗なしの IRQ12 は受けるだけで、補充も位置も触らない|pcm86_fifo の「tail FIFO IRQ」、変異 ignore_tail_irq|
|4|FM の 29h で IRQ を禁じても (29h = 80h) timer B の満了で IRQ12 が出る。出る・出ないを決めるのは 27h の旗の許可 (bit3)。FIFO の要求が残っている間は、タイマの旗を消しても slave IRR bit4 が落ちない|依頼 392|IRQ12 の入口で先に FM の旗を保存旗へ回収して線を下げ、補充の後にもう 1 回回収する|irq12_delivery の旗あり・旗なしの補充と FM だけの IRQ|
|5|構成 14・64 は fmgen (USEFMGEN) の道を通る。fmgen の adpcmreadbuf が初期化されず、ADPCM の最初の読み出しの 3 回目に上位の残りが混ざる|依頼 393 (ADPCM の RAM の検出が冷起動 20 回で 15 回)。依頼 394 (直しの無い exe は 14・64 で 14/20・16/20、直した exe は 20/20)|OS32 は変えない (検出の待ち延長・再試行をしない)。NP21/W のフォークを直した (下の「NP21/W の版」)|なし (RAM の 9 点の書き読みは fm_probe の模型)|

## 86 の ADPCM 補完

0188h の OPNA で安定した A460h の上位が 4 の場合に限る。実 RAM があればそのまま使う。PCM 登録後に一度だけ FM の能力を更新し、実 RAM がなくても 22050 Hz・S16LE・ステレオの出口があれば ADPCM と 262144 バイトを公開する。73 は対象外。

補完時は FM の open で状態と RAM を確保し、bank 1 の 00h〜10h だけを Rust に渡す。00h の bit7 を立てた最初の書込みで 86 PCM、未登録なら CS4231 を取得する。使用中は BUSY、確保失敗は NOSPC を返し、再試行できる。00h=21h では取得しない。最初の列を適用してから 256 frame、先読み 1 区間で開始し、補充時に次の区間を合成する。STOP・自然終了後も無音を送り、reset・close・所有者の回収で quiet が ABORT して出口を返す。RAM は reset で保持し、close で解放する。

## NP21/W の記録方法

KDEBUG=1、86 単体、0188h、INT5。各試行は冷起動し、版・ini・像・台本の設定値・ログ・左右別の録音を組にする。A460 は bit0 だけ立て、終了時に戻す。途中停止時は冷起動する。

- [p86rate](../../../../userland/diag/hw/p86rate.hwb) は停止中に先入れする。満解除と空の poll 経過の和を投入量別に比較する。初回読出しですでに満解除なら消費開始の時刻は未確定。
- [p86wave](../../../../userland/diag/hw/p86wave.hwb) は 32h と 30h を比較し、初期 DAC のまま左右・振幅・周期を録音する。
- [p86fm](../../../../userland/diag/hw/p86fm.hwb) と [p86irq](../../../../userland/diag/hw/p86irq.hwb) は OPNA 0Eh 上位 11、IRQ12 マスク済み、slave IRR bit4 が初期 0 の時だけ発生源を動かす。FM の B 満了と FIFO の下降通過で別々に IRR を読む。PIC の設定は変えない。
- FIFO の停止後に満まで足した量から残量を求める。停止で内容が消える場合やログ出力中の消費が判定幅を超える場合は保留する。要求 bit の再発と PIC への再配送を区別する。

## NP21/W の版

- 観測は NP21/W rev108 (依頼 391・393 の記録)。構成 14・64 は USEFMGEN=true。
- fmgen の直し: フォーク ske-studio/np21w の枝 wt/fmgen-readbuf の f4f6c40 (OPNABase::Reset で adpcmreadbuf を 0 にする)。上の表の 5 はこの直しが入った版でだけ起きない。
- pc98emu の標準の exe は 2026-12-21 に直しの入った物へ差し替えた (sha256 の先頭 ab73e6f5、旧い exe は np21x64w-rev108b1.exe の名前で残す)。
- フォークの本線 (aidebug-key-edge) には 2026-12-21 の時点で f4f6c40 が入っていない (枝 wt/fmgen-readbuf だけ)。本線へ入れるのは PM の別の作業。
- 受入 ([確定設計 §12](../../../decisions/sound/SND_86PCM_DESIGN.md)) は直しの入った版で回し、版を記録に残す。直しの無い版では 14・64 の ADPCM の RAM の検出が冷起動ごとに揺れる。
