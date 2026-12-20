# 86 PCM とドライバ内 ADPCM（b6f1c6e、2026-12-20）
> 出所: /home/hight/os32-tmp/run/snd-86pcm4/DESIGN.final.md（PM 確定稿、参照をリポジトリ内リンクと関数名に変更）
> 状態: **現行 (2026-12-20)** — 末尾の「確定」と PM の直しが本文に優先。PCM の取得は初回 START 時。A0 は観測待ち。

## r2→r3 の変更（REVIEW 順）
- P2 §4　hw_pos は投入終端 S。閾値 IRQ ごとに 256 frame を送り、drain 後は空を待つ。時計推定と区間固定を削除し A0 を縮小。
- P2 §5　前景の Rust 呼出しを一回ずつ IRQ から保護。
- P2 §4　音量 100 は素通し、他は事前計算した係数で乗算。
- P3 §1　caps は既存の再取得条件を調整し、通知を削除。
- P3 §5　EOS は合成時に公開。quiet の実機リセットは現行通り。
- P3 §6・7　mucom は無変更。B3 は受入のみ。
- P3 §1・6　86 単独時の PCM 予約と BUSY を制約・受入に明記。
- §7・8　V86 排他の確認は BUSY 一件。音量の釣合いは受入で判断。

## 1 対象と公開条件
ユーザー決定「86にソフトウェアでADPCMのつくりで。アプリ側からは73相当で見える形に」を優先。
73 相当とは FM・SSG・リズム・ADPCM が同一 dev にあること。機種 ID、名称、実機フラグを保つ。
実物の PC-9801-73（ID 2,3）は DSP μPD6380 方式。86 FIFO、YM2608 RAM 判定、今回のソフト補完の全てから除外し FM・SSG・リズムは現状維持。
[sys/dev/sound/fm/opn_probe.c](../../../sys/dev/sound/fm/opn_probe.c) の opn_probe_once の primary、安定 ID 4 を対象にする。FIFO はさらに A468≠FF と §3 の配線が必要。ID 5、別ベース、UNKNOWN を含めない。
[sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_caps と [sys/dev/sound/fm/fm_body.c](../../../sys/dev/sound/fm/fm_body.c) の attach の現行 caps に RAM 候補はない。[docs/decisions/sound/AV_HAL_DESIGN.md](../../../docs/decisions/sound/AV_HAL_DESIGN.md) の未検査扱いは次の範囲で更新。
- /home/hight/os32-tmp/run/opna-adpcm2/DESIGN.final.md 段 A（受入中）が起動時に 1bit DRAM の 9 点を調べる。破壊範囲・復元は同票に一元化。再探索しない。
- 同票段 B の attach で record.adpcm_256k をコピー。1 なら NP21/W 14 の転送・読戻し受入後に実 RAM を公開。実機正例は求めない。PCM を取得せず従来の実ポートを使う。
- 0 なら 22050 Hz S16LE stereo 対応の登録済み 86 PCM、無ければ CS4231 の順で補完。両方なければ ADPCM なし。実 RAM と補完の両方で ADPCM flag と 262144 bytes を同時に返す。判定記録自体は変えない。
- 起動時に pcm86 を登録した直後、実 FM の caps を一度作り直す。空き状況は能力に含めない。
- 補完用 PCM は最初の START で取得する。部品の参照は取らない。

## 2 手本と A0 の確定票
起点は [docs/decisions/sound/V86_SOFT86_DESIGN.md](../../../docs/decisions/sound/V86_SOFT86_DESIGN.md)。直接 URL の取得失敗後、NEC は Web の PDF、BSD は GitHub のファイル本文で照合。コード転記なし。
- N [改訂版 PC-9800 シリーズ テクニカルデータブック ハードウェア編](https://vtda.org/docs/computing/NEC/PC-9800TechnicalDataBookHARDWARE%2BOCR_1993.pdf#page=263)（1993、アスキー、印刷 p.263「割り込み」）。26/K 等の互換表を参照。86 FIFO の仕様には使わない。
- F [FreeBSD release/4.11.0 sys/i386/isa/sound/pcm86.c](https://github.com/freebsd/freebsd-src/blob/release/4.11.0/sys/i386/isa/sound/pcm86.c) blob 11cbdee02139f0c076377c1d3537edb926222bdf、1–27 NAGAO Tadaaki、BSD 2 条項。
- O [OpenBSD sys/arch/luna88k/cbus/nec86hw.c](https://github.com/openbsd/src/blob/master/sys/arch/luna88k/cbus/nec86hw.c) rev 1.11（2025-07-16）blob 073573b9bfd7945ed93a6b209474a30a720ae720、1–33 NetBSD/pc98 porting staff、BSD 3 条項。異機種のため FIFO 操作の裏付けに限定。

|8 bit port|資料・手本で確認した値と採用列|A0 で観測する点|
|---|---|---|
|A460|F58,1852–53 読値の bit0 を立て拡張許可。共有は §3|bit1 切離し範囲、マスク時の読値は実機で確認。bit1 は変更しない|
|A462,464,46E|今回使う手順にない。触らない|なし|
|A466|F441–463 set_volume は AFh−音量(0..15) で DAC、20h/60h は録音。共有設定を変えずデジタル利得を使う|初期 DAC 可聴性、R bit7 full・6 empty 候補、bit0 LR 半周期と停止時の挙動|
|A468|F496–515 fifo_stop/reset、468–492 fifo_start。停止・IRQ 禁止で rate→rate OR 08h→rate。bit7 run、6 録音は常に 0、5 IRQ 許可、4 要求、2..0 rate|F138,146 の公称 code 0/2=44100/22050 Hz の実測値、起動から初回消費、reset 後の空|
|A46A 形式|A468 bit5=0。F472–474 は (読値 AND 88h) OR 32h で 16 bit LR、8 bit は 72h。r1 の 30h を撤回|下位 bit と左右を既知波形で確認|
|A46A 閾値|F480–491 で A468 に rate、同 OR 10h、同 OR 30h の順、次に A46A に B/128−1。O841–846 も単位数−1|値×128 説と比較。07h で残り 1024 B、7Fh で 16384 B の仮説、等号・下降通過・再発条件|
|A46C|F59,771–790、O986–1016。32 KiB、符号付 L上 L下 R上 R下。34 12 DC FE → 12 34 FE DC|停止中の先入れ、満空の境界と録音で順序を確認|
|A468 開始・ack|先入れ後 rate OR B0h。F2172,2187–90 は要求確認、補充後 bit4 を 0→1、他ビット維持|閾値上下で ack、再読、次回 IRQ、空からの再開を測る|
|OPNA 0Eh|N と F1876–1894。上位 00/01/10/11 は IRQ3/13/10/12|FM と FIFO の発生線を別々に観測|

PM は NP21/W 黒箱で両 rate の実測値、既知投入量に対する閾値と ack・再発、空の表示、録音で確認した byte 順を保存。
[docs/design/drivers/sound/pcm86.md](../../../docs/design/drivers/sound/pcm86.md) に上表の対象別実測を追記。NP21/W 用は同機の観測を採用。実機との差は別記し、必要な値が確定するまで A1–A4 を発注しない。

## 3 登録、線、共有
- fm_module_load 成功直後、fifo_port と irq12 の確認時に pcm86.mod を DMA プールと CS の成否から独立して登録。名前 PC-9801-86、driver pcm86、PCM_OUT。CS の BIOS INT5 拒否と分離済み INT41/IRQ10、E4、DMA #1 は既存のまま（[sys/dev/sound/cs4231/pcm_module.c](../../../sys/dev/sound/cs4231/pcm_module.c) の pcm_boot_refusal・pcm_module_load）。
- 通常 PCM の DEFAULT は登録変更ごとに CS→86 の順で一台。v1 と全 soft が共用。明示 dev と既存 stream は固定。補完専用の 86 優先とは分ける。open 後の失敗で選び直さない。
- [sys/dev/sound/cs4231/pcm_module.c](../../../sys/dev/sound/cs4231/pcm_module.c) の pcm_tick・pcm_module_load の CS 診断は残す。共通の登録有無、使用中 dev を HAL で管理し [sys/platform/pc98/platform_osri.h](../../../sys/platform/pc98/platform_osri.h) の platform_osri_mount_busy の busy はどちらの使用でも真。[sys/platform/pc98/ver_backend.c](../../../sys/platform/pc98/ver_backend.c) の pc98_ver_collect は登録名と既定を表示。v1 の write/check/status/volume/close/reclaim は取得した stream へ。86 の補充は IRQ のみ。
- 常駐 FM 側に新設する共有口は FM、PCM の使用印と初回の A460 読値を持つ。最初の取得で拡張許可、後着は保存し直さない。FM→PCM、PCM→FM、各単独とも最後の解放だけ元の byte を復元。途中失敗は自分の印だけ外す。
- [sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_quiet・chip_close・chip_open の quiet/reset/close と legacy opn_init も共有口を通す。PCM 使用中に FM から A468 を書かない。PCM 側は FM を reset しない。
- index 保存→0Eh 読出し→復元を IF=0 で実施。両線 IRQ12 確認時のみ FIFO 公開。FM タイマ IRQ は PCM 単独時も禁止し、後着 FM の 29h マスクを維持。最初の取得前の設定を最後に戻す。
- [sys/platform/pc98/irq_policy.c](../../../sys/platform/pc98/irq_policy.c) の platform_irq_topology に native 使用中の一時公開を追加。[sys/platform/pc98/legacy/v86_call.c](../../../sys/platform/pc98/legacy/v86_call.c) の v86_sound_candidate が見る absent は不変。IF=0 で他所有なし確認→IMR 保存・mask→公開→動的登録→準備後 unmask。解放は停止後 mask→解除→公開終了→IMR 復元。
- [sys/arch/x86/kernel/isr_stub.asm](../../../sys/arch/x86/kernel/isr_stub.asm) の irq_stub_12 は変更しない。既存動的 index で配送、EOI は complete が slave→master 各一回。未所有時は元の反射。
- v86_boot_prepare と v86s_begin は native 使用中に BUSY。v86_call が pinned の間だけ guest の旗を立て、native 取得を BUSY にする。

## 4 86 backend と HAL
[sys/dev/sound/cs4231/pcm_hw.c](../../../sys/dev/sound/cs4231/pcm_hw.c) の hw_open と同じ SndBackend。公開 ABI と [sys/hal/sound/snd2_seg.c](../../../sys/hal/sound/snd2_seg.c) は変えない。

|口|契約（正常 0）|
|---|---|
|caps|S16LE 2ch 4 B/frame、両 rate、ring 4096、period 256..2048、volume_steps=100（上限、0 込み 101 値）|
|hw_open|[sys/hal/sound/snd2_caps.c](../../../sys/hal/sound/snd2_caps.c) の snd2_validate_open の検査後、通常ページ 16 KiB と共有口、線を取得。INVAL/BUSY/NOSPC、取得済みを逆順解放|
|hw_start|停止中に §2 の reset・形式・閾値を設定。S=0 から ring 先頭の 256 frame を 2 回先入れし、run と IRQ を開始し一度 ack|
|hw_pos|FIFO に押し込んだ終端から 256 frame 手前の (S − 256) mod 4096 を返す。補充も ack もしない|
|hw_ack|要求時だけ補充し ack。要求なしは IRQ_NONE|
|hw_stop(closing)|IRQ を禁止。最終停止は空待ちまで再生を続け、再同期は FIFO reset|
|hw_release(leak)|最終時のみ線、共有口、ring を解放。PIO に DMA 残留なし。未開始も同じ|
|hw_volume|左右独立、初期 100。open 時に各側の q=vol*65536/100 を計算し、音量変更時だけ更新。PIO では 100 は原値、他は符号付き 32 bit で (x*q)>>16。0 は無音。101 以上は HAL が INVAL、両側不変。v1 は percent をそのまま段に対応|

### 補充と停止
- S は無音を含む投入済み frame の次の位置。FIFO は最大 512 frame の DAC 遅れと扱う。閾値 T は残り 224 frame（896 B、06h）。空からでも 1 回の補充で T を超え、次の下降通過で IRQ が来る。
- A468 AND 30h が 30h 以外なら IRQ_NONE。要求時は ring の S から 256 frame を §2 の順で PIO し、S を 256 進めて ack。IRQ で snd2_advance を呼ぶ。
- 256 frame 刻みで period 境界をまたがず、4096 で折り返す。[sys/hal/sound/snd2_seg.c](../../../sys/hal/sound/snd2_seg.c) の inside_margin・refill・snd2_seg_observe が DMA と同様に位置の進みを精算し、既存の refill と underrun 計数を使う。played は [sys/hal/sound/snd2_pos.c](../../../sys/hal/sound/snd2_pos.c) の snapshot_locked の有効分のみ。
- period は 256/512/1024/2048、lead は 1..4096/period−1、0 指定は既定。v1 の 2048、全 soft の 256/7 も同じ。
- HAL の drain 完了後は補充を止め、再生を続けて A466 bit6（空）を待ってから停止。abort と reclaim も最終停止で空を待つ。待つのは前景のみ。

## 5 単一 OPNA の内部
### Rust の共用
[lib/os32_opna/src/adpcm.rs](../../../lib/os32_opna/src/adpcm.rs) の init・transfer・status_ex・write・mix_span の初期化、転送、状態、レジスタ、合成と [lib/os32_opna/src/tables.rs](../../../lib/os32_opna/src/tables.rs) の表を共用。C に移さない。
新設 adpcm_ffi.rs の内部 extern C 境界（下は C 宣言）。既存全 soft の計算順を維持し、PC98 の FM 部品にも ADPCM に必要な節だけリンク。ユーザー像へリンクしない。
~~~c
u32 opna_b_size(void);
void opna_b_init(void *state, u8 *ram);
void opna_b_reset(void *state);
void opna_b_write(void *state, u32 reg, u8 value);
u8 opna_b_read(void *state, u32 reg);
u8 opna_b_status(void *state, u8 timers);
void opna_b_render(void *state, short *lr, u32 frames);
~~~
- FM が open 時にページ整列のゼロ済み AudioState 領域（size は Rust が返す）、別のゼロ済み Ram 0x40000 B、出力用作業域を確保。内部 FIFO 65536 B も状態サイズに含める。RAM ポインタ設定後 init を一回。IRQ で確保しない。reset は転送・再生・フラグを戻し RAM を保持。close で解放。
- FM open の共有取得→状態確保→内部 PCM stream open→quiet、失敗は取得済みを逆順に戻す。quiet は補完側の出力停止と reset、実 FM の消音。[sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_quiet の実機リセットは現行通り。
- 前景からの opna_b_* 呼出しは write/read/status を含め一回ごとに irq_save()/irq_restore() で囲み、IRQ の render が reset や転送の途中に入らないようにする。
- [sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_write の全件検査後、原順で bank 1 の 00h..10h だけ 100h+reg として Rust へ。00h 開始・停止、01h pan/メモリ方式、02..05h 範囲、08h データ、09..0Ah ΔN、0Bh level、0Ch..0Dh limit、10h マスク・消去を既存通り処理。未使用番地も実機へ漏らさない。
- 他は即時に実機へ。bank 0 の SSG 保護、29h IRQ 制限を維持。2Dh..2Fh は [lib/os32_opna/src/lib.rs](../../../lib/os32_opna/src/lib.rs) の divider・opna_sync_write の prescaler 規則も反映。既存の 144/72/48 は timer 用。[lib/os32_opna/src/adpcm.rs](../../../lib/os32_opna/src/adpcm.rs) の write の ΔN 換算に二重に掛けない。
- [sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_read は what=2 の同範囲で 108h のみ read（先行読出しを含む）、残りは既存 opna_read と同じ 0。what=1 の bank 1 は物理 busy bit7 を残し、実タイマ下位 2 bit を status_ex へ渡して BRDY bit3、EOS bit2、再生 bit5 を合成。物理 ADPCM 状態は混ぜない。bank 0 は従来通り。
- 合成は常に 22050 Hz、ゼロ済み i32 LR に mix_span、既存順で飽和し S16LE 化。両出口とも 22050 を選ぶため換算比 1。44100 出力を使う場合の換算は 22050 の隣接 2 点間に符号付き和/2（ゼロ方向）を挿入し、境界で前値と半位相を保持。末尾は最終値保持で 2N frame。今回は 44100 合成経路を追加しない。

### 消費と終了
- 内部 stream は period 256、lead 1。最初の START まで走らせない。最初の書込列を適用後に先頭を生成し start。同一列内で START→STOP が完結すれば発音なし。以後は PCM advance の補充前に内部供給口を呼ぶ。前景のポーリング不要。HAL ロック内から公開 stream API に再入しない。
- CS は DMA の区間確定前、86 は次の PIO に必要な ring 補充時に供給。書込みは次の未生成 frame から効く。FM を遅らせない。発音差は初回と連続時に分け、合成先読み（現在分込み最大 512 frame）と §4 の FIFO 遅れを別に計上する。
- EOS は全 soft と同じく合成で発生した時点で見せる。転送時の BRDY・EOS とフラグ消去も Rust の状態をそのまま反映する。
- STOP または自然終了で合成を止め、確定分を drain して次の START を待つ。quiet、Esc に伴う close、owner 終了は即時 abort。補充口を外し stream→状態と RAM→FM 共有口の順に解放。内部 stream は chip が所有し、二重 reclaim しない。

## 6 アプリと設定
[sys/kern/machcfg_root.c](../../../sys/kern/machcfg_root.c) の machcfg_load_root と [userland/cmds/mucom/play.c](../../../userland/cmds/mucom/play.c) の main の設定で選ぶ。CLI の追加なし。

|設定|選択|
|---|---|
|none|拒否|
|soft|CPU 許可、既定 PCM の 22050/S16LE/2ch、要求 caps を満たす全 soft のみ|
|hw|同一実 dev が全要求を満たせば採用。補完も同じ扱い。不可なら拒否|
|auto|既存の sampl1 優先例外を保ち、通常は全要求を満たす実 dev を先に試し、不可なら条件を満たす全 soft|

- [sys/dev/sound/soft_opna/soft_opna.c](../../../sys/dev/sound/soft_opna/soft_opna.c) の soft_opna_open の CPU・mode・形式検査は既定選択後に行う。rhythm が必要な時だけ素材を要求。素材は同梱しない。全 soft の制限を実 FM の補完に流用しない。
- mucom は変更しない。[userland/cmds/mucom/play.c](../../../userland/cmds/mucom/play.c) の sound_available・play_mub の選択と検査を保ち、補完の ADPCM caps で既存の hw 経路を使う。
- 86 しかない機械で補完付き FM を開くと PCM も予約するため、同時に効果音用 PCM を open すると BUSY。
- 実機選択は既存 sndl_chip_open の要求と返却 caps を使う。分担用の dev 指定なし。実 RAM と補完とも [userland/cmds/mucom/play.c](../../../userland/cmds/mucom/play.c) の upload_pcm の upload を一度行う。[userland/cmds/mucom/play.c](../../../userland/cmds/mucom/play.c) の send_tick・perform_hw の 7987200 Hz 基準、mode bit1 停止、Esc 待ちを維持。64 行送信で戻りが件数と異なれば [sys/hal/sound/snd2_chip.c](../../../sys/hal/sound/snd2_chip.c) の snd2_chip_write に従い失敗終了、接頭部を再送しない。
- PowerMac も同一コマンド、設定、能力不足の文言。機種名によるアプリ分岐は加えない。

## 7 実装段と完了の基準案
各段半日～1 日の目安。A0 後 A1→A2→A3→A4、B1 は独立、段 A・実 RAM 公開条件と A4・B1 が揃って B2→B3。新規ソースは作る段で登録。
既存検査に下表を追加。右欄は追加変異、各実装段 1～2 本。A0 と最終受入は観測のみ。

|段とファイル（概算行）|既存検査・模型で見る物|落とす変異|
|---|---|---|
|A0 kdebug と [docs/design/drivers/sound/pcm86.md](../../../docs/design/drivers/sound/pcm86.md)（新 120）|§2 の確定票と測定ログ|なし|
|A1 [sys/hal/sound/snd2_reg.c](../../../sys/hal/sound/snd2_reg.c)、[sys/hal/sound/snd2_v1.c](../../../sys/hal/sound/snd2_v1.c)、[sys/dev/sound/cs4231/pcm_module.c](../../../sys/dev/sound/cs4231/pcm_module.c)、[sys/dev/sound/soft_opna/soft_opna.c](../../../sys/dev/sound/soft_opna/soft_opna.c)、[sys/platform/pc98/ver_backend.c](../../../sys/platform/pc98/ver_backend.c)（計 100）|pcm_boot_order、cs4231_tick_ack、soft_opna_chip。逆順登録、DMA 無し、busy、既定と 22050 条件|既定反転|
|A2 [sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c)、共有口新設、[sys/platform/pc98/irq_policy.c](../../../sys/platform/pc98/irq_policy.c)、[sys/platform/pc98/legacy/v86_call.c](../../../sys/platform/pc98/legacy/v86_call.c)、[sys/platform/pc98/legacy/v86.c](../../../sys/platform/pc98/legacy/v86.c)（計 160）|fm_probe、irq12_delivery と同 regress。既存 stub、EOI、両 open/close 順、native 使用中の V86 開始が BUSY|使用中 FIFO 停止、absent 流用|
|A3 pcm86_io.c、pcm86_hw.c 新設、[sys/hal/sound/snd2_stream.c](../../../sys/hal/sound/snd2_stream.c)（計 260）|snd_gap の実 HAL と FIFO 模型。両 rate、左右 0/50/100/101、256 刻みの S と折返し、既存 underrun、末尾 1 の drain と空待ち、v1 と全 soft|S 更新漏れ、空待ち省略|
|A4 pcm86_module.c、pcm86_body.c 新設と起動表（計 130）|pcm_boot_order。CS 不可時も登録|DMA 必須化|
|B1 adpcm_ffi.rs 新設、[lib/os32_opna/src/lib.rs](../../../lib/os32_opna/src/lib.rs) とリンク規則（計 100）|opna_mix、opna_sample_clock、opna_kernel_link。既存 22050 バイト一致、転送・読戻し、分周変更|ΔN 倍化|
|B2 [sys/dev/sound/fm/fm_body.c](../../../sys/dev/sound/fm/fm_body.c)、[sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c)、補完用 fm_adpcm.c 新設、[sys/hal/sound/snd2_chip.c](../../../sys/hal/sound/snd2_chip.c)、[sys/hal/sound/snd2_stream.c](../../../sys/hal/sound/snd2_stream.c)（計 210）|fm_probe と A3 模型。両出口、RAM 優先、出口なし、73 除外、前景の IRQ 保護、BRDY、短音の合成時 EOS、回収|bank 1 全横取り、古い caps 保持|
|B3 受入のみ（変更 0）|既存 mucom の hw と auto で下記の演奏を確認|なし|

- 既存の固定値は PCM 一台、常時 CS 既定、IRQ12 常時予約、FM quiet 無条件停止を見直す。[tests/registry.toml](../../../tests/registry.toml) の keep_pcm86_running、118_fifo、irq10 等は意図を保ち置換元を追従。実装差分で fixture の文字列も再照合する。
- ビルドと置き場　build/sources/ownership.mk の device と共通ライブラリ、OWN_COMPILE_SET 等に登録。build/pcm-module.mk に倣い pcm86-module.mk 新設。PC98 の pcm.mod と同じ場所に pcm86.mod、CS の ID 7 は維持。FM 部品に Rust をリンク。KAPI 追加なし。
- 検査の関門　最後の変更後に変更入力の通常検査と変更検査の --mutate（見積 10–20 分）、src_owner/build_sources/include_layers/link_layers（20–40 分）、両機種 make all（PowerMac は ARCH=ppc PLATFORM=powermac、30–60 分）。週次専用は PM に列挙。
- pc98emu 受入　PM が同一媒体・素材・音量で基準と候補の ~/art/tools/snd_matrix.sh 24 行を保存し構成キーで比較。04/14/64/08 は冷起動して ID、IRQ、RAM 記録、公開 caps、既定、sampl1/2/3、Esc 後の再演奏を記録。番号だけで経路を判定しない。
- RAM 無し 86 は単一 OPNA＋86 出力、86 FIFO 不可で CS のみなら CS 補完、RAM 有りは実機、WSS 単体は条件付き全 soft。既存成功の退行ゼロ。未取得構成は未確認と明記。
- 86 単独・RAM 無しで FM 使用中に効果音用 PCM の open が BUSY、FM close 後は成功することを確認。
- 製品像は外部トレース、診断像は kdebug で 256 frame 補充時と初回先入れ時の IF=0 最長、IRQ0 遅延、同時発音の開始差、終端差、underrun 0 を確認。§4・5 の予算内か比較し、左右別と同時発音の録音を保存。
- 像の予算　従来の暫定枠内で PC98 常駐 2–4 KiB（共通の区間管理増分なし）、PCM 部品 6–10 KiB（固定量 PIO）、FM 部品 8–16 KiB（EOS 保留なし）、mucom 増分 0。再生時 ring 16 KiB、RAM 256 KiB、Rust 状態実長と作業域を別計上。PowerMac は共通 HAL のみ。両 map、部品実長、起動 FD、MINIMAL、kdebug.bin の空きを比較。超過時は機能を棚卸しする。
- 今回は設計のみ。実装、ビルド、変異、NP21/W、実機観測は未実施。前提外は並行呼出し、悪意ある入力、届かない一周、装置故障。診断処理は製品に入れない。

## 8 未決（ユーザー判断）
- 1 件。既定音量で FM と ADPCM の釣合いを聴取。まず既存 Rust の利得・pan・level と PCM 100 を推奨。録音で左右とレベル差を確認し、調整が必要なら補完出力の飽和直前一か所だけで行う。

## 反論
なし。

## 確定 (2026-12-20、U82: astra r1 → sol REVIEW (snd-86pcm-rv) → ユーザーの方針の変更「86にソフトウェアでADPCMのつくりで。アプリ側からは73相当で見える形に」で astra r2 (snd-86pcm3) → Opus「r3 が要る (§4 の時計を単純に)」(~/os32-tmp/run/snd-86pcm3-opus/REVIEW.md) → astra r3 を PM が確かめて確定)
- PM 決定: Opus の指摘と削る候補を全部採る。未決の音量の釣り合いは推奨どおり (既存の Rust の利得と PCM 100) で進め、受入でユーザーが聴いて決める。
- 実装の基点: int-1220m (ADPCM の RAM の検出の段 A) が main に入った後。ADPCM の検出の段 B (caps の公開) と、この設計の段は同じ流れで出す。
- PM の直し (2026-12-20、ユーザー「ADPCMとPCMが排他なのは理解できますがFMナノはなぜ？」): §1 と §6 の「補完を公開した chip の open で PCM を予約する (FM だけを使う間も出口を占有)」を改める。PCM の出口は、その chip で ADPCM のレジスタ (bank 1 の 00h〜10h) に最初に書いた時に取り、chip の close で返す。FM・SSG・リズムだけのアプリは PCM を取らない。取る時に PCM が他の open で使われていれば、その書き込みは BUSY を返す (書いた値は捨てる、mucom は今のまま status の負で再生の失敗)。取った後に PCM の open を求められたら BUSY。利用者から見える制約は「86 しか無い機械では ADPCM と PCM を同時に使えない」だけ。受入の「FM 使用中に効果音用 PCM の open が BUSY」は「FM だけの間は PCM の open が成功、ADPCM を書いた後は BUSY、close 後は成功」に替える。
- Opus の確かめ (2026-12-20、~/os32-tmp/run/snd-86pcm4-fix-opus/REVIEW.md) を受けた PM の直し (上の項目を次のとおり絞る):
  - 取る契機は「00h に bit7 (START) を立てて書いた最初の時」。mucom は ADPCM パートが空の曲でも毎 tick パートの終わり ([lib/mucom88/src/driver.rs](../../../lib/mucom88/src/driver.rs) の part・pcm_stop の pcm_stop) で bank 1 の 0Bh・01h・00h=21h を書くので、00h〜10h への書き込みを契機にすると FM だけの曲でも PCM を取る。他のレジスタ (02h〜10h、00h の reset・メモリ書き、upload の 00h=60h・08h) は今どおり Rust の状態にだけ通し、PCM は要らない。§5 の「最初の START まで走らせない」と同じ時点。
  - §5 の「FM open → 内部 PCM stream open → quiet」は「状態と RAM は open で確保し、内部 stream の open は最初の START で行う。quiet は stream があれば止める」に替える。[sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_quiet の quiet の bank 1 の 00h は実機への直書きで chip_write を通らないので契機にならない。
  - 部品参照を取らず、出口の選択と stream の取得は START の時点。
  - 失敗: START の行で BUSY か NOSPC になると [sys/hal/sound/snd2_chip.c](../../../sys/hal/sound/snd2_chip.c) の snd2_chip_write の rc != n で chip は FAULTED になり、close まで使えない (同じ列の前の行は実機へ出ている)。mucom は [userland/cmds/mucom/play.c](../../../userland/cmds/mucom/play.c) の sync_write の sync_write で失敗として扱える。
  - 呼ぶ文脈: chip_write は前景の syscall だけ。取得は opn_write_checked と §5 の opna_b_* の irq_save の外 (START の行の前) で行う。§3 の線の登録は IF=0 を自分で持つので、割込みを止めた中から呼ばない。初回の START の遅れ (86 の open の分) は §5 の初回の遅れに計上。
- B1 の取り込みで B2 へ送る項目 (sol「取り込み可」2026-12-20、~/os32-tmp/run/snd86-b1-rv/impl.log): tests/sound/opna_adpcm_ffi.py の main は reset の前に先行読出しのバッファを埋めていないので、reset での消去漏れを検出できない。B2 で通常の操作 (読み出しの途中で reset) から起こす形に足す。
- A0 の観測の結果 (2026-12-20、pc98emu 依頼 391、NP21/W rev108 の値、実機は未確認、~/art/req391/RESULT.md) と PM の決定 (ユーザー「テストはエミュレーターの86の実装を信じる扱い」):
  - rate code 0 = 44.19〜44.20 kHz、code 2 = 22.07 kHz。閾値は (A46A の値+1)×128 B。満は 32768 B で bit7、空は bit6。A46C は L 上・L 下・R 上・R 下。A46A の 32h と 30h は同じ波形 (32h を使う)。FM の timer B も FIFO も IRQ12 (slave IRR bit4)。
  - IRQ は残りが閾値を下へ通過した時。ack は A468 の bit4 を 0→1。空のまま ack すると要求が再び立つ (NP21/W の WORKAROUND の作り、時間は根拠にしない)。
  - 初期の DAC は無音: A466 に音量を書くまで鳴らない。PM 決定: §2 の「A466 は変えずデジタル利得」を改め、86 PCM の stream の開始で A466 に A0h (最大) を 1 回書き、音量はデジタル利得のまま。A466 は stream の停止で戻さない (86 の PCM の DAC だけの設定で、FM には効かない)。
  - 見かけの要求: FIFO が空のまま IRQ 許可を書くと要求の旗が立ち、先入れで消えない。PM 決定: 開始の手順は「停止・IRQ 禁止 → rate → 先入れ → 開始と IRQ 許可 → 直後に 1 回 ack」とし、最初の IRQ を閾値の通過から待つ。
  - 保留 4 点 (等号・再発の時の PIC への再配送・7Fh の上側の境目・補充と ack の順) は設計を変えない: 閾値 T は等号に頼らない値を使い (補充は IRQ の中で閾値より十分上まで)、ack は補充の後に 1 回。実機との差は pcm86.md に「NP21/W の値」と明記する。

- A1 の取り込みで A4 へ送る項目 (Opus 2026-12-20、~/os32-tmp/run/snd86-a1-fix-opus/REVIEW.md): pcm86 の部品の登録名を tests/sound/pcm_default.py の fixture の "PC-9801-86" と同じにする (ver の SND の行は 2 台で 52 文字ちょうど、名前が長いと上限を超える)。
- A2 の欠けの追記 (2026-12-20): ~/os32-tmp/run/snd86-a2gap/ADDENDUM.final.md (§3 の置換と挿入、末尾の確定が本文に優先)。A2 の実装はこれに従う。
- A3 の欠けの追記 (2026-12-21): ~/os32-tmp/run/snd86-a3gap/ADDENDUM.final.md (§4 の置換、末尾の確定が本文に優先)。A3 はこれに従う。
- A3 の取り込みで A4 へ送る項目 (PM、2026-12-21、ユーザー「86の分のドライバーはモジュール化していない？」): A3 は pcm86_io.c・pcm86_hw.c を sys/conf/features/fm.mk の C_FEATURES (カーネル常駐) に入れ、--undefined=pcm86_backend で仮に残した。設計の形 (§7 の A4・ビルドと置き場・像の予算「PCM 部品 6–10 KiB」) は pcm86.mod の部品。A4 で pcm86_io.c・pcm86_hw.c を pcm86-module.mk (build/pcm-module.mk に倣う) の pcm86.mod へ移し、C_FEATURES と --undefined を外す。カーネル常駐に残すのは A2 の共有口 (fm_module.c) だけ。
- A4 の欠けの追記 (2026-12-21): ~/os32-tmp/run/snd86-a4gap/ADDENDUM.final.md (末尾の確定が本文に優先)。§7 の A4 の「解放後再ロード」は削る。
- 起きない手当ての削り (2026-12-21、ユーザー「また、起きない故障を手当してるようです」、Opus の洗い出しを PM が採る。下の項目は本文・追記より優先):
  1. 86 の tick を持たない: 86 は IRQ だけで補充する (hw_pos は投入の終端 − 256 で IRQ の補充でしか進まない、edge の取りこぼしは A2 の旗の回収が防ぐ)。A4 の追記の tick (PC98_TICK_SND の登録・fm_module の関数ポインタ・pcm86_context.tick・tick の試験) は全部消す。ただし共通の HAL の drain の完了・EOS・underrun の判定が tick (時刻での snd2_advance) を必要とするなら、作らずに止めて報告。
  2. 部品を外させない参照を取らない: §1 の「成功後は PCM の detach を拒否」、確定の「部品の参照を open で取る」、§3 の「参照中の部品解除を拒否」、pcm86_hw.c の adapter->take/drop を消す。hw_open は ring を取ってから fm_pcm86_open を呼ぶだけ。
  3. sys/dev/sound/fm/fm_module.c の quiesce・detach の `!platform_fm_native &&` を A2 の前の形に戻す (module_abort が走るのは読み込み・start の失敗の時だけで、その時 native=0)。
  4. §1 の「FM は未使用なら現在の登録から算出し、使用中は open 時の経路を返す」を「pcm86 を登録した後に FM の caps を 1 回作り直す」に替える (登録は起動の時だけ)。照会ごとの再計算と使用中の分岐は消す。
  5. sys/hal/sound/snd2_v1.c の「既定が変わっても暗黙の stream を保つ」を消す (既定が変わるのは起動の登録の時だけ)。
  6. §5 の「underrun/resync で epoch が変われば補完の再生を止めて chip の fault 経路へ伝え、次の前景操作で失敗を返す」を節ごと削る。B2 の試験の「再開」からも外す。遅れは既存の underrun の計数と無音で足りる。
  7. fm_module.c の fm_pcm86_open の `!service` の INVAL と candidate_valid・fifo_port・irq12 の NOTFOUND の再確認を消す (呼び手は内部の 1 か所、登録の条件で揃う)。
  8. V86 の排他の検査は v86_boot_prepare と v86s_begin の 2 か所だけにし、guest の旗は v86_call (pinned) だけで立てる。v86.c の smoke・disk の試験と prepare と重なる所、v86_mem.c の v86_mem_setup の guest の旗は消す (CUI から直に呼ぶ口では native と V86 は同時に起きない)。
  - 前提外: take_board の initialize_board の失敗の巻戻しと A2 の確かめ「途中失敗で管理値復元」は OPN の busy の待ちが切れる故障の時だけ。試験から外す (コードはそのまま)。
  - 残す: 開始直後の 1 回の ack、A2 の旗の回収と irq_save、START の BUSY/NOSPC での FAULTED、v86s_begin と native の相互の BUSY、0Eh の irq12 の確かめ、73 の除外、Esc・終了の abort と 1 回の reclaim、drain の後の空待ち。irq_policy.c の saved_mask は確かめていないので残す。
- A4 の sol のレビュー (2026-12-21、~/os32-tmp/run/snd86-a4-rv/impl.log) を受けた PM の決定:
  - 閾値: 閾値 07h (1024 B) と 1 回の補充 (256 frame = 1024 B) が等しく、IRQ が遅れて FIFO が空になると補充の後も残りが閾値ちょうどで、下への通過が起きず次の IRQ が来ない (等号は A0 で保留)。閾値を 03h (512 B) にし、補充 (1024 B) より必ず小さくする。閾値の下からでも補充の後は閾値の上に出るので、次の IRQ は下への通過で来る。
  - V86 の試験の入口 (sys/platform/pc98/legacy/v86_call.c の selftest・disktest) は KAPI から前景のアプリが FM を開いたまま呼べるので、native の排他の検査を残す (削りの 8 の例外。CUI から直に呼ぶ道だけが同時に起きない)。
  - 削る: pcm86_module.c の初期化結果の NULL の検査 (固定の backend を返す内部関数)。
- A4 の直しの Opus (2026-12-21、~/os32-tmp/run/snd86-a4-fix-opus/REVIEW.md) を受けた PM の決定: 閾値は 06h (896 B = 224 frame、22050 Hz で 10.2 ms・44100 Hz で 5.1 ms の余裕) にする。補充 1024 B より小さいので空からも抜けられる。tests/support/fixtures/pcm86_fifo/model.c の require(threshold == 512) は削る (値を固定するだけで、空からの場面と変異が同じ誤りを捕まえる)。B2 の依頼の最初に入れる。
- 起きない手当ての削り その 2 (2026-12-21、ユーザー「B2以降も残っていないか？」、Opus の洗い出し ~/os32-tmp/run/snd86-cut2-opus/REVIEW.md を PM が採る。本文・送り項目より優先):
  1. B1 の送り項目「読み出しの途中で reset して先行読出しの消し漏れを見る」試験は閉じる (製品で bank 1 の 08h を読む呼び手が無い。mucom の chip_read は status だけ)。
  2. B2 の試験の「BRDY」と「短音の合成時の EOS」は足さない (status は負かどうかしか見られない)。B2 は opna_b_status をそのまま返すだけ。
  3. §5 の「2Dh..2Fh は prescaler 規則も反映」を削る。B2 は bank 1 の 00h..10h だけを Rust へ渡し、2Dh..2Fh は実機へ出すだけ。
  4. §5 の「44100 出力を使う場合の換算…」を削り、「合成は常に 22050 Hz」だけ残す。
  5. §5 の「発音差を初回と連続時に分けて計上」と §7 の「製品像は外部トレース、診断像は kdebug で IF=0 の最長・IRQ0 の遅れ・同時発音の開始差・終端差」を削る (ユーザー「テストはエミュレーターの86の実装を信じる扱い」で NP21/W の時間は根拠にならない)。受入は underrun の数 0 と、左右と同時発音の録音をユーザーが聴いて釣り合いを決める (§8) だけ。
  - PM 決定: 試験「前景の IRQ 保護」はホストの模型で IRQ を途中に挟めないなら足さない (ソースの字面の照合にしない)。補完の出口の「86 が先」は残す (86+WSS の構成 64 で、ADPCM が 86 の FIFO を使い CS4231 をアプリの PCM に空けておくため)。STOP ごとの drain は設計どおり (今は変えない)。
- B2 の欠けの追記 (2026-12-21): ~/os32-tmp/run/snd86-b2gap/ADDENDUM.final.md (末尾の確定が本文・確定設計の該当文に優先)。

### 追記: A2 の欠けの追記 (確定 2026-12-21、往復の置き場 ~/os32-tmp/run/snd86-a2gap/)

#### 86 PCM 段 A2　確定設計 §3 への追記 r1

対象は snd-86pcm4/DESIGN.final.md。行番号は追記前。ソースは 189ce3a40。
以下の FM の相対パスは sys/dev/sound/fm/ 基準。

#### §3 L51「index 保存」から「最後に戻す」までを次の三項に置換

1. 起動時、FM probe 後かつ V86・native 利用前の排他区間で一度だけ照合する。
   対象 OPNA で IF=0 のまま bank 0 の 07h を選択し、0Eh を読み、読出し失敗時も
   07h を再選択する。ミキサのデータは書かない。上位 2 bit が 11 なら IRQ12。
   FM と FIFO の両線が IRQ12 と確認できた場合だけ FIFO を公開する（§2 L40、A0）。
   未確認・失敗は非公開。判定は常駐 FM 側で保持し、後の取得や V86 帰還で再測定しない。
   fm_module.c の boot_probe と診断手順を使う。
   現行診断は TICK_PROBE 限定なので製品の判定を診断ビルドに依存させない。

2. L49 の初回取得で、A460 は実読値、29h は OS32 が管理する取得前の値を別々に保存。
   後着で上書きせず、最後の解放（初回取得の巻戻しを含む）で 29h、A460 の順に戻す。
   29h の管理初期値は 00h（opn_chip.c）。通常 V86 で直接 I/O を許した後は
   ゲストの index・29h・タイマ状態を復元対象にしない。直前の OS32 管理値は保持する。
   帰還後の最初の取得では PCM 単独でも拡張許可後、IRQ12 を mask したまま
   27h=30h で A/B を停止・旗消去し、29h に管理値 AND FCh を書き直す。
   これは L50 の FM reset 禁止の下で許す初期化。後着 PCM は動作中の FM を止めない。
   根拠は sys/platform/pc98/legacy/v86_io.c、fm.h、
   opn_chip.c（現状の保存と shadow）。0188h の読値は status。

3. native は PCM 単独を含め 29h の D1:D0 を常に 0 とし、後着 FM にも適用する。
   OPNA の 27h の旗許可は保持し、アプリは両分岐とも status を polling する。
   opn_chip.c の単バンク用 0Ch 抑止を OPNA に広げない。
   依頼 392 の timer B 満了時の slave IRR bit4 で以下を選ぶ。実行時の再試験はしない。

   - 出ない場合は実機の旗をそのまま読む。27h の明示クリアに従い、FM 終了時にも
     27h=30h で両旗を消す。PCM 用 IRQ12 は §4 L72 のまま。
   - 出る場合は FIFO の IRQ12 登録中、同じハンドラで FM の旗も処理する。
     edge 型 PIC では FM が線を高く保つ間の FIFO 要求を取り逃がすため、
     前景の polling まで実機の旗を残さない。以下を L52–53 の配送手順に加える。

#### §3 L52「準備後 unmask」と L53「既存動的 index で配送」への挿入（出る場合）

- FM の 27h 書込み成功時に制御値（D5:D4 を除く）を保持。共有開始時は unmask 前にも
  次の旗回収を行う。FM 先着で既に立った旗を失わず、FIFO 開始前に線を下げる。
- IF=0 で基本 status の下位 2 bit を保存旗に OR し、立った分だけ 4 bit 左へずらして
  保持制御値に OR し 27h へ書く。ロード・旗許可・モードを変えない。
  前景の FM レジスタ選択からデータ転送までと旗操作を IF=0 で直列化する。
- 回収後に必ず A468 を調べる。要求ありなら §4 L72 の補充・ack を一回行う。
  ack 後にも FM の旗を回収する。FM だけなら補充せず処理済み、両方なしの時だけ
  IRQ_NONE。これを共有時の L72 冒頭の判定とする。EOI は既存 complete の一回だけ。
- status のタイマ bit には保存旗を OR。読んでも消さず、前景の 27h 書込み成功時に
  D5:D4 対応分だけ保存旗も消す。PCM 先行終了後も FM の保存旗は残す。
  FM quiet/reset/close では実機と保存旗をともに消す（opn_chip.c）。
- sys/platform/pc98/irq_policy.c の末尾 IRQ12 と EOI 順、
  fm_module.c の absent 判定は維持。登録・解除と IMR 復元は L52 の順。

#### A2 の確認に追加

V86→PCM 単独で 0Eh 再読なし、両取得順と途中失敗で管理値復元を確認する。
両分岐で timer B 満了と FIFO 閾値を重ね、補充継続・二重補充なし・明示クリアまで
旗が読めることを確認する。出る場合は FM 先着で旗が既に立つ場合と FM 単独割込みも含む。
未決は依頼 392 の実測による分岐選択 1 件。実物と旧 §3 の食い違いは 2 件。
直前の index とゲストの 29h は取得不能。IRQ 抑止の成否は実測待ちのため数に含めない。

#### 確定 (2026-12-20、U82: astra r1 → 依頼 392 の測定 → Opus「数行の直し」(~/os32-tmp/run/snd86-a2gap-opus/REVIEW.md) を PM が反映。下の項目が上の本文に優先)
- 分岐: 依頼 392 (NP21/W は 29h=80h でも timer B の満了で IRQ12 が出る、IRQ の有無は 27h の bit3) により「出る場合」を採る。「出ない場合」の分岐と、A2 の確認の「両分岐で」は消す。「アプリは両分岐とも status を polling する」の根拠は消す (mucom は時計の締め切りで拍を進め userland/cmds/mucom/play.c、status は同期だけ :180,212)。
- PM 決定: Opus の別案 (登録中は 27h の D3:D2 を落とす) は採らない。PCM の使用中も SND2_CHF_TIMER の「旗が polling で読める」契約を守る (ユーザー「アプリ側からは73相当で見える形に」)。
- 1 項: 「fm_module.c の boot_probe と診断手順を使う」を「fm_start の probe_ram と同じ条件・同じ位置 (fm_module.c) で、部品から直に I/O して bank 0 の 07h を選び 0Eh を読み、結果を boot_probe に残す」に替える。07h の選び直しはしない (起動時に index に頼る者はいない)。製品で必ず走る (TICK_PROBE に依存しない)。
- 2 項: 「通常 V86 の帰還後の最初の取得」を「最初の取得 (使用数 0→1) で毎回」に替える: 27h=30h で A/B を停止・旗消去し、29h に管理値 AND FCh を書く。V86 から帰ったかを覚える状態は持たない。29h を最後の解放で戻す処理は削る (native では D1:D0 が常に 0 で chip_open が毎回書き直す)。A460 の保存と復元はそのまま。
- 挿入の節: 保存旗を OR する先は「基本 status (bank 0) と、bank 1 の status_ex に渡す実タイマの下位 2 bit の両方」。前景の 27h の書込みと保存旗の消去は同じ irq_save の中。status の inp と保存旗の読みは同じ IF=0 の中。


### 追記: A3 の欠けの追記 (確定 2026-12-21、往復の置き場 ~/os32-tmp/run/snd86-a3gap/)

#### A3　§4 の置換案 r1

#### 表の hw_pos 行と「補充と停止」の位置精算の文を置換
- (a) を採用。86 の hw_pos は開始後 (S + 4096 − 256) mod 4096 を返す。補充・ack はしない。
  S は従来どおり無音込みの投入終端で、次の PIO の読出し位置。FIFO は DAC の遅れとして扱う。
  差は全設定で PIO 1 回分。可変の period を引くと大きい period で開始時に負になる。
  報告値は最後に投入した 256 frame の先頭で、DAC の実測位置ではない。
- HAL はこの位置まで進んだとして従来どおり精算する。snd2_seg.c、snd2_stg.c、snd2_caps.c は変更不要。
  以下の参照は sys/hal/sound/ 内。snd2_seg.c が通過区間の有効分を加算し、消去後に補充する。
- (b) は先入れ量が閾値と等しく、A0 で確認した上からの下降通過を保証できない。
  また S=256 の時点で区間 1 は未送信。(c) は現在区間への追記と pause 時の保護を
  DMA と分ける必要があるため採らない（snd2_seg.c）。

#### hw_start 行と要求時の文を次の順に置換
- 開始（256/1）。容量 512 で prime が区間 0,1 を埋める（snd2_caps.c、
  snd2_stream.c、snd2_seg.c）。A0 末尾決定どおり DAC・形式・閾値を設定し、
  停止中に 0,1 を順に先入れ。S=512。run・IRQ 許可直後に補充なしで一度 ack、tick 開始。
- 86 の開始成功時にロックを解く前に snd2_advance(dev) を一度呼ぶ。既存の start_hw は
  自動精算しない（snd2_stream.c）。位置 256 で区間 0 を精算。
  前景に戻ると 256 frame 受理可能（snd2_stg.c）。最初の要求前に次の 256 を publish すると
  現在区間 1 の次の 2 が埋まる（snd2_stream.c、snd2_seg.c）。
- 最初の IRQ。A468 AND 30h ≠ 30h は IRQ_NONE。要求時は区間 2 を §2 の順で送り、
  S=768 に進めて一度 ack。直後に snd2_advance で位置 512 を観測し区間 1 を精算。
  次の publish 先は 3。以後も 256 ごとに同順、4096 で折り返す。tick と直列化し二重処理しない。

#### drain の文を置換
- DRAIN 中も同じ補充を続け、最後の有効区間を越えるまで必要ならゼロも送る。
  played==written で通常 drain 完了（snd2_stream.c）。abort/reclaim は即時停止。
- 実装者案を採用。補充と tick を止め、run を保ち IRQ 禁止、前景で A466 bit6=1 を待って停止・reset。空で再 ack しない。内部再生の空確認は従来どおり tick。

#### §4 末尾に試験を追加
- 256/1 で非ゼロ連続入力を各要求前に供給し、折返しまで underrun 0、A46C が入力順で L上 L下 R上 R下、欠落・重複なしを確認。
- 局所確認は /home/hight/os32-tmp/run/snd86-a3gap/check.log。実 HAL の区間・staging で全26設定、16384 frame の ring 順一致、underrun 0。IRQ・実ポート・空待ちは未試験。

#### 確定 (2026-12-21、U82: astra r1 → Opus「数行の直し」(~/os32-tmp/run/snd86-a3gap-opus/REVIEW.md) を PM が反映。下が本文に優先)
- 直し 1 (hw_start 行): 初回の位置の観測は snd2_stream_start の後の snd2_advance でなく、sys/hal/sound/snd2_stream.c の start_hw (rc==0 の後) に置く。中身は hw_pos と snd2_seg_observe(s,1,hw,now,0) を、start_hw が持っているロックの下で直に呼ぶ。start_hw は resync_hw・restart_pending からも呼ばれるので、resync のたびの 256 frame の無音も防ぐ。snd2_advance は呼ばない (入れ子を避ける)。CS4231 は開始の直後 hw≈0 で精算も補充も起きない。backend の旗は足さない。
- 直し 2 (drain の文): hw_stop(ctx,1) (drain の完了・abort・reclaim とも IF=0 で呼ばれる) は 86 では IRQ を禁じるだけで run を保つ。ロックを解いた後の hw_release (IF=1) で A466 bit6 (空) を待ってから停止・reset する。abort と reclaim も同じ扱いで、「abort/reclaim は即時停止」の語は 86 では削る。待つ長さは最大 512 frame (22050 Hz で約 23 ms、44100 Hz で約 12 ms)。


### 追記: A4 の欠けの追記 (確定 2026-12-21、往復の置き場 ~/os32-tmp/run/snd86-a4gap/)

#### A4 の欠けの追記 (PM 起草、2026-12-21、実装者の推奨を採る。出所 ~/os32-tmp/run/snd86-a4/RESULT.md)

1. tick の配送元と周期 (§4 の tick の文に足す)
- PC-98 の tick の 8 枠 (sys/kern/irq/tick.h、sys/platform/pc98/tick_order.h) は増やさない。既存の PC98_TICK_PCM の枠に、常駐の pcm_tick を「DMA の有無・CS の判定の外で」起動時に 1 回登録する (今は cs4231/pcm_module.c の BIOS 拒否後や sys/platform/pc98/kernel.c の DMA 無しで登録されない)。
- pcm_tick は毎 jiffy、IF=0 で、既存の CS4231 の処理 (CS が無ければ何もしない) の後に、86 の有効な関数 (pcm86 が登録していれば) を 1 回呼ぶ。中間の tick は CS 専用のまま。
- 86 の関数は pcm86 の hw_start で接続し、hw_stop で外す。部品の参照を drop する前に外す。接続は常駐側の関数ポインタ 1 つで、NULL なら呼ばない。
- 試験: CS 不可 (BIOS 拒否・DMA 無し) でも 86 の tick が回る、CS と 86 の両方が動く、片側の停止、pcm86.mod の解放と読み直しの後も tick が正しくつながる。

2. FM が使えない時の公開の条件 (§3 の登録の箇条に足す) — ユーザー「また、起きない故障を手当してるようです」(2026-12-21) で縮めた
- pcm86.mod の登録は、起動の流れの中で FM の部品を読み込んだ直後に、boot_probe の fifo_port と irq12 が確かめられていれば行う。それだけ。
- FM の部品が起動の後に外れる・読み込みに失敗した後の 86 の扱い、FM の解除の拒否、解除の順の決まりは書かない (シングルタスクで部品を走行中に外す呼び手はいない。sys の中に fm_module_abort の呼び手は無い)。

#### 確定 (2026-12-21、Opus「数行の直し」~/os32-tmp/run/snd86-a4gap-opus/REVIEW.md を PM が反映、ユーザー「また、起きない故障を手当してるようです」。下が本文に優先)
- 1 の tick は次に置き換える: PC98_TICK_SND (sys/platform/pc98/tick_order.h の枠 0、今は未使用、予算の前) に、常駐の fm_module.c の静的な関数ポインタ 1 つを呼ぶ関数を登録する。登録は fm_module_load の成功時に 1 回。pcm86_context の tick がこのポインタを付け外しする (hw_start で付け、IF=0 の hw_stop で外し、参照を drop する前に外す)。NULL なら呼ばない。CS4231 側 (cs4231/pcm_module.c・sys/platform/pc98/kernel.c の DMA の判定・中間の tick・PC98_TICK_PCM) は一切変えない。CS の後に呼ぶ順は要らない。試験は「CS 不可でも 86 の tick が回る」「CS と 86 の両方が動く」だけ。
- 2 の公開の条件は fm_module_load の rc==0 かつ boot_probe の fifo_port と irq12 (candidate_valid では判定しない)。
- 削る: A4 の試験と受入の「pcm86.mod の解放と読み直し」「解放の後に読み直せること」(pcm86・pcm とも module_abort の呼び手が無く、起きない場面)。FM の解除の BUSY・外す順も書かない (前提外)。


### 追記: B2 の欠けの追記 (確定 2026-12-21、往復の置き場 ~/os32-tmp/run/snd86-b2gap/)

#### B2 の欠けの追記 (PM 起草、2026-12-21、実装者の推奨を採る。出所 ~/os32-tmp/run/snd86-b2/RESULT.md の「設計の欠け」)
1. 補完つきの FM の open で、状態と RAM (256 KiB) の確保に失敗した時 (きっかけ: 確保の失敗): open は NOSPC を返し、chip は READY のまま (FAULTED にしない)。後で再び open できる。sys/hal/sound/snd2_chip.c の acquire が実 FM の負の戻りを全部 IO・FAULTED にする扱いは、この NOSPC だけ素通しにする。
2. START の行の BUSY/NOSPC で chip を FAULTED にした後 (きっかけ: 通常の操作): その chip の close は 0 を返し、chip を READY に戻す。owner の回収も同じ。次の open は通常どおり。実機への書込みの失敗 (故障) の扱いは今のまま。
3. 内部の stream の寿命 (きっかけ: 通常の操作。§5 の「STOP ごとに drain・空待ち、次の START で開き直す」を置き換える): 最初の START で出口を取って内部の stream を開いたら、chip の close まで流し続ける。ADPCM が鳴っていない間は無音を合成して送る。STOP や自然終了では drain も空待ちもしない。次の START は合成の状態を変えるだけ。close の時に一度だけ drain・空待ち (A3 の hw_release) をして出口を返す。これで drain の途中の START の扱いが無くなる。

#### 確定 (2026-12-21、Opus「数行の直し」~/os32-tmp/run/snd86-b2gap-opus/REVIEW.md を PM が反映。下が本文と確定設計の該当文に優先)
- 1 (確保の失敗): sys/hal/sound/snd2_chip.c の acquire を `return c->run || rc == OS32_ERR_NOSPC ? rc : fault(c);` にする。NOSPC が続く間に暗黙の open が書き込みのたびに確保をやり直すのは前提外 (メモリ不足の時だけ)。
- 2 (START の BUSY/NOSPC) は「FAULTED にしない」に替える: snd2_chip.c の書き込みの道 (197 行付近) を `if (rc >= 0 && rc != (int)n) fault(c);` にし、START の行の BUSY/NOSPC は負の値でそのまま呼び手に返す。chip は READY のまま、close・owner の回収は今のコードのまま。確定設計の末尾「起きない手当ての削り」の「残す」と PM の直しの「START の行で BUSY か NOSPC になると chip は FAULTED」はこれに置き換わる (mucom は 1 行ずつ書き、負の戻りで再生の失敗として扱う)。
- 3 (内部の stream の寿命) は次に替える: 内部の stream は、stream が無い時の START (= 最初の START) で開き、quiet (close・owner の回収・reset を含む。snd2_chip.c の release と mucom の abort_device は quiet を close より先に呼ぶ) まで無音を含めて流し続ける。quiet は stream を ABORT で閉じて出口を返す (86 は A3 の hw_release の FIFO の空待ち 1 回だけ、HAL の DRAIN は使わない)。close には stream の処理を書かない。STOP や自然終了では何もしない (§5 の「STOP・自然終了で確定分を drain して次の START を待つ」は削る)。A3 の模型にある内部の stream の drain 中の START の場面も削る。


### 追記: 86 の補充の IRQ の判定 (確定 2026-12-21、往復の置き場 ~/os32-tmp/run/snd86-irqgap/)

#### 86 の補充の IRQ の判定の追記 (PM 起草、2026-12-21。出所: pc98emu 依頼 393 の途中報告 4、~/art/req393/b3b/)
観測 (NP21/W rev108、a28a9ad): 22050 Hz の 86 の PCM の流れが開始直後に止まる。最初の IRQ12 を A468 の bit4 (要求) が 0 と読んで IRQ_NONE を返し、補充も ack もしないため、NP21/W は次の書き込みまで IRQ を出さない。PIC・登録・マスクは正常 (スレーブ IMR=E7、IRR=80、tick_hits=1 のまま)。44100 Hz は完走。NP21/W の pcm86c.c の pcm86gen_intrq() は最後の A46C の書き込みから 8.14〜16.28 ms の間だけ bit4 を隠す (WORKAROUND)。22050 Hz の補充の間隔 11.6 ms がそこに入る。ユーザーの決定「テストはエミュレーターの86の実装を信じる扱い」。
決定 (きっかけ: 通常の操作): sys/dev/sound/fm/fm_module.c の pcm86_irq で、FM のタイマの旗を回収しても旗が無かった IRQ12 は、86 の FIFO の要求として扱う。pcm86_hw.c の hw_ack は running の時、「A468 の bit4 が立つ」か「呼び手がタイマの旗が無かったと渡した」なら 1 回補充して ack する。タイマの旗があって bit4 が 0 の時は今までどおり補充しない (タイマの度に補充して流れを先へ進めないため)。
- 入口の形: fifo_service の型を int (*)(int no_timer) に替える (fm_pcm86_open の引数も同じ)。pcm86_irq は timers = collect_timers() の後 fifo_service(!timers) を呼ぶ。
- 実機で、タイマの旗も bit4 も無い IRQ12 は開始直後の 1 回だけ (開始の ack の前の要求)。その時は 1 回早く補充するだけで害はない (FIFO は 32768 B、先入れは 2048 B)。
- 削る: 何もしない。足さない: 時刻による補充・ack の順の変更・NP21/W の時間の模型。
- 試験: 既存の pcm86_fifo の模型に「タイマの旗なし・bit4=0 の IRQ12 で 1 回補充と ack が起き、次の IRQ が来る」場面と「タイマの旗あり・bit4=0 では補充しない」場面。変異 1 本 (no_timer を見ない)。

#### 確定 (2026-12-21、Opus「数行の直し」~/os32-tmp/run/snd86-irqgap-opus/REVIEW.md を PM が反映。下が上に優先)
- 入口の形を替える: SndBackend の hw_ack(void *) は今のまま (登録で NULL でないことを確かめるので型を替えない)。sys/dev/sound/pcm86/pcm86_hw.c の service を service(int no_timer) にし、条件は `if (!running || !(no_timer || pcm86_requested())) return IRQ_NONE;` (no_timer の時は A468 を読まない)。fm_module.h の fifo_service と fm_pcm86_open の引数の型も int (*)(int)。pcm86_irq は `timers = collect_timers(); rc = fifo_service(!timers);` の後は今のまま。
- 「実機で旗も bit4 も無い IRQ12 は開始直後の 1 回だけ」の文は削り、次に替える: 補充の中で鳴ったタイマの旗を 2 回目の collect_timers が消すと、次の IRQ12 は旗なし・bit4=0 になり 1 回余計に補充する。FIFO の IRQ の 1 回分を前倒しするだけで、FIFO の量は 896+1024 B 前後に収まり、読む先も source の ring の書かれた lead の内側なので害はない。
- 手当てしない (前提の下で稀・害は小さな途切れ 1 回): FIFO の要求とタイマの IRQ が PIC の 1 回の受け付けに重なって 1 回補充が抜ける場合。
- 試験: pcm86_fifo の模型は service(0)/service(1) の差だけ (bit4=0 で service(1) は補充と ack、service(0) は補充しない)。「タイマの旗あり・bit4=0 では補充しない」と「旗なしでは補充する」は pcm86_irq を通す irq12_delivery の模型に置く。両方の模型の service86 の型を合わせる。変異 1 本 (no_timer を見ない)。
- 受入に足す: NP21/W で 22050 Hz の単体の流れが完走すること、sampl1h (dev 16 の ADPCM) の間の 86 の補充が約 86 回/秒になること。


### 追記: 単独の IRQ の線は 1 巡で終える (確定 2026-12-21、往復の置き場 ~/os32-tmp/run/snd86-irqgap2/)

#### 86 の補充の IRQ の判定の追記 2 (PM 起草、2026-12-21。出所: astra の停止 ~/os32-tmp/run/snd86-irqfix/RESULT.md)
欠け: sys/kern/irq/irq_math.c の irq_dispatch_line は、どれかの登録が HANDLED を返すと同じ物理 IRQ で 2 巡目を回す (IRQ_DISPATCH_PASSES 2)。IRQ12 の登録は pcm86_irq の 1 本だけ (sys/platform/pc98/irq_policy.c の platform_fm_irq12_claim は既登録を拒む) なのに、2 巡目はタイマの旗が回収済みで「旗なし」に見え、追記 1 の no_timer で余計に補充する (FM だけの IRQ でも、FIFO の IRQ でも 1 回ずつ)。
案 A (推奨、きっかけ: 通常の操作): irq_dispatch_line で、登録が 1 本の線 (ln->count < 2) は 1 巡で終える。2 巡目は「A が受けても B の要因がまだ線を上げている」共有の線のための物で、登録 1 本では意味が無い (PC-98 の PIC はエッジで、処理中の新しい縁は IRR に残り EOI の後に届く)。変更は 1 行 (`int passes = ln->count < IRQ_SHARED_MIN_HANDLERS ? 1 : IRQ_DISPATCH_PASSES;`)。全部の線に効くので、既存の irq の試験の期待 (単独の線で 2 巡を数える物) があれば合わせる。
案 B: 登録の印 (IRQ_F_ONE_PASS) を足し、platform_fm_irq12_claim だけが付ける。他の線の振る舞いは変わらないが、印と表の欄が増える。
案 C: pcm86_irq の中で、補充した後は同じ配送の 2 巡目を no_timer にしない (静的な印)。配送の巡目を知る口が無いので、印の消し時が決まらない。採らない。

#### 確定 (2026-12-21、Opus「案 A で確定、直し 3 点」~/os32-tmp/run/snd86-irqgap2-opus/REVIEW.md を PM が反映。下が上に優先)
- 案 A を採る。sys/kern/irq/irq_math.c の irq_dispatch_line は、登録が IRQ_SHARED_MIN_HANDLERS 本未満の線を 1 巡で終える。案 B・C は採らない。
- 根拠は「処理中の新しい縁は IRR に残る」ではなく、「単独の線の取りこぼしは、装置自身の中の回し直し (e82557 の irq_drain、NE2K の IMR の 0→戻し) と、docs/tasks/kernel の TASK_HAL_WIRING の契約 (動的 IRQ の登録者は全員、IRQ が来なくても進む tick の回収を持つ。OHCI・GeForce・CS4231) で拾う」。86 の FIFO は補充の後の 2 回目の collect_timers が次の IRQ12 の縁を保つ。共有の線 (登録 2 本以上) は 2 巡のまま。
- 文書: TASK_HAL_WIRING の動的 IRQ の配送の手順 (1-2) と irq_math.c の irq_dispatch_line の注記を「登録 2 本以上の線だけ 2 巡」に直す。
- 試験: sys/platform/pc98/kdebug/kselftest/irq_dynamic.inc の単独の線の期待 (呼ばれる回数 2) を 1 回 (seen == 1) に直し、「1 回目だけ HANDLED を返して 2 巡目を見る」仕掛けは削り、ハンドラは毎回 HANDLED を返す形にする。A を守る変異 1 本 (passes を常に 2 にすると irq12_delivery の FM だけの場面が赤)。irq12_delivery と v86_clock_guest を回し直す。

