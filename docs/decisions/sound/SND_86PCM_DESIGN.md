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
- [sys/hal/sound/snd2_chip.c](../../../sys/hal/sound/snd2_chip.c) の snd2_chip_caps の c->run 条件を外し、照会時に be->caps を呼び直す。FM は未使用なら現在の登録から算出し、使用中は open 時の経路を返す。空き状況は能力に含めない。
- 補完を公開した chip の open で PCM を予約する。既使用は BUSY、確保失敗は NOSPC。成功後は PCM の detach を拒否。代償として同じ chip の FM だけを使う間もその出口は占有する。FM と独立 PCM の共存試験は実 RAM 経路または下位の共有口で行う。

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
- FM probe 後に pcm86.mod を DMA プールと CS の成否から独立して登録。名前 PC-9801-86、driver pcm86、PCM_OUT。CS の BIOS INT5 拒否と分離済み INT41/IRQ10、E4、DMA #1 は既存のまま（[sys/dev/sound/cs4231/pcm_module.c](../../../sys/dev/sound/cs4231/pcm_module.c) の pcm_boot_refusal・pcm_module_load）。
- 通常 PCM の DEFAULT は登録変更ごとに CS→86 の順で一台。v1 と全 soft が共用。明示 dev と既存 stream は固定。補完専用の 86 優先とは分ける。open 後の失敗で選び直さない。
- [sys/dev/sound/cs4231/pcm_module.c](../../../sys/dev/sound/cs4231/pcm_module.c) の pcm_tick・pcm_module_load の CS 診断は残す。共通の登録有無、使用中 dev を HAL で管理し [sys/platform/pc98/platform_osri.h](../../../sys/platform/pc98/platform_osri.h) の platform_osri_mount_busy の busy はどちらの使用でも真。[sys/platform/pc98/ver_backend.c](../../../sys/platform/pc98/ver_backend.c) の pc98_ver_collect は登録名と既定を表示。v1 の write/check/status/volume/close/reclaim は取得した stream へ。tick は backend ごとに開始時に有効化。
- 常駐 FM 側に新設する共有口は FM、PCM の使用印と初回の A460 読値を持つ。最初の取得で拡張許可、後着は保存し直さない。FM→PCM、PCM→FM、各単独とも最後の解放だけ元の byte を復元。途中失敗は自分の印だけ外す。
- [sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_quiet・chip_close・chip_open の quiet/reset/close と legacy opn_init も共有口を通す。PCM 使用中に FM から A468 を書かない。PCM 側は FM を reset しない。参照中の部品解除を拒否。
- index 保存→0Eh 読出し→復元を IF=0 で実施。両線 IRQ12 確認時のみ FIFO 公開。FM タイマ IRQ は PCM 単独時も禁止し、後着 FM の 29h マスクを維持。最初の取得前の設定を最後に戻す。
- [sys/platform/pc98/irq_policy.c](../../../sys/platform/pc98/irq_policy.c) の platform_irq_topology に native 使用中の一時公開を追加。[sys/platform/pc98/legacy/v86_call.c](../../../sys/platform/pc98/legacy/v86_call.c) の v86_sound_candidate が見る absent は不変。IF=0 で他所有なし確認→IMR 保存・mask→公開→動的登録→準備後 unmask。解放は停止後 mask→解除→公開終了→IMR 復元。
- [sys/arch/x86/kernel/isr_stub.asm](../../../sys/arch/x86/kernel/isr_stub.asm) の irq_stub_12 は変更しない。既存動的 index で配送、EOI は complete が slave→master 各一回。未所有時は元の反射。
- [sys/platform/pc98/legacy/v86_call.c](../../../sys/platform/pc98/legacy/v86_call.c) の prepare_soft の session 準備前に native 所有を検査し BUSY。準備中から [sys/platform/pc98/legacy/v86.c](../../../sys/platform/pc98/legacy/v86.c) の v86_boot_prepare・v86_boot2 の終了処理完了まで native 取得も BUSY。準備失敗、取消、異常帰還も同じ出口で解除。既存 V86 soft 用内部経路と IRQ10 は維持。

## 4 86 backend と HAL
[sys/dev/sound/cs4231/pcm_hw.c](../../../sys/dev/sound/cs4231/pcm_hw.c) の hw_open と同じ SndBackend。公開 ABI と [sys/hal/sound/snd2_seg.c](../../../sys/hal/sound/snd2_seg.c) は変えない。

|口|契約（正常 0）|
|---|---|
|caps|S16LE 2ch 4 B/frame、両 rate、ring 4096、period 256..2048、volume_steps=100（上限、0 込み 101 値）|
|hw_open|[sys/hal/sound/snd2_caps.c](../../../sys/hal/sound/snd2_caps.c) の snd2_validate_open の検査後、通常ページ 16 KiB と部品参照、共有口、線を取得。INVAL/BUSY/NOSPC、取得済みを逆順解放|
|hw_start|停止中に §2 の reset・形式・閾値を設定。S=0 から ring 先頭の 256 frame を 2 回先入れし、run と tick を開始|
|hw_pos|FIFO に押し込んだ終端 S mod 4096 を返す。補充も ack もしない|
|hw_ack|処理対象要求がある時だけ補充後に §2 の列を一回。要求なしも 0|
|hw_stop(closing)|0/1 とも tick 停止、再生・IRQ 禁止、要求消去、FIFO reset。ring、線の予約、参照、音量を保持|
|hw_release(leak)|最終時のみ線、共有口、部品参照、ring を解放。PIO に DMA 残留なし。未開始も同じ|
|hw_volume|左右独立、初期 100。open 時に各側の q=vol*65536/100 を計算し、音量変更時だけ更新。PIO では 100 は原値、他は符号付き 32 bit で (x*q)>>16。0 は無音。101 以上は HAL が INVAL、両側不変。v1 は percent をそのまま段に対応|

### 補充と停止
- S は無音を含む投入済み frame の次の位置。FIFO は最大 512 frame の DAC 遅れと扱う。閾値 T は残り 256 frame（1024 B、設定値は A0 で確認）。
- A468 AND 30h が 30h 以外なら IRQ_NONE。要求時は ring の S から 256 frame を §2 の順で PIO し、S を 256 進めて ack。tick と IRQ は直列化し、同じ要求を二度処理しない。
- 256 frame 刻みで period 境界をまたがず、4096 で折り返す。[sys/hal/sound/snd2_seg.c](../../../sys/hal/sound/snd2_seg.c) の inside_margin・refill・snd2_seg_observe が DMA と同様に位置の進みを精算し、既存の refill と underrun 計数を使う。played は [sys/hal/sound/snd2_pos.c](../../../sys/hal/sound/snd2_pos.c) の snapshot_locked の有効分のみ。
- period は 256/512/1024/2048、lead は 1..4096/period−1、0 指定は既定。v1 の 2048、全 soft の 256/7 も同じ。
- HAL の drain 完了後は補充を止め、再生を続けて A466 bit6（空）を待ってから停止。IRQ 内では待ち回らず、内部再生は tick で空を確認する。abort/reclaim は即時停止。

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
- underrun/resync で epoch が変われば補完再生を止め、chip の既存 fault 経路へ伝える。次の前景操作で失敗を返し close 可能にする。IRQ 内で解放しない。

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
|A4 pcm86_module.c、pcm86_body.c 新設と起動表（計 130）|pcm_boot_order。CS 不可時も登録、解放後再ロード|DMA 必須化|
|B1 adpcm_ffi.rs 新設、[lib/os32_opna/src/lib.rs](../../../lib/os32_opna/src/lib.rs) とリンク規則（計 100）|opna_mix、opna_sample_clock、opna_kernel_link。既存 22050 バイト一致、転送・読戻し、分周変更|ΔN 倍化|
|B2 [sys/dev/sound/fm/fm_body.c](../../../sys/dev/sound/fm/fm_body.c)、[sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c)、補完用 fm_adpcm.c 新設、[sys/hal/sound/snd2_chip.c](../../../sys/hal/sound/snd2_chip.c)、[sys/hal/sound/snd2_stream.c](../../../sys/hal/sound/snd2_stream.c)（計 210）|fm_probe と A3 模型。両出口、RAM 優先、出口なし、73 除外、前景の IRQ 保護、BRDY、短音の合成時 EOS、再開、回収|bank 1 全横取り、古い caps 保持|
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
  - §1 の detach の拒否と caps: 部品の参照 (外させない印) だけを open で取り、stream (ページ・線) は START で取る。出口 (CS か 86) の選択も START の時点。§6 の「補完付き FM を開くと PCM も予約するため…BUSY」はこの形に書き替える。
  - 失敗: START の行で BUSY か NOSPC になると [sys/hal/sound/snd2_chip.c](../../../sys/hal/sound/snd2_chip.c) の snd2_chip_write の rc != n で chip は FAULTED になり、close まで使えない (同じ列の前の行は実機へ出ている)。mucom は [userland/cmds/mucom/play.c](../../../userland/cmds/mucom/play.c) の sync_write の sync_write で失敗として扱える。
  - 呼ぶ文脈: chip_write は前景の syscall だけ。取得は opn_write_checked と §5 の opna_b_* の irq_save の外 (START の行の前) で行う。§3 の線の登録は IF=0 を自分で持つので、割込みを止めた中から呼ばない。初回の START の遅れ (86 の open の分) は §5 の初回の遅れに計上。
