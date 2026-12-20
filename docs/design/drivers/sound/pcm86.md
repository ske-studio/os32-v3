# PC-9801-86 PCM FIFO の確定票

> 状態: **現行 (2026-12-20)** — A0（pc98emu 依頼 391）の実測はすべて NP21/W rev108 の値、実機は未確認。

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
|A46A 閾値|F480–491 で A468 に rate、同 OR 10h、同 OR 30h の順、次に A46A に B/128−1。O841–846 も単位数−1|値×128 説と比較。07h で残り 1024 B、7Fh で 16384 B の仮説、等号・下降通過・再発条件|(値+1)×128 B。残量が閾値を下回る時に要求|
|A46C|F59,771–790、O986–1016。32 KiB、符号付 L上 L下 R上 R下。34 12 DC FE → 12 34 FE DC|停止中の先入れ、満空の境界と録音で順序を確認|32768 B で満。L 上・L 下・R 上・R 下|
|A468 開始・ack|先入れ後 rate OR B0h。F2172,2187–90 は要求確認、補充後 bit4 を 0→1、他ビット維持|閾値上下で ack、再読、次回 IRQ、空からの再開を測る|空で IRQ 許可すると先入れでも要求が残る。bit4 を 0→1 で ack。空のままなら再発|
|OPNA 0Eh|N と F1876–1894。上位 00/01/10/11 は IRQ3/13/10/12|FM と FIFO の発生線を別々に観測|FM timer B と FIFO はともに IRQ12（slave IRR bit4）|

開始は停止・IRQ 禁止 → rate → 先入れ → 開始と IRQ 許可 → 直後に一度 ack。空での再発時間は根拠にしない。等号、再発時の PIC への再配送、7Fh の上側の境目、補充と ack の順の 4 点は保留。閾値は 06h (896 B、224 frame)。IRQ が遅れて空になっても、1 回の補充 (256 frame、1024 B) で閾値を超えてから一度 ack し、次の下降通過で IRQ が来る。

## 86 の ADPCM 補完

0188h の OPNA で安定した A460h の上位が 4 の場合に限る。実 RAM があればそのまま使う。PCM 登録後に一度だけ FM の能力を更新し、実 RAM がなくても 22050 Hz・S16LE・ステレオの出口があれば ADPCM と 262144 バイトを公開する。73 は対象外。

補完時は FM の open で状態と RAM を確保し、bank 1 の 00h〜10h だけを Rust に渡す。00h の bit7 を立てた最初の書込みで 86 PCM、未登録なら CS4231 を取得する。使用中は BUSY、確保失敗は NOSPC を返し、再試行できる。00h=21h では取得しない。最初の列を適用してから 256 frame、先読み 1 区間で開始し、補充時に次の区間を合成する。STOP・自然終了後も無音を送り、reset・close・所有者の回収で quiet が ABORT して出口を返す。RAM は reset で保持し、close で解放する。

## NP21/W の記録方法

KDEBUG=1、86 単体、0188h、INT5。各試行は冷起動し、版・ini・像・台本の設定値・ログ・左右別の録音を組にする。A460 は bit0 だけ立て、終了時に戻す。途中停止時は冷起動する。

- [p86rate](../../../../userland/diag/hw/p86rate.hwb) は停止中に先入れする。満解除と空の poll 経過の和を投入量別に比較する。初回読出しですでに満解除なら消費開始の時刻は未確定。
- [p86wave](../../../../userland/diag/hw/p86wave.hwb) は 32h と 30h を比較し、初期 DAC のまま左右・振幅・周期を録音する。
- [p86fm](../../../../userland/diag/hw/p86fm.hwb) と [p86irq](../../../../userland/diag/hw/p86irq.hwb) は OPNA 0Eh 上位 11、IRQ12 マスク済み、slave IRR bit4 が初期 0 の時だけ発生源を動かす。FM の B 満了と FIFO の下降通過で別々に IRR を読む。PIC の設定は変えない。
- FIFO の停止後に満まで足した量から残量を求める。停止で内容が消える場合やログ出力中の消費が判定幅を超える場合は保留する。要求 bit の再発と PIC への再配送を区別する。
