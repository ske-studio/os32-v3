# sys/dev/sound/cs4231/pcm_cs4231.c — CS4231 (MATE-X PCM) の PCM 再生ドライバ

> 状態: **現行 (2026-11-18)** — 出所: TASK_PCM_CS4231 (要約して移した)
ソース: `sys/dev/sound/cs4231/pcm_cs4231.c` (I/O と状態機械)・`sys/dev/sound/cs4231/pcm_cs4231_math.c` (純粋部)・`sys/dev/sound/cs4231/pcm_cs4231.h` (数と列の型)・`sys/dev/sound/cs4231/pcm_refill.h` (tick の救済の閾値)・`sys/include/pcm_contract.h` (状態・エラーの写し・KAPI の実体の宣言)

16 ビット・ステレオ・44.1kHz / 22.05kHz の**再生だけ**を、ドライバ所有の DMA リングと KAPI v61 の 5 本で提供する。単位は
frame (左右 1 組 = 4 バイト)。録音・PIO・8 ビット・モノラル・ミキサの入力側・86 型 PCM の FIFO の模倣・`0C2Bh/0C2Dh` の再配置・
DMA #0/#3・XTAL1 系のレート (48k など) は持たない。本体は部品 `pcm.mod` (module id 7、`sys/conf/modules.mk` の行と `build/module.mk` の規則) にあり、
常駐側の façade は [pcm_module](pcm_module.md)。数は `pcm_cs4231.h` に 1 か所だけ置く ([C4])。

## S3 のつなぎと S4 の受入（2026-11-27）

Ra266 の BIOS 初期値は 0x20。診断像 9a8486cb3 で 0F40h に **0x22（INT5 / IRQ12、DMA #1）** を書くと 30 秒の再生中に IRQ12 が 5,138 回届き、到着時に R2.INT と I24.PI が共に立った。0x1A の対照窓では PCM の IRQ10 到着は 0。初段では常駐側の起動時プローブが 0188h・0288h の双方で ABSENT を確認し、BIOS が INT5 を選んだ構成を IRQ12 に結ぶ。OPNA・26K 相当・別ベースの音源・UNKNOWN（既登録で検査を省いた場合を含む）での 0x1A（INT41 / IRQ10・DMA #1）は、実 FM の線と IRQ10 の分離が確認でき、S3 が資源を取得できる場合に限る。衝突・線不明では資源設定前に open を拒否する。起動ログに IRQ と FM 判定による選択理由を記録する。

機種側で WSS の実ベース（既定 0F40h）と装置の存在を確認する。起動中、最初の経路書込みより前に base+0 を一度採取し、実ベース・読出し成否・元のバイトを常駐側で保持する。再 open と部品の再 attach もこの記録を使う。読出し不能、0xff、予約 DMA 符号、両ベース ABSENT で INT5 以外、または DMA #1 を使用できない機種（PC-9821Np を含む）は経路を変えず、起動ログに理由を一行残す。資料位置は PC-98 の io_sound.md:116–143,682–715。

| WSS bit5–3 | PC-98 割込み名 |
|---|---|
| 001 / 010 / 011 / 100 | INT0 / INT2 / INT41 / INT5（順に対応） |

| PC-98 割込み名 | PIC IRQ | 初段 |
|---|---|---|
| INT0 / INT2 | 3 / 6 | 将来対応。LGY-98 や USB と配線を共有できるか確認してから選択・解除・診断を一貫させる |
| INT41 | 10 | FM 搭載・UNKNOWN のつなぎ |
| INT5 | 12 | 共有登録。LGY-98 は従来どおり INT5 を拒否 |
| INT1 | 5 | CanBe 別レジスタの選択肢。WSS の符号化には使わない |

PIC 対応の参照位置は iopcmcia.md:153–159、lgy98.h:30–35。通常起動ではマザーボードコンフィギュレータと CanBe リモコン制御にアクセスしない。BIOS 値と実測線が食い違う場合だけ、対象機種を照合し、他利用者と直列化して元 index を安全に保存・復元できるときに診断する。0411h の index 69h と CanBe の index 01h は選択・復元の両方で書込みを伴い、割込みを挟むと他利用者の data アクセス先を変える。選択中は data（前者は 0413h）の読取りだけを行う。資料位置は io_mbcfg.md:9–27,204–213、io_canbe.md:38–55。

8237 の常駐側（dma8237.c/.h）がチャネル別に空き・所有者・隔離を保持する。取得は空きだけに成功し、返却・隔離は取得時の所有者だけが行える。検査と更新を同じ割込み禁止区間で行う。PCM 部品は常駐 façade を通す。FDC の転送・reset、kdebug の 8237 自己試験を含め、同一チャネルの setup・mask・unmask・TC 消費は取得済み所有者に限る。ハードウェアのマスク状態や DMA バッファの確保を所有の証拠に使わない。

open はバッファ確保後、選択した IRQ の共有登録 → DMA #1 の取得 → WSS 経路の書込み・読戻し → codec 初期化の順に進む。登録・取得に失敗した時点では経路・codec（index、PEN/IEN、PI を含む）・所有していない DMA への書込みはゼロ。成功済みの登録とメモリだけを回収する。所有した #1 をマスクしてからIRQ10 なら 0x1A、IRQ12 なら設定値 `(bios_route & 0xf8) | 0x02` を書き、IRQ12 では bit6 を含む上位ビットを保つ。書込みを試みた時点を記録する。読戻し一致まで codec の index/data へ書かず、IRQ/tick も OPENING 中は装置に触れない。起動時の存在確認で MODE2 を書く現行検出列も分割し、書込みを伴う codec 確認はこの着手点以降に置く。ログでは WSS 符号・PIC IRQ・V86 ベクタを区別する。

close・失敗・reclaim は経路書込みの試行と codec 着手を別々に追跡する。codec 着手後は補充を止め、IEN/PEN を落とし、DRS の停止を待ち、所有する #1 をマスクして残留 PI を解除する。reclaim は IF=0 で引き取り、再開・補充を禁止して IEN/PEN を落とす。所有権を保持したまま IF=1 の前景で、停止要求時に一度だけ定めた tick 期限まで DRS を確認する。期限までに DRS が落ちなければ元経路を書き戻さず、下記の隔離へ進む。元経路の DMA が #0/#3 でもそのチャネルをマスクしない。codec が停止している証拠（有効な読出しで PEN・IEN・DRS が 0）を確かめてから元の経路を復元する。経路読戻し不一致で codec 未着手なら初期化・PI 解除を飛ばし、停止を安全に確認できない場合は復元を試みず隔離する。元バイトの復元と読戻し一致後に #1、IRQ 登録、バッファを回収する。停止または復元が確認できなければ常駐側に故障を記録し、#1 をマスクして隔離し、DMA が参照し得るリングを保持する。以後の PCM 再 open（部品の再 attach を含む）と別所有者の #1 取得は再起動まで拒否する。

S4 は Ra266 の IRQ12 再生と、118・86+WSS の IRQ10 再生、BIOS 値の復元、ゲスト FM の IRQ12 配送を確認する。次段では FM タイマと FIFO の実配線をそれぞれ照合した上で、118 の PCM も BIOS の INT に揃えて IRQ12 を共有する。入口条件と受入窓は [IRQ 設計](../../../kernel/irq/irq.md) に従う。

PI の意味とクリアは Crystal CS4231A DS139PP2 の R2・I24 に従う。V86 との共有は OS32 の設計である。[FreeBSD mss.c](https://github.com/freebsd/freebsd-src/blob/stable/11/sys/dev/sound/isa/mss.c)・[PC98 GENERIC.hints](https://github.com/freebsd/freebsd-src/blob/stable/11/sys/pc98/conf/GENERIC.hints)

IRQ 側は所有権・MODE2・状態を確認し、R2.INT があるときだけ I24 を読む。PI があれば既存の再生専用 ack を済ませてから DMA 位置で advance する。PI がなければ装置に書かず IRQ_NONE。RUNNING 中の tick の PI 確認と ack、停止・drain の期限、欠測時の位置観測を残す。IRQ と tick は IF=0 で直列化し、同じ PI を二度計上せず、tick の advance は位置と時刻で判定する。通常補充が IRQ12 に移ると IRQ0 の補充回数は減り得るが、tick の観測と再同期は残る。通常 wave と強制 epoch の窓を分けて実測する。

SNDboard は NP21/W が載せる音源構成を選ぶ。IRQ の配送は OS が書いた経路を観測して判定する。移行の段と両機種の受入は [IRQ12 共有の設計](../../../kernel/irq/irq.md#pc-98-irq12-共有の移行案) に置く。以下の IRQ10・0x1A と受入記録は移行前の実装を示す。

## ハードウェアの手順と根拠

典拠: Crystal CS4231A データシート DS139PP2 (`docs/hw/crystal/cs4231a.pdf`、gitignore のミラー)、`docs/hw/undocumented/io_sound.md`
「PC-9821X･N内蔵型」、NP21/W `src/sound/cs4231c.c` / `src/cbus/cs4231io.c`。

| 項目 | 事実と使い方 |
|---|---|
| ポート | `0F40h` 経路 (R/W)、`0F43h` WSS ID、`0F44h` R0 Index (INIT / MCE / TRD / IA4-0)、`0F45h` R1 Data、`0F46h` R2 Status (何を書いても INT が消える)、`0F47h` PIO (使わない) |
| 移行前の経路 `0F40h` | bit5-3 = INT (011 = INT41 = IRQ10)、bit2-0 = DMA (010 = #1)。**`0x1A` = IRQ10 + DMA #1** (`PCM_ROUTE_INT41_DMA1`)。IRQ10 は動的な線で LGY-98 の既定 (3/5) と FDC (#2) を避ける。書くとその場で DMA の attach が変わる |
| 検出 (`pcm_detect`) | 一続きで: `0F43h` の下位 6 ビット = 000100b → R0 が 0x80 でなくなるまで待つ → I12 の ID3-0 = 1010b → **MODE2 を書いて読み戻す** → I25 の V2-0 = 100 (CS4231) / 101 (CS4231A) (p.36/38)。`A460h` のサウンド ID は見ない (NP21/W の `SNDboard=0x64` では B460h に移る) |
| I8 | 16 ビット LE ステレオ、XTAL2 (16.9344MHz)。44.1k = ÷384 → `0x5B`、22.05k = ÷768 → `0x57` (p.33)。XTAL2 の無い機械では出ない |
| I9 | D4:D3 CAL、D0 PEN。PEN 以外は MCE 中しか書けない (p.34)。MCE 中に `0x08` (CAL 1 = 変換器の校正、136 サンプル周期 ≒ 3.1ms) — CS4231 では DAC だけの `0x10` が予約なので両版に共通な値。PEN は MCE 無しで書く |
| I10 | D1 IEN。I11 (R/O): D5 ACI (校正中)、D4 DRS (DRQ 動作中) |
| I12 | D6 MODE2。I16〜I31 は MODE2 でだけ見える。MODE1 のまま Index 24/25 を選ぶと IA4 が無視されて I8/I9 に化ける |
| I14 / I15 | Playback Base = NS − 1 (NS = 割り込み間の frame 数)。半分 2048 frame なので `0x07FF`。**I15 → I14 の順** (上位の書きが Current Count をロードする) |
| I16 | D0 DACZ = 1 (アンダーランで 0 を出す)、D5 SPE = 0 (MCE 中に書く。BIOS が 1 にしていると DAC がシリアル入力を使い DMA の音が出ない) |
| I24 | D4 PI (再生 DMA カウントの割り込み)。I24 に 0 を書くか R2 に書けば消える (p.39) |
| INIT / MCE | INIT 中と MCE を落とした後の再同期中は全読みが 0x80・書きは無視 (p.19-21)。**0x80 を「ACI = 0」と読まない** |
| 8237 | `dma_chan_setup(1, ring, 16384, DMA_DIR_FROM_MEM, DMA_MODE_CYCLIC)` (auto-init)。8237 のバンクは 8 ビットなので上限 16MB (`DMA_PHYS_LIMIT`) |

## データの形と不変条件

- **リング** 16KB (4096 frame = 半分 2048 × 2) は DMA プールから取る (64KB 跨ぎ無し)。ステージングは HAL の `kmalloc` 領域で、v1 の初期空きは 32KB。
- `snd2_seg` が停止中にリングを初期充填し、再生中は DMA 位置で保護区間を判定して補充する。前景の `pcm_write` はアプリのバッファからステージングへ写し、IRQ / tick は HAL のステージングからリングへ写す。
- ストリームの owner、位置、補充・drain の状態は `Snd2Stream` が持つ。codec の状態と解放済みフラグは `g_pcm` が持つ。
- `cs_read` / `cs_write` は **Index と Data の組を 1 つの `irq_save` の中**で触る。MCE の列の途中 (`s_mce_busy`) は IRQ / tick が装置に触らない。
- open と初回 start / 再始動の書き込みは `pcm_seq_prologue` / `pcm_seq_init` / `pcm_seq_restart` を `pcm_run` が実行する。停止と証拠の照合は `pcm_codec_stop` / `pcm_release` が行う。

## 状態機械 (`PCM_ST_*`)

装置側の状態と HAL のストリーム状態を持つ。再同期の DRS は tick / IRQ ごとに確認する。前景解放の DRS 待ちは IF=1・期限つき。

| codec の状態 | 動作と遷移 |
|---|---|
| CLOSED / OPENING | open で資源を確保して OPEN。失敗時は取得済み資源を巻き戻す |
| OPEN | PI を回収できる。v1 の write が 4096 frame に達するか、未転送ありの close が始動すると RUNNING。未転送なしの close は再生せずに解放 |
| RUNNING | PI 回収と HAL の位置・時刻観測。前景の close は HAL の DRAIN に移る。進行停止・位置の連続性喪失を HAL が検出すると RS_STOP |
| RS_STOP | IEN=0 → PEN=0、期限を今 + 3 tick に設定。DRS=0 を確認してから DMA を mask し、PEN=0 と I24 の PI=0 を確認して RS_RESTART。残っている PI は I24 読み → PI=1 の時だけ I24=0 → PI=0 の読み戻しで処理する。証拠が取れなければ FAULTED として解放へ |
| RS_RESTART | HAL がリングと時刻基準を再設定して初回 start と同じ列を実行し、RUNNING へ戻る |
| FAULTED | DMA #1 を隔離し、リングを保持する。再起動まで open は `OS32_ERR_IO` |

停止の期限は入口でだけ設定する。PEN=0 は発行済みの DMA 要求の最後のサンプル転送の後に効く (p.16/19)。通常の mask は DRS=0 の確認後、期限切れの mask は DMA 隔離のために行う。

## 口の契約 (KAPI v61、実体は `sys/include/pcm_contract.h`)

| 関数 | 契約 |
|---|---|
| `pcm_open(rate)` | 44100 / 22050 だけ。0 / `OS32_ERR_NOSYS` (検出なし、部品なし) / `OS32_ERR_FULL` (= `PCM_ERR_BUSY`、他の owner が open 中・IRQ10 に結べない) / `OS32_ERR_INVAL` (rate) / `OS32_ERR_NOSPC` (= `PCM_ERR_NOMEM`) / `OS32_ERR_IO` (初期化の期限、FAULTED の後) |
| `pcm_write(buf, bytes)` | 受け取ったバイト数 (frame の倍数、端数は切り捨て、0 = 満杯 → アプリが `sys_yield` して再試行)。wrapper は `pcm_write_check` (owner と状態) を**入力の検査より先に**呼ぶので、未 open・非 owner は bytes = 0 でも負。次に NULL・加算あふれ・`ring3_user_range_ok` |
| `pcm_status(free, counters)` | free = ステージングの空き (バイト)。counters = `(underruns<<24) \| (repeats<<16) \| resyncs` (8/8/16 ビットで飽和)。出力 2 本は出力保護つき |
| `pcm_close()` | drain して止まるまで IF=1 で待つ。0 / `OS32_ERR_IO` (drain・停止失敗) / `OS32_ERR_INVAL` (有効な owner が無い。再同期失敗で owner を失った場合を含む) |
| `pcm_set_volume(percent)` | 1〜100 を I6/I7 の 6 ビット減衰へ線形 (100 = 0dB)、0 = D7 のミュート、101 以上は `OS32_ERR_INVAL`。回収中・MCE 中・FAULTED は `OS32_ERR_AGAIN` (判定と 2 つの書きは 1 つの禁止区間) |

owner は既存の資源 owner と同じアプリ ID (`res_owner_get()`、CPL=0 のシェルは 1)。write / status / close / set_volume は owner 一致を要求する。
覗き口 `pcm_state` / `pcm_present` は KAPI ではない (`ver` の表示などが使う)。

### open の列と巻き戻し

リング確保 → 選ばれた IRQ を共有登録 → DMA #1 の所有権取得と mask → `0F40h` を書き読み戻す → `pcm_seq_prologue` (R2 書き込み → PEN=0 → IEN=0) → 検出 → `pcm_seq_init`。
初期化は INIT 待ち → MODE2 を書いて読み戻す → MCE 付きで I8 → INIT 待ち → MCE 付きで I9 と I16 → MCE を落とす → INIT / ACI 待ち → I6/I7 → I24=0 → IEN=1 → DMA setup → I15 → I14 → OPEN。HAL は open 成功後に owner を公開する。
途中で失敗したときは取得済み資源だけを解放し、停止の証拠が取れた場合に BIOS 経路を復元する。

### advance (IRQ と tick)

- 所有中・MODE2 確認済みで、初期化中や FAULTED でない場合に PI を確認する。IRQ は R2.INT → I24 読み → PI=1 なら I24=0 → HAL の `snd2_advance`。tick は R2 を経由せず I24 を確認し、取りこぼした PI も回収する。
- HAL は DMA 残数から frame 位置を観測し、保護区間を避けて補充する。観測の間隔または位置の停滞がリング一周分に達した場合や、位置の連続性を失った場合は再同期を開始する。停止証拠を得るまでリングを保持する。
- 再同期の DRS 待ち中も PI を回収する。前景解放が引き取ったあとは、DRS 待ち中の PI 回収だけを許し、補充・再始動は止める。

### start / close / reclaim

- 初回 start と再始動は、HAL がリングを準備し、codec が mask → DMA setup → I15/I14 → TC の ack → I24 読み・PI がある場合だけ解除 → unmask → PEN=1 → IEN=1 の順に進める。旧診断が通った停止列では入口で R2 → I24=0 と書いた。現行 HAL は再同期の入口で IEN/PEN を落とし、DRS=0 と mask の後に PI の条件付き解除と読み戻しを行う。
- `pcm_close` は HAL の DRAIN で再生の進行を待つ。完了・期限切れ・STOP は同じ解放経路に入り、`pcm_reclaim` は drain を待たずに解放へ進む。前景解放は IEN=0 → PEN=0 → DRS 待ち → DMA mask → R0、PEN=0、IEN=0、DRS=0、PI=0 の証明 → BIOS 経路の復元と読み戻しの順。停止証拠や復元が失敗したときは DMA #1 を隔離し、リングを `dma_mark_leaked` で保持する。
- tick / IRQ 内で再同期の停止が失敗すると、DMA #1 をその場で隔離し、IRQ 登録解除とリングの保持処理を前景に保留する。HAL はその時点でストリームの owner を外す。WSS 診断の前景は診断窓を閉じる前に保留分を処理し、IRQ12 の登録と部品の IRQ 参照を解除する。DMA リングと部品の DMA 参照は保持し、IRQ12 はマスクして隔離する。ホスト検査 `pcm_boot_order` は DRS の期限切れを注入し、これらを同じ診断の終了時に確認する。

## 落とし穴

- MODE1 のまま I24/I25 を選ばない (I8/I9 に化けて正常な装置を NOSYS にする)。MCE を保つ書きは R0 に `0x40 | idx` (素の idx は MCE が落ちる)。
- NP21/W: `0F40h = 0` で detach すると `dmach = 0xff` になり、その状態で I8 を書くと `cs4231_control` が配列外を触る — **detach 状態で装置レジスタを書かない**
  (経路を先に結ぶ、停止確認後に BIOS の元値へ戻す)。NP21/W は IEN=0 のあいだ PI を立てない、CS4231 専用の DMA 経路は 8237 の TC を立てない、
  折り返しで無条件にアドレスを戻す (auto-init の証明にならない)、再生が実時間より速い。
- 時計の巻き戻りの判定は 64 ビットで (下位 32 ビットの差で推すと起動 35 分 48 秒後からの初回再生で番犬が死んでいた)。`pcm_obs` は u32 の差なので 71 分まで正しい。
- `pcm_test` の右チャネルは frame 番号の下位 16 ビットなので、65536/44100 ≈ 1.49 秒周期でブツッと鳴る (ドライバの不具合ではない)。

## 他の部品との境目

- 土台: 割り込みの登録 (`kernel/irq`、`IRQ_F_SHARED`)、8237 (`sys/dev/dma/dma8237.h` の `dma_chan_setup` / `_remaining` / `_mask` / `_unmask` / `_ack_tc`)、
  DMA プール (`sys/kern/mm/dma_pool.h`)、µs 時計 (`sys_time_now`)。部品の中では `irq_register` / `dma_alloc` などは façade の `pcm_module_*` に置き換わる ([pcm_module](pcm_module.md))。
- `PCM_IRQ` の値を知るのは pcm_cs4231 側だけ。既存 imports の `pcm_module_irq_register(irq,fn,arg,flags)` を使い、表や export スロットは追加しない。
- 回収は `sys/kern/exec/exec_reclaim.h` の `exec_pcm_reclaim` → `pcm_reclaim`。起動時の検出は `pcm_init` (検出だけ、装置が無ければ `[pcm] none`)。
- 診断: `pcm_diag_fault_site` / `pcm_diag_evidence` / `pcm_diag_df_site` / `pcm_diag_stop_calls` などを kernel.map から読む (値の意味は `PCM_DIAG_*`)。
  `-DPCM_REFILL_DIAG` で観測と補充の時間 (`pcm_diag_observe` / `pcm_diag_refill`) を IRQ10 / tick 別に採れる。

## 確かめ

| 検査 | 見ているもの |
|---|---|
| `make check-pcm-cs4231-host` (`test_pcm_cs4231.py (旧版 8806077bde45)`、記録 `pcm_cs4231_tdd.md (旧版 b69f05d9bd5d)`) | 実物を `#include` し `io.h` だけ模型に差し替え: 連続性の全組・保証内の正常列と喪失列・補充の余裕・消す前の underrun・drain の段階・番犬・満杯からの自動開始・ステージングの 2 分割・close の期限式・音量・列の順序 (I14→I15、MCE 無しの I9、MODE2 無しの I24、DRS を待たない mask、期限の毎 tick 初期化を変異で)・状態の遷移と 1 度だけの解放・foreground と tick の交互試験 (`PCM_PREEMPT`) |
| `pcm-refill-host` (`test_pcm_refill.py (旧版 aadecf802127)`) | tick の救済の閾値・補充の起点・DMA の期限 |
| `pcm-e4-host` (`test_pcm_e4.py (旧版 36a81d2e03fb)`) | 共有 IRQ10 (実 I24 の handler と偽装置)。ゲストは `make kernel-pcm-e4-diag` の像で `pcm_test e4` |
| `pcm-module-host`・`pcm-contract-host` | 部品の読み込み・巻き戻しと再生、KAPI / façade / 本体を通した契約 |

NP21/W はフォークの `/api/sound` (CS4231 の PEN / IEN / MODE2 / I8 / Base / PI の累積 / 0F40h、`?pcm=1` で直近 1 秒の生 frame) を
`SNDboard=0x64` の trial ini で使う。起動行は `[pcm] CS4231 v=100 irq 10 dma 1 fmt 0x5B` (NP21/W は I25 = 0x80)。

### ソフト OPNA の欠音の観測

診断像では退役前のリングと、各 period の最後の補充時刻・DMA 位置・PI 経由かどうかを採る。同じ period の補充で一度でも PI が次 period の余白の例外を使った場合は、退役までその印を保持する。採取領域は arm 時に確保し、容量を越えた採取は `lost` に数える。自然終了は DRAIN の結果とストリームのカウンタを残し、前景で HostDrv に書く。

PI の観測位置が DMA の実際の消費位置に遅れると、後から補充したリングが期待 PCM と一致しても NP21/W の出力には無音が残り得る。窓 1 の同じ 2 回でゲストのリング一致と NP21/W の外部 PCM の無音区間を照合する。手順は [pc98emu 受入台本](../../../../../tools/sound/snd-gap/pc98emu-acceptance.md) を参照。

## 実機で確かめた事 (Ra266)

検出と初期化が通り、`pcm_test` 3 回と `pcm_play` (44.1kHz・16bit・ステレオの WAV) 3 回で under / rep / resync 0・close 0・leftover 0。
ユーザーが聴いて合格。再生中の CTRL+STOP で止まり、次の open が通る。

## 未確認

- NP21/W で未実施: 書き込みを 200ms 止めた無音と再開後の連続、開始直後と close 直前の区間の採取、ミュートの出力での確認、
  8KB の写しと restart の 16KB クリア + 写しの IF=0 の実時間。CTRL+STOP の注入 (再生中に `/api/cmd` が HTTP を塞ぐ)。
- 実機で個別に見ていない: MODE1 の初期状態、INIT 中の書き無視、MCE / 校正の待ち、Base 上位書きのロード、DAC の初期ミュート、
  XTAL2 の有無 (I17 の XTALE)、BIOS の `0F40h` の旧値、1MB 超の DMA、DRQ / FIFO の停止の時機、auto-init ビット。
- 共有 IRQ の電気的な共有 (82557 と同じ線) は未実証 (E4 はソフトウェアの共有だけ)。GUI の park 中の kill と CPL=0 の回収は対象外。
- 64MB 構成の持越し (DEFERRED_TESTS の H-4): (b) GUI で鳴らしている間の park / resume (GUI で鳴らす fixture が無い)、
  (c) 停止後の I9 の PEN と 8237 の DMA マスクのレジスタ読み (読む API が無い。IMR の変化と STOP 後の解除は確認済み)。
- CS4231 (V=100) と CS4231A で I11 の並びが同じこと (Appendix A に差分無しと読んだが再確認していない)。
- ホスト試験に無いもの: 生成 wrapper を通した `pcm_write` の契約 (範囲・あふれ・端数の順序)、親 owner に戻った状態の reclaim。
- `PCM_REFILL_COPY_US` は仮の値で実機の受入が要る (`pcm_refill.h` の注記)。

## 次段で BIOS INT5 を保つ open（設計案）

常駐側の配線判定で IRQ12 の共有を許可した 118 と 86+WSS は、FM 搭載でも PCM を IRQ12 に登録する。118 の許可には型番・WSS 実ポート・BIOS 設定に一致する WSS 単独の PI／物理 IRQ12 到着／解除、FM 単独到着、両出力の同線駆動の確認記録を要する。初回確認は diag_tick_s1 の排他診断像で行い、製品では確認済み表と 0F40h・A460h・0Eh が一致するときだけ共有する。IRQ12 共有表に一致しない場合、実音源と IRQ10 の分離を確認できれば IRQ10・0x1A のつなぎと旧 IRQ12/V86 を保つ。FM が IRQ10 または線不明なら資源設定前に open を拒否する。診断像の一時配送でも上記 S3 の資源取得・読戻し・停止・隔離の順序を使い、0F40h の DMA 欄だけを #1 にする。同線を確認した場合の req83 の観測から導く open 中／close 後の期待値は、118 が 22h／23h、86+WSS が 22h／22h、Ra266 が 22h／20h。元値と設定値が等しい場合も IRQ と DMA の所有を取得して読戻しを確認する。118 の元 DMA #3 の mask を操作しない。PCM 側は R2.INT と I24.PI を満たす再生要求だけを処理し、FM／FIFO の ack とゲスト反射は音源所有側が担当する。PCM だけの機械で将来提供するソフト音源は、仮想タイマ／FIFO の周期で仮想 IRQ12 を要求できる。PCM の物理 period とゲストの演奏周期を独立に保つ。[配線確定・先行検査・受入](../../../kernel/irq/irq.md#次段の配線確定と有効化設計案基点-c34ee44f1)

codec の間接 index/data アクセスと MODE2 の登録配置は Crystal DS139PP2（R2、I24）および BSD 実装の ad_read、ad_write と CS4231 初期化表を照合した。PC-98 の線選択には上記の機種資料を用いる。[NetBSD ad1848.c](https://raw.githubusercontent.com/NetBSD/src/trunk/sys/dev/ic/ad1848.c)
