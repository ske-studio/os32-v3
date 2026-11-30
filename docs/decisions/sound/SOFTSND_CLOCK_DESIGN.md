# ソフトウェア音源の時計と満了の境界 (U50) 設計

> 状態: **起草中 (2026-11-30、fable reviewer の突き合わせで本文の書き直し中 — 実装の根拠にしない)** — astra の起草、sol のレビュー 3 回 (1 回目 P1 3・P2 3、2 回目 P1 2・P2 2、3 回目 P1 1・P2 1)。ユーザー決定は DECISIONS の U50 (原則・busy・FIFO・中断)・U47 (MUCOM は本家の形)・U37 (見直し)。合成の核は [SOFTSND_BATCH_DESIGN](SOFTSND_BATCH_DESIGN.md)、調べは ~/os32-tmp/run/u50-busy/REPORT.md。

## PM の最終反映 (2026-11-30、sol の 3 回目)

- **V86 のゲストは自由に走る (3 回目 P1、ユーザー 2026-11-30 の選択「ゲストは自由に走る」)。** 実機と同じく CPU と音源は別々に動く — ゲストは通常の速さで走り、音源は出力が求める分 (出力の受理量 = 実時間) だけ合成する。ゲストの音源の書き込みはその時点の合成の位置に当て、満了を過ぎたら割り込みを返す。書き込みの位置は合成の区切り (数 ms) の粒度になる。本文の「ゲストの命令の完了を基準に音源を進める」「命令ごとの標本の割当て」はこれで置き換える (命令単位の結び付けはしない)。段 5 の受入に、コピー・描画を含む既存の BGM 付きの DOS プログラムで操作の応答・曲速・欠音を見る項目を置く (sol の 3 回目)。
- **CSM の解除の時点 (3 回目 P2) は暫定のモデルとして明記する。** 本文の 288 原振での OFF の評価は ymfm の挙動に依らない暫定のモデル — 実板の資料か識別できる測定が得られた時に直す。期待の列は、次の満了が来る・来ない、通常のキーを保持する、分周の切替を含む場合に分けて書き、今の実装 (registers.rs の apply_csm) との相違を許す所を段 2 の照合に明記する。
- Timer B は両入口で暫定 2304 原振周期 (288 µs) × (256 − NB) (sol も採用可)。確かめは本家の曲の長さ・ユーザーの耳での比較・物理 86。


## 決定の範囲

U50 のユーザー原文は「実際のハードウェアは I/O の速度に引きずられて一定の速度で走らざるを得ないはずなので、そのように挙動するべきです」。PM の問いへの答えは「合成したサンプル数」「busy は立てず全部受ける」。満杯の 86 PCM FIFO では超過した新しい byte を捨て、中断時には未送信 PCM と未確定書込みを捨てる。これらは実機で結果が分からない場合についての決定であり、物理基板で測定した値とは区別する。

U47 は「取り下げて本家の形」、U48 は「合成の速さの直しだけ残す」。PM は旧 V0 と wall clock によるタイマを見直し対象にした。以下の状態の置き場、返却境界、段分けは起草者案。POLICY_DEV §10 の前景一つ・協調切替に従い、合成・ドライバ・出力を同じ前景で順に実行する。SYNTH_OPNA_DESIGN の DMA 同期、V86_SOFT86_DESIGN の時刻付き搬送、V86_SOFT86_STAGE2_DESIGN の時計・期限起床、MUCOM88_PORT_DESIGN の「sndl への出口と時刻」を次の手順で置き換える。

## ひとつの音源の進め方

sndl が所有する Rust の OPNA 一個に発音、レジスタ、A/B、status を置く。guest 用のポートラッチ、86 FIFO とその要求線だけを外側の 86 モデルに置く。ステレオ左右一組が一フレーム。原振 F=7,987,200 Hz、合成刻みのレート R について、n 刻みで進む原振数は (r+nF) div R、次の余りは (r+nF) mod R。積は u64、小区間ごとに還元する。22.05 kHz の既存経路は 44.1 kHz の二刻みの先頭を出すので R は内部の 44100。間引く刻みも進め、区間を切っても偶奇を保持する。単に左右の標本数・提出済み byte 数を数えてはならない。

A のプリセットは 24h と 25h 下位二 bit、B は 26h。刻みを開く時だけ上式でその原振数を取り出す。未消化原振と既に完了した PCM フレーム数は別の値で返す。通常は scratch の空きと最初の遷移を越えない範囲を区間合成する。境界のある刻みだけ次の手順で分割する。

1. 未消化分、A/B、FM キー評価、FIFO 消費の最短期限まで進める。ADPCM 再生中は次の内部標本端も期限とする。そこで next_sample/mix を一回実行するまで次の標本に入らない。間引く標本でも同じ。EOS を含み得る区間を mix_span で先に書き終えない。
2. 標本端ならその位置までの PCM を確定し、間引き位相を進める。同一原振の A/B 再装填・flag、A の CSM セット、FM キー評価、ADPCM の EOS、FIFO 要求を全て反映してから共通線を一度評価する。PCM を重ねて生成しない。拡張 status の読取りによる状態更新、mask・ack の同期 I/O 後にも線を評価する。
3. 最初の可視境界で完了フレーム数と途中標本の残原振を返す。ISR の書込みはその位置から先に効く。再開は更新後の状態から期限を求め直す。

例として 181 原振の刻みで B が +10、A が +100 に満了予定なら、+10 で残り 171 を保存する。B 処理が A を止めれば +100 の flag・CSM は生じない。同時なら A/B の両方を反映した status が最初の読取りに見える。標準分周の144原振境界で進めるのは CSM のキー評価・解除だけ。キー遷移に伴う attack/release の開始はこの位置で適用する。位相加算・包絡の歩進・LFO・feedback・Operator::calc は従来どおり内部44.1 kHz の各枠で一度だけ行う。通常キーのレジスタ書込みは従来どおり即時適用する。CSM のキー源を第3 ch の各演算子の通常キーと OR し、A 満了でセット、次の FM 更新でキーを評価した後に CSM 源を落とす。通常キーが残る演算子は release しない。次の更新でも CSM がセットされていれば合成キーの実際の遷移だけを反映する。試験では FM 更新を 144, 288 と置き、A の二満了を 1,145 に置き、各更新でのキー源・包絡・通常キー保持を手で追う。同時例では通常キーなし、A=144、次回満了は288より後とする。144でセット→合成キーONを評価→CSM源解除、288で合成キーOFFを評価する。通常キーONの演算子は両点でONを保つ。二つの満了が一出力標本に入る位相でも同じ。比較元は ymfm の engine_timer_expired と FM 更新での CSM キー解除。

27h の LOAD 立上りで装填、同値の再書込みは進行を保持、停止はカウント停止、reset は対応 flag を消す。24h–26h の更新は次回装填に使う。段2の PM 暫定値は標準分周で A=(1024−NA)×144、B=(256−NB)×2304 原振。**V86・MUCOM とも同じ音源・同じ係数**。7.9872 MHz の B の一単位は約288 µs。NP21/W 段0の 101 回目と初回の差は NB=0 で 737 tick（100 Hz、予測738.46）、NA=0 で185 tick。BSD-3 の ymfm は 24 演算子×分周6×16、PC-98 OPN の 3.9936 MHz×時間では1152周期が同じ時間に当たる。Yamaha YM2608 Application Manual §2-8 の 8 MHz 表は A/B が 9/144 µs。旧 player の1152にはこの根拠があり、同じ NB では曲速が約2倍になる。段0票の「Yamaha の式どおり」は取り込み時に「NP21/W の標準分周で観測」に訂正する。0188h の flag 表と OPN の資料から物理86の周期は断定できない。

段2では反復周期とは別に次の三列を照合する（参照 ymfm_opn.cpp の prescale 選択、ymfm_fm.ipp の update_timer・LOAD）。① bank0 の index OUT 2Dh は分周6、2Eh は現在6なら3、それ以外は保持、2Fh は2。データ OUT を待たず選択し、MUCOM の直接 write も同じ選択を一回行う。稼働中は既に数えた内部 tick を保持し、以後の内部クロックを変更後の分周で刻む。② B の16分周は停止中も内部クロックに従う。位相 k=0…15 で初回 LOAD から満了までの内部 tick は 16(256−NB)−k、同値 LOAD で延長しない。③ 満了時の再装填は最新プリセットで一周期。途中のプリセット変更、切替直前直後、停止→再 LOAD を両入口で照合する。

曲速の確定は、時計が独立した本家の同曲の既知の長さ（同じ開始・曲末または同じループ位置）とユーザーの耳で比較し、物理86が用意できた時に原振・分周・NB と多数周期の実測を突合する。IRQ を外から与えた bin_music の書込み列と旧 player の10秒処理測定は曲速の証拠には使えない。

## 出力と終了

合成した一片を (長さ, 送信済み位置) で持つ。snd2_stream_write が受けた完全なフレームだけ位置を進める。正の部分受理なら残部から続け、空きゼロならこの提出箇所でだけ譲り再提出する。最初の正の受理後には start を一度行い、未起動の満杯リングの空きを待たない。残部のある間は次の片を作らない。IRQ/ドライバに返す境界で PCM の HAL 退役を待つ必要はない。物理割込みと DMA ポインタでの退役は HAL の責務。出力エラーは前景に返す。

曲末・V86 の正常 HLT(1)・脱出ポート(2) は DRAIN。MUCOM の正常停止列を同期適用し、生成済みの完全フレームを送り切る。任意の release 尾は足さない。Esc・CTRL+STOP、V86 の未対応(3)・TIMEOUT(4)・HOTKEY(5)・fault(6)・runaway(7)、同期適用・出力の失敗は ABORT。v86s_run の END でも code を見て選び、物理経路は boot_sound の理由4/5の基板リセットを維持する。

ABORT は未適用 OUT を捨て、適用済みで完了返信前の OUT は再試行せずセッションを閉じる。ユーザーの残部は破棄し、snd2_stream_close の ABORT で HAL の staging と装置を停止する。再生済み分は戻らず、停止時に装置内にある分は backend の停止・flush 能力に従う。次回 open に残音・未配送 IRQ を渡さない。強制終了では exec_finish.inc の snd2_reclaim / snd2_chip_reclaim が同じ停止と所有解放を行う。

通常の Esc は前景が制御を持つ FULL 再提出の間にも検査する。カーネルの DRAIN 内で yield 中に前景の Esc は読めず、正常 drain を完了する。CTRL+STOP は HAL の安全な yield 境界で既存の中断要求を確認して ABORT teardown を済ませ、exec の安全点で終了する。FAULTED を teardown 前に保存して、解放に成功しても close は I/O 失敗を返す。段3で部分受理・DRAIN 中の故障と強制終了を注入し、staging と次回 open、装置側の停止を検査する。

| 操作 | 同じデバイス内で変えるもの | 保持するもの・確認点 |
|---|---|---|
| opna_init / opna_reset (!IC 相当) | 新規時の RAM 初期化、reset 時の FM/SSG・位相・タイマ・発音停止、SSG I/O 入力、IRQ 許可初期値 1Fh | 温 reset は ADPCM RAM とインストール済みリズム波形を保持。registers.rs の AudioState::reset のリズムレベル・ADPCM ラッチ保持は現行契約。実板の全初期値は未測定 |
| 27h、拡張10h bit7、拡張00h bit0 | 順に A/B 制御、対象 status 消去、ADPCM 再生・分析停止 | 他の音色・波形・RAM とボード FIFO を保持。ADPCM の CPU 転送・BRDY は独立 |
| key-off、リズム dump、A66Eh mute | release、指定声停止、出力消音 | 波形を保持。mute 中の FIFO 消費と復帰遅延は実測対象 |
| A468h bit3 の明示リセット | FIFO を空へ、モデル内の部分 frame を破棄 | OPNA は独立。停止・方向切替・IRQ ack は明示リセットから分ける。残量保持は暫定、IRQ・部分 frame の物理寿命は未決 |
| 所有解放・電源断 | 前景の未送信片とインスタンスを解放 | RAM 付き基板の温 reset、基板 RESET と !IC の配線、電源断後の保持は別の測定 |

## MUCOM と V86 の境界

MUCOM は開いた音源へ初期化列・PCM データ・初回の始動書込みを同期適用してから合成を始める。初回を B の割込み待ちにすると LOAD に届かない。枝の driver.rs の Driver::write から bank/reg/value を同期 sink に渡す。start、beat、advance、stop と初期化も同じ口を受ける。37 行配列、has_pending/pending、FFI drain を外す。最初の適用失敗で命令・後続パートを打ち切って呼出し元へ返し ABORT。初期化途中も同じ。生産中に記録するのは参照試験の sink だけ。play.c の通常再生・mucom_play_empty、ABI 試験、bin_music 比較とも初期化／一拍／停止の新入口を呼ぶ。

MUCOM の一拍は B flag が有効で 29h が通り、共通 IRQ の新規立上りを受けた時に B status を確認して一回だけ実行する。通常曲の beat に含まれる27hの停止・flag reset・再始動が次の立上りを可能にする。直接書込みで B flag 無効、29h 遮断、または他源で既に線が high の間の raw 満了に一拍を足さない。同時 A/B は B を含む一要求。未解除 B のマスクを開いて線が立つなら一回。テンポ変更は26h/27h、loop は各パートが所有する。

段4の HW 接続は SOFT と独立に受け入れる。snd2_chip の open で実 OPNA IRQ を占有し、前景へ渡す一件の要求を ISR がラッチ、物理線を一時マスクして EOI。新設 chip API で所有者が要求と status を取得し、B の時だけ beat が ack、線の原因を解除後にマスクを戻す。他源だけなら対応する原因を処理し B を増やさない。close／所有者回収で停止・flag 消去・ハンドラとマスクの復元。新規要求が ack 後に再到来する列を実板で突合する。IRQ を取得できない装置は HW 再生開始時に失敗を返す。wall clock 代替を設けない。

段4に先行する U42 の出口。PC-98 は pc98/input/kbd.c → ring3_abort_request → isr_stub.asm のユーザー IRQ 復帰 → exec_abort.inc の ring3_abort_check。PowerMac は usb_key_report.c → usb_input_usage の Ctrl+Pause が同じ要求を立てる。link_platform.c の terminal_receive は HWB 用。kernel_dec.c の decrementer は tick_dispatch までで、kernel_vectors.S の ppc_trap_dispatch 後の rfi には対応する abort 安全点が欠ける。PowerMac の通常 OS 経路に、ユーザー実行中も USB 報告を取り込む入力処理と、外部 IRQ／DEC の処理終了後に保存 SRR1[PR] を確認して共通 abort を渡す出口を先に整える。IRQ 文脈のまま資源を解放せず既存 exec の着地点で回収し、復帰フレーム・IRQ 深さを正しく解く。両機種で書込みも syscall も発生しない U42 曲を SOFT 再生し、CTRL+STOP からシェル復帰、同じ音源の再取得を受入条件とする。曲内の命令数を監視しない。

V86 では合成はユーザーランドのまま。v86s_run は捕捉した音源 IN/OUT 一要素のポート・向き・値を返し、前景は同じ音源をその場で読み書きする。再開時に IN 値または OUT 完了と IRQ 線の変化を返す。カーネルは所有中の同じ保留命令に一回だけ結果を反映して IP・REP の index/count を進める。完了前の中断は破棄。ack や index/data の間に時刻付き転送列を挟まない。直接アクセスできないポートの読み値・基本/拡張の見え方は段0採用表に従う。busy bit は両方常に0。27h を bit6 のみへ丸める処理を外す。

段5の SOFT セッションはゲストの仮想 IF とホスト IF を分ける。現行 IOPL=3 では CLI と自然 IRET が素通りし、IF=0 の自己分岐には PIT すら届かない。SOFT のみ IOPL<3、実 IF=1 で再入し、CLI/STI（直後一命令の割込抑止を含む）、PUSHF/POPF、INT/IRET のゲスト可視 FLAGS と PIC 配送を monitor が扱う。IRQ12 注入時は積んだ復帰枠の SS:SP を保持する。IRET エミュレーションがその枠を消費した時だけ音源へ返す。内側の IRQ・ソフト INT の IRET、両 EOI、auto EOI は外側の復帰にならない。IRQ12 再入可能時は最外枠を保持する。

SOFT のゲストと音源の対応は、命令の完了境界で決める。暫定の最小モデルはゲストの一実行単位（通常命令一つ、REP は一要素、空の REP は命令一つ）につき内部 44.1 kHz の一刻み。これは DOS 側の実行速度を決める設計値で、実 CPU の命令時間の見積りではない。Ra266 の供給能力と DOS の操作応答を段5で測る。

| 境界 | 動作 |
|---|---|
| ゲスト実行 | SOFT の monitor は実 TF による単一ステップの #DB、または捕捉命令のエミュレーション完了で一単位を閉じる。ゲストに見せる TF は独立に保存。MOV/POP SS 等のステップ抑止区間は後続命令と合わせて一単位とし、後続が捕捉命令ならその完了で閉じる。 |
| IN/OUT | 現在の原振で同期適用し、応答・IP/REP 更新を一回確定してから一刻み進める。返信と #DB の両方で同じ単位を閉じない。 |
| 刻みの途中の IRQ | 最初の可視境界で注入可能ならベクタを設定する。残原振をセッションに保持し、ISR の最初の単位をその位置で実行、その完了で残りだけを進める。以後も部分刻みの再開を優先する。配送不能なら PIC pending のまま刻みを完了。末端の IRQ は次の単位の開始前に配送する。 |
| ISR と IRET | ISR の各単位にも同じ進行則を適用するので status 待ちでも時刻が進む。最外 IRET は一単位として復帰先を確定し、同じ規則で合成後に復帰先を実行する。枠の消費自体には追加の割当てがない。 |
| ホスト PIT・FULL | v86_reflect_irq/save_slice が実行を譲る場合、保存したゲスト文脈、保留 I/O の適用・返信段階、未消化原振、部分送信位置から再開する。単位の完了・IRQ 注入・割当てをホスト PIT から起動しない。 |

仮想 IRQ0 は内部441刻み完了ごとに PIC へ渡す。SOFT の v86_deliver_pending/v86_refill_timer_irq は soft_jiffy・delivery_jiffy による補填を外す。同時要求は通常の PIC 優先順位で配送する。一般 watchdog の実時間は異常終了にのみ使う。IRQ12 は EOS を含む OPNA と FIFO の論理和の立上りだけを PIC に渡す。

86 の A46Ch は独立した 32768 byte のリング。満杯の OUT は要素を完了し、先頭・末尾・残量を動かさず新 byte だけ廃棄。A466h の満空はこの残量から返す。選択 DAC レートの分数位相を合成刻みから進め、符号付き 8 bit／上位 byte 先の16 bit、L→R を組み立てて混ぜる。LR 位相と閾値通過の IRQ もここで更新し、次のゲスト可視境界で返す。FIFO の閾値要求と OPNA の許可済み源を合成した線の立上りで PIC を駆動する。HAL 出力リングの FULL では byte を捨てない。

## 既存関数の仕分け

| ファイル・関数 | 外す処理 | 残す責務 |
|---|---|---|
| v86_call.c の soft_clock / soft_update / v86s_run / v86s_fm_drain / v86_soft_in / v86_soft_out | 音源の採時、guest_us、列の通番・drain、満杯再試行 | セッション・文脈保存・一般 watchdog、同期 I/O 返却 |
| v86_fm_timer.c の period / v86_fm_step / v86_fm_overloaded / v86_fm_in / v86_fm_out | カーネルの影タイマ、µs の期限と約34.83 ms の打切り | status と制御の意味を唯一の音源へ移す |
| v86_pic.c の rearm_soft_sound、v86.c の run_guest / boot_sound | 残存源再要求、prime・50 ms 再試行、27h マスク、終了時の一律 drain、設計上の V0 one-shot | PIC 配送、一般 PIT、出口理由とリセット |
| chip.c の clock_now / sndl_chip_write / sndl_chip_read / sndl_chip_prepare / sndl_chip_close / sndl_frame_close | SOFT の時刻登録と終了時刻までの pump | 同期適用・読取り、backend 選択、明示 drain/abort |
| fmvoice.c の enqueue / append / advance / sync_timer / consume / flush / clear_events、fmv_status / fmv_read / fmv_render_part | イベント列、影の読取り状態、µs→frame 適用 | 同じ OPNA の読み書きと区間合成、reset/delete の回収 |
| fmvoice.c の sndl_frame_window / sndl_frame_write / sndl_frame_commit、pump.c の frame_space / sndl_frame_release | frame 窓、予約と確定、行キュー再利用を含む段1 | 部分受理・終了処理を共通出口へ |
| pump.c の soft_feed / pump / prime_slice / sndl_prime_slice、record / retire / sndl_voice_pos | SOFT の played/time_ms 観測・半 period 待ち・prime | 混合・提出・start、他の音声利用者に必要な再生位置照会、sndl_pcm_release の所有解放 |
| lib.rs の opna_count / opna_timer_count / opna_render、timer.rs の next_event / count | 外からの µs による製品タイマ進行 | 原振での満了・CSM と実長付き render、直接 opna_write |
| mucom/play.c の clock_us / send_tick / perform / upload_chunk / upload_pcm | player の deadline・テンポ・窓・行配列・時刻採取 | 起動・終了、資源と能力確認、SOFT の ADPCM まとめ転送、物理側 BRDY |

段1は枝の d2a77c896 の行領域再利用を外し、eb8821f1b の opna_render_span と sndl_frame_commit 内の実長付き合成、eeeb7643f の音源内部の opna_adpcm_write だけを移す。現行 main にも frame_window/write/commit/close がある。段1では既存呼出しを通し、段3で後継を用意し段5末に予約・行キューを廃止する。

段1は枝の µs 期限・advance_from を含む旧時計のまま、現行の公開境界と利用者を組む。ADPCM まとめ転送の RAM・位置はこの段では核の入口で検査する。以下の段2〜5は開発・検査の順で、一つの取り込みとする。途中は旧経路をそのままビルド可能に保ち、新しい核・sndl 入口を内部名で並べて検査する。公開表の差替えと旧経路の削除は段5末の同じ差分で行う。旧時計を新しい核に接続する互換層は作らない。

| 段 | 公開境界と既存利用者の移行 |
|---|---|
| 2 | opna.h の opna_timer_write/count、opna_apply_csm と opna_layout.h の OPNA_TIMER_OFFSET を新しい核では使わない。旧 fmvoice.c の advance/sync_timer/consume/sndl_frame_commit と旧 opna_next_event/count/render、枝の µs 期限・advance_from は旧経路専用とし、段5末に一緒に撤去。同一インスタンスへの write/read と合成だけで状態を進める。 |
| 3 | sdk/include/os32/sndl.h・sdk/sndl/stub.c・userland/lib/snd/entries.inc の切替を準備。段5末に run_guest/boot_sound の prime 削除、全 chip_write/close 呼出しの移行、MUCOM・試験と同時に公開する。voice_new/submit/set/play/stop/reset/delete/done/pos、init/render/open/pump/close は通常 PCM 用に保持。chip_open/read は保持、chip_write は同期、chip_close は終了理由付き。prime_slice と frame_window/write/commit/close の旧スロットは空きにして詰めない。新しい同期合成・提出と枝の chip_open_rhythm/adpcm_write は末尾。公開 sndl_adpcm_write の初出と公開 stub 経由の逐 byte 比較・拒否試験も段5末。sndl_test.c の SOFT 試験を同期 write・合成・理由付き close に移し、sndl_soft_feed の旧 cadence と枝の sndl_frames の窓試験を部分受理・実長・境界試験に置換する。位置照会は既存利用者の要求時だけ。 |
| 4 | HW 通知の KAPI は sdk/kapi.json に追記、av_contract.h・提供側・stub と生成物を同期し全利用者を再ビルド。mucom88_reference、mucom88_player、mucom88_pcm の参照 sink と ABI を同時移行。 |
| 5 | os32_v86s.h の V86_RunIn.reply_valid/reply・snd_status/shadow_seq と V86_Exit の q/guest_us/fifo_n を単一の同期要求（方向・port・幅・値・識別子）と応答（識別子・読値またはOUT完了・IRQ線）に組み替える。v86s_run の reply_valid 拒否を外し、保留中の同一要素にだけ返信を消費する。sdk/kapi.json の旧 drain 枠を予約し、av_contract.h、a0_weak.c の v86s_fm_drain、SDK の生成 stub・両機種の表と全 caller を同期更新。既存番号をずらさない。irq12_delivery の queue/drain 期待を同期 I/O・PIC pending の検査に移す。 |
| 6 | v86s_begin/end が SOFT のみ既存 0188h–018Fh に加え A460h、A466h/468h/46Ah/46Ch、A66Eh を捕捉・復元。物理構成は直接経路。SOFT の A460h はボード側が識別・bit0 の拡張マスクを所有し、マスク中の拡張アクセスは段0の読値と書捨てに従う。 |
 
## 取り込み単位と照合

各段で変更した契約の登録検査と変異を通す。sampl1〜3 の 44.1/22.05 kHz の同一書込み位置で左右 PCM 全 byte を比較し、最初の相違 frame・直前の書込み・A/B 残周期を記録する。時計を替える段では、初めて異なる満了とその後の音の変化を区別する。

| 段 | PCM の基準・受入 | 落とす変異 |
|---|---|---|
| 1 合成の核だけを a11c978e8 から取り出す | SOFTSND_BATCH_DESIGN の一標本参照と同じ入力で全 byte 一致。fm_mix が返した実長だけ他声部を進める。release 終端、第3 ch、LFO、SSG 包絡、ADPCM 終端、rhythm、加算・clip 順を維持。まとめ転送と逐 byte の RAM を照合 | FM 実長を無視、奇数区間で間引き位相を初期化 |
| 2 原振時計と直接 I/O を音源単体に通す | 手計算の非整数周期、同時 A/B、sub-frame CSM、停止・再装填・同値書込み・reset を一刻み参照と比較。タイマが音に関わらない固定位置列は既存 PCM と一致。旧 µs 丸めとの差は満了位置でのみ許す | 余り捨て、満了後の一標本を旧レジスタで生成、片側 flag を消失 |
| 3 sndl の出力 | 同じ書込みと標本数で受理列を全量・部分・ゼロと変え、drain の PCM が一致。FULL 中の時計停止、初回 start、失敗・強制終了後の再 open を確認 | 部分送信を再送、abort を drain に変更 |
| 4 MUCOM を接続 | ver1.2 bin_music の tick ごとの順序・ループ・停止列と突合。旧 player との差は tick の frame 位置と終了尾で説明し、同じ位置に戻した列は PCM 一致。両機種で同曲10秒の実時間・欠音を測り、旧段3の sampl1/2/3 の10.0/9.9/9.9秒と並べる。物理 OPNA は B 到来とドライバ回数を突合 | 起動を初回満了まで延期、テンポ更新時に二度 tick、loop を player で巻戻す |
| 5 V86 の FM と IRQ | FM 無し/WSS 有りで無 I/O ループと status ポーリングの双方から B ISR で音程変更、ack・両 EOI・復帰。マスク解除、連続 OUT・REP 中断を確認。旧 guest_us 配置と異なる音程変更位置は満了列と比較。物理 FM 構成では従来の直接経路を確認 | I/O ごとに区間再始動、残存源で再配送、27h の CSM を落とす |
| 6 86 FIFO と統合受入 | 32767/32768/32769 byte に異なるマーカーを置き、排出順、運転停止・reset、閾値 ack と混音を照合。追加した FIFO の PCM は入力マーカーから期待値を作る。Ra266 では入力から実出力まで40 ms以内か、曲速・欠音・CTRL+STOP と再起動を外から測る | 満杯で最古を上書き、出力 FULL で未送信 PCM を落とす、PI を IRQ12 へ直結 |

次の期待値は各段の受入に含める。

* 段1–3は両機種の像をビルドし、同じ入力に対する LE PCM 全 byte を照合する。22.05 kHz では内部 44.1 kHz 列と間引き後の列の双方を見る。ADPCM まとめ転送は逐 byte と RAM、終端アドレス・現在位置、BRDY/status を比較し、拒否時の RAM・位置・status の不変を確認する。
* 段2・5で拡張10hと29hの EOS/B を許可し、EOS→ack→B、B→ack→EOS、同時 EOS+B を作る。先の二列は二立上り、同時は両 flag が一読で見えて一立上り。先の原因を残した列も一立上り。段2は返却原振と確定 PCM 長、段5は実ゲストの ISR で同じ status・ack・配送順を照合する。
* 段2は B+10→A停止、同時 A/B、CSM の通常キーとの合成、分周 index・初回 LOAD 位相・次回再装填を独立の期待列で検査する。段4は旧 player と同じ tick 数・フレーム数の処理時間を測り、別に新時計で自然に演奏した曲の長さを測る。Esc と計算中の CTRL+STOP の終了経路を分ける。
* 段5は他源 A または FIFO と B が重なる時の一回の立上り、全源 ack 後の新規立上り、IF=0・マスク・auto EOI・ネスト・長い ISR の status 待ちを通す。FIFO を伴う実ポート列は段6で再実行する。同じゲストバイナリ・初期状態だけを与え、区間端は指定しない。OUT X と Y の間／Y の後、ISR 内の status IN と IRET の前後にホスト PIT を移し、各書込みの原振位置、返信・IRQ・復帰順、総原振、PCM 全 byte が一致すること。FULL 中に PIT を複数回挟む場合も同じ。FULL 中の CTRL+STOP、OUT の適用直前と適用後返信前の中断では二重適用ゼロ、再 open が成功すること。
* 段6の未測定箇所の暫定モデルは FreeBSD/OpenBSD の 86 ドライバと V86_SOFT86_DESIGN のポート表を基準にする。閾値 T=(設定値+1)×128 byte、残量が T より大から T 以下へ通過すると要求を立てる。A468h bit4=0 で消去、1 に戻すだけでは再要求せず、再充填後の下降で再発。停止・方向切替は残量保持、完全フレーム分が揃うまで部分 byte を保持、明示 reset で破棄。mute は消費を続け出力ゼロ。A466h の満空と bit0 の LR 半周期、A468h の運転・方向 bit6・IRQ 要求/許可を各操作直後に読み返す。閾値の上下と等値、端数、mute 復帰を識別できるマーカー列で、実装前に NP21/W の黒箱値を突合して異なる暫定値を置換する。実板での値は別記する。
* 観測列は試験 sink、外部収録、または kdebug にだけ置く。製品の SOFT 合成・拍進行は再生位置を照会しない。

40 ms には既に HAL に入った音・未送信片・ゲスト実行区間・装置遅延をすべて含める。scratch の長さと区間を変えて外部入力と実出力の同じ収録で評価する。kdebug 有無を並べ、製品側の予算は無しの値で判断する。

| 公開操作 | PC-98 | PowerMac G4 |
|---|---|---|
| mucom play file.muc、mucom compile file.muc -o file.mub、mucom play file.mub | 共通コマンドで再生・保存・再生 | 同じ引数・曲・終了値。Rust の核で同じ LE PCM |
| 音部品欠損・CTRL+STOP | compile は可能、play は「mucom: sound component unavailable」。中断後に同曲を再生できる | 同じ手順と文言、資源を回収 |
| V86 の DOS 内 ISR | v86 -b の既存入口で確認 | x86 V86 は PC-98 固有。共有する音源・出力契約を MUCOM で確認 |

## 未決と判断の相手

* Timer B は段2の共通暫定値で進める。本家の独立時計・ユーザーの聴取・物理86で相違が確認された場合は PM が条件を揃えてユーザーへ返す。

* PM は V86 の区間長と一回の生成量、最短 ISR 周期、HW MUCOM の B 通知入口を測定して示す。U37 の旧10 ms未満除外・100 Hz 制限は再採用を前提にしない。Ra266 で40 msや実時間供給に届かない場合、レート・声数・対応範囲の変更は測定値とともにユーザーへ戻す。
* REPORT §3・§6 の実板未確認項目（FIFO 閾値式、保持、リセットの配線等）は PM の実測待ち。基板のない Ra266 はソフト出力の受入に使う。busy と超過 byte は測定待ちで実装を止めず、U50 の決定を使う。新しい物理観測との相違が出た場合の変更はユーザー判断。

## 直しの履歴 (1 回目)

| レビュー指摘 | 直した節 |
|---|---|
| P1 標本途中の書込み・CSM・通知の条件 | 「ひとつの音源の進め方」「MUCOM と V86 の境界」「取り込み単位と照合」段2・4・5 |
| P1 V86 区間・ISR 復帰・FULL | 「MUCOM と V86 の境界」の区間表と段5受入 |
| P1 PowerMac の計算中断 | 「MUCOM と V86 の境界」の両機種の入力・例外復帰と段4の先行条件 |
| P2 Timer B の係数・初回 LOAD・分周 | 「ひとつの音源の進め方」「未決と判断の相手」 |
| P2 枝の仕分け・公開 ABI・Driver::write | 「既存関数の仕分け」の段別移行表、「MUCOM と V86 の境界」 |
| P2 終了理由・DRAIN・HW の B 通知 | 「出力と終了」「MUCOM と V86 の境界」段4 HW、「取り込み単位と照合」 |
| P3 受入期待と観測場所 | 「取り込み単位と照合」の段別期待値・外部測定 |


## 直しの履歴 (2 回目)

| 指摘 | 直した節 |
|---|---|
| P1 ホスト PIT と OUT・ISR の順 | 「MUCOM と V86 の境界」の命令完了と途中刻みの再開、「取り込み単位と照合」段5の PIT 位相比較 |
| P1 ADPCM 終端の返却 | 「ひとつの音源の進め方」手順1–3、「取り込み単位と照合」段2・5の EOS/B と ack |
| P2 旧 API の利用者と公開時期 | 「既存関数の仕分け」の段1と段2〜5の一括切替、ADPCM の核・公開入口の検査 |
| P2 FM 更新と PCM 一致 | 「ひとつの音源の進め方」の144原振のキー評価、44.1 kHz の数値演算、同時 A 満了の期待列 |
