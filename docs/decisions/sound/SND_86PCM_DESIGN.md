# 86 PCM とドライバ内 ADPCM

> 出所: `~/os32-tmp/run/snd86-redo/DESIGN.final.md` (2026-12-21 の確定稿。末尾の「確定」節を本文に畳み、ソースの参照をパスと関数・マクロ・節の名前に直した)。§3〜§5 は並びだけ確定稿と違う (確定稿の §4 と §5 の前半が §3、§3 が §4、§5 の IRQ の順が §5)。ほかの節番号は確定稿と同じ。
> 状態: **受入待ち (2026-12-21)** — やり直しの段 R0 (この文書と [FIFO の確定票](../../design/drivers/sound/pcm86.md))・R1 (pcm86)・R2 (共有口と V86)・R3 (ADPCM と登録) は同じ候補。§12 の受入は未実施。保留の 3 件は [持越し台帳](../../tasks/DEFERRED_TESTS.md) (§15)。

## 0 前提と範囲
- シングルタスク・協調切替。前景は 1 本。並行・横取り・攻撃者・届かない一周・装置の故障への手当ては入れない (U71、[POLICY_DEV](../../POLICY_DEV.md) §10)。
- 動けばよい構成は NP21/W の SNDboard 04 (86)・14 (86 + ADPCM の RAM)・64 (86 + WSS、ADPCM の RAM あり)。08 (118) は退行なしだけ見る (ユーザー 2026-12-20「86とwssで動けば後はいい」)。
- 86 の FIFO の挙動は NP21/W rev108 の実装を正とする (§2、ユーザー 2026-12-20「テストはエミュレーターの86の実装を信じる扱い」)。実機の 86 は確かめない。
- 利用者から見える形: FM・SSG・リズム・ADPCM (262144 B) を持つ 1 つの OPNA (-73 相当、ユーザー 2026-12-20「86にソフトウェアでADPCMのつくりで。アプリ側からは73相当で見える形に」)。KAPI・mucom・CLI・設定は変えない。
- 利用者から見える制約は 1 つ: 86 しか無い機械では ADPCM と PCM を同時に使えない (FM だけの間は PCM を開ける)。

## 1 対象と公開の条件
- 対象は 0188h の OPNA で A460h の上位が安定して 4 の板だけ ([sys/dev/sound/fm/opn_probe.c](../../../sys/dev/sound/fm/opn_probe.c) の opn_probe_once)。実物の 73 (ID 2・3)・118 (ID 8)・ID 5・別ベース・UNKNOWN は入れない。
- FIFO を使う条件は、A468h ≠ FFh、かつ起動時に読んだ OPNA 0Eh の上位 2 bit が 11 (IRQ12)。どちらかが欠ければ pcm86 を登録しない。
- ADPCM の caps (SND2_CHF_ADPCM と adpcm_bytes = 262144) は次の順で決める ([sys/dev/sound/fm/opn_chip.c](../../../sys/dev/sound/fm/opn_chip.c) の chip_caps)。判定は起動時の 1 回。

|起動時の記録|ADPCM の実体|PCM の出口|
|---|---|---|
|adpcm_256k = 1 (実 RAM、opn_probe_ram の 9 点の書き読み)|実機の ADPCM のポート|取らない|
|adpcm_256k = 0 で 22050 Hz・S16LE・2ch の出口がある|fm.mod の中のソフト (補完)|86 が先、無ければ CS4231|
|出口が無い|ADPCM なし|—|

- NP21/W の 4 構成では 14・64 が 1 行目 (実 RAM)、04 が 2 行目 (86 の出口)。2 行目の「無ければ CS4231」と 3 行目に当たる構成は 4 構成に無い。
- FM の caps は登録の時に作って控え、PCM の登録が済んだ後に 1 回だけ作り直す (snd2_refresh_fm_caps)。照会のたびには作らない。空き状況は caps に入れない。

## 2 86 の FIFO の値 (NP21/W rev108)
手本 (N・F・O)・観測の台本・NP21/W の版は [FIFO の確定票](../../design/drivers/sound/pcm86.md)。コードの転記なし。

|port|使い方|NP21/W の値|
|---|---|---|
|A460|読値の bit0 を立てて拡張許可、bit1 は触らない。最後の解放で読値に戻す|—|
|A466|開始ごとに A0h を 1 回書く (書くまで無音)。停止で戻さない。bit6 = 空、bit7 = 満|満は 32768 B|
|A468|bit7 run、bit5 IRQ 許可、bit4 要求、bit3 reset、bit2..0 rate。reset は rate → rate\|08h → rate|code 0 = 44.2 kHz、2 = 22.07 kHz|
|A46A|IRQ 禁止の時は形式: (読値 AND 88h) OR 32h。IRQ 許可の時は閾値|閾値は (値 + 1) × 128 B|
|A46C|L 上・L 下・R 上・R 下の順に 1 byte ずつ|—|
|OPNA 0Eh|上位 2 bit が 11 なら IRQ12|FM のタイマも FIFO も IRQ12|

設計が頼る NP21/W の挙動 (どれも通常の操作で起きる):
1. 要求は残りが閾値を下へ通った時に立つ。ack は bit4 を 0 → 1。空のまま IRQ 許可を書くと要求が立ち、先入れでは消えない。
2. bit4 は、最後の A46C の書き込みから 8.14〜16.28 ms の間は読んでも 0 に見える (NP21/W の pcm86gen_intrq)。22050 Hz の補充の間隔 11.6 ms はこの中に入る。
3. IRQ 禁止 (bit5 = 0) にしても run が残っていれば、先に予約された最後の割込みが 1 回届く (NP21/W の pcm86_cb)。その時の bit4 は 0。
4. FM の 29h で IRQ を禁じてもタイマの満了で IRQ12 が出る。出る・出ないを決めるのは 27h の旗の許可。FIFO の要求が残っている間は線が下がらない。
5. 構成 14・64 は fmgen (USEFMGEN) の道を通る。ADPCM の読み出しの最初の値は、フォークの直し (np21w f4f6c40、adpcmreadbuf を 0 に) が入った版でだけ安定する。

決めた値: 閾値 06h (896 B = 224 frame)、1 回の補充 256 frame (1024 B)。補充が閾値より大きいので、空からでも 1 回の補充で閾値の上に出て、次の要求は下への通過で来る。

## 3 登録、線、共有

### 登録と既定
~~~c
/* sys/platform/pc98/kernel.c の platform_boot_machine — 起動の 1 回だけ。後から外す・読み直す道は作らない */
int snd_rc = fm_module_load();   /* probe → ID 4 なら 0Eh と RAM の 9 点 → attach */
if (!snd_rc && fm_boot_probe()->fifo_port && fm_boot_probe()->irq12)
    pcm86_module_load();         /* 名前 "PC-9801-86"、driver "pcm86"、PCM_OUT。DMA・CS4231 と独立 */
if (memory_boot_dma_available()) pcm_module_load();   /* CS4231 は今のまま */
snd2_refresh_fm_caps();          /* §1 の表を 1 回当てる */
soft_opna_register();
~~~
- 0Eh は FM の probe の直後に、部品から直に bank 0 の 07h を選んでから読む。後で測り直さない。
- 既定の PCM は 1 台。CS4231 があれば CS4231、無ければ 86 ([sys/hal/sound/snd2_reg.c](../../../sys/hal/sound/snd2_reg.c) の select_default、登録のたびに付け直す)。v1 (pcm_*) と全ソフトの OPNA は既定を使う。明示の dev はそのまま。
- ver の SND の行は登録順の名前と (default) ([sys/platform/pc98/ver_backend.c](../../../sys/platform/pc98/ver_backend.c) の pc98_ver_collect)。2 台で 52 文字に収める。OSRI の busy は「どの PCM でも流れがあれば真」(snd2_pcm_busy)。
- 補完の出口だけは既定と別に 86 を先に選ぶ ([sys/dev/sound/fm/fm_adpcm.c](../../../sys/dev/sound/fm/fm_adpcm.c) の fm_adpcm_output)。RAM の無い 86 + WSS の時に CS4231 をアプリの PCM に空けておくためで、NP21/W の 4 構成には無い。
- pcm86.mod の中身は pcm86_body.c・pcm86_hw.c・pcm86_io.c ([sys/dev/sound/pcm86/](../../../sys/dev/sound/pcm86/))。常駐に残るのは読み込みと登録 (pcm86_module.c の pcm86_module_load) と共有口だけ。

### 共有口: A460・FM のタイマ
- 使用数 0 → 1 の取得で毎回 ([sys/dev/sound/fm/fm_module.c](../../../sys/dev/sound/fm/fm_module.c) の take_board): A460 を控えて bit0 を立て、27h = 30h でタイマを止めて旗を消し、29h に OS32 の管理値 AND FCh を書く。V86 から帰ったかは覚えない。
- 最後の解放で A460 だけ戻す (drop_board)。29h は戻さない (native では D1:D0 が常に 0、管理値は書くたびに控える)。
- PCM の使用中に FM の quiet は A468 を書かない。PCM の側は FM を reset しない。

### 線 (IRQ12)
- 取得は IF=0 で「IRQ12 を mask → 動的な線として公開 → 登録」([sys/platform/pc98/irq_policy.c](../../../sys/platform/pc98/irq_policy.c) の platform_fm_irq12_claim)、準備が済んでから unmask (platform_fm_irq12_ready)。解放は「mask → 解除 → 公開を終える」(platform_fm_irq12_drop)。absent の判定 (V86 のソフト音源が見る) は変えない。
- IRQ12 の登録は pcm86_irq の 1 本。登録が 1 本の線は 1 巡で終える ([sys/kern/irq/irq_math.c](../../../sys/kern/irq/irq_math.c) の irq_dispatch_line、IRQ_SHARED_MIN_HANDLERS 本以上の線だけ 2 巡)。

## 4 部品の境目と状態の持ち主

|部品|置き場|持つ状態|書く文脈|
|---|---|---|---|
|常駐の共有口|sys/dev/sound/fm/fm_module.c|boot_probe (fifo_port・irq12・adpcm_256k)、board (pcm・irq_shadow)、saved_id (A460)、fifo_service|起動、前景 IF=0|
|線の取得|sys/platform/pc98/irq_policy.c|platform_fm_native (使用数)、pcm86_line、hold_mask|前景 IF=0|
|fm.mod の chip|opn_chip.c・fm_adpcm.c|timer_control・timer_flags (保存旗)、opn_chip (state・ram・stream・streaming・supplement)|前景 IF=0 と IRQ12|
|pcm86.mod|sys/dev/sound/pcm86/|sent (S)・rate・running・draining・left_q・right_q・ring・active|前景 (HAL のロック) と IRQ12|
|HAL|sys/hal/sound/ の snd2_*|Snd2Stream (render・source を含む)、既定の印|既存どおり|
|Rust|lib/os32_opna/src/adpcm_ffi.rs|AudioState・Ram の中身 (メモリは fm.mod が確保)|前景は irq_save の中、IRQ は render|

境目の口 (これ以外で部品をまたがない):
~~~c
/* 常駐 sys/dev/sound/fm/fm_module.h — FM と 86 PCM が A460・FM タイマ・IRQ12 を分け合う口 */
struct fm_shared { int (*take)(void); void (*drop)(void); u8 pcm, irq_shadow; };
int  fm_pcm86_open(int (*service)(int no_timer)); /* IRQ12 を mask のまま取る。線を取れなければ BUSY */
void fm_pcm86_ready(void);                         /* 旗を回収してから unmask */
void fm_pcm86_close(void);                         /* mask → 登録解除 → 最後の解放なら A460 を戻す */
/* fm.mod が常駐へ出す口 (FmModuleApi の末尾 2 本、FM_MODULE_OPS_VERSION 6) */
int (*initialize_board)(u8 shadow);  /* 27h = 30h、29h = shadow AND FCh */
int (*collect_timers)(void);         /* IF=0。旗を保存旗へ移して実機の旗を消す。旗があれば 1 */
/* sys/platform/pc98/platform_fm_probe.h */
int  platform_fm_irq12_claim(irq_handler_fn handler);
void platform_fm_irq12_ready(void);
void platform_fm_irq12_drop(irq_handler_fn handler);
/* HAL (sys/hal/sound/snd2_int.h) — 中で合成する流れと、起動時の caps の作り直し */
typedef void (*Snd2Render)(void *source, short *lr, unsigned frames);
int  snd2_source_open(u32 dev, Snd2Render render, void *source, u32 *id); /* 22050・256/1・音量最大 */
void snd2_source_abort(u32 id);
void snd2_refresh_fm_caps(void);
int  snd2_pcm_busy(void);            /* 宣言は sys/include/av_contract.h */
/* Rust → C (lib/os32_opna/opna_kernel.h)。reg は 100h + bank 1 の番地 */
unsigned opna_b_size(void);
void opna_b_init(void *state, unsigned char *ram);
void opna_b_reset(void *state);
void opna_b_write(void *state, unsigned reg, unsigned char value);
unsigned char opna_b_read(void *state, unsigned reg);
unsigned char opna_b_status(void *state, unsigned char timers);
void opna_b_render(void *state, short *lr, unsigned frames);
~~~

## 5 IRQ12 の順と保存旗
IRQ の順 (この順が契約):
~~~c
static int pcm86_irq(unsigned line, void *arg)      /* 常駐 fm_module.c */
{
    int timers = candidate.collect_timers();        /* 1. FM の旗を保存旗へ移し、線を下げる */
    int rc = fifo_service(!timers);                 /* 2. 旗が無い IRQ12 は FIFO の要求 (§2 の 2) */
    if (rc != IRQ_NONE) candidate.collect_timers(); /* 3. 補充の間に立った旗を拾い、次の縁を残す */
    return rc == IRQ_NONE && timers ? IRQ_HANDLED : rc;
}
~~~
- unmask の前の旗の回収は fm_pcm86_ready の 1 回 (IF=0、unmask の直前)。
- 保存旗: status のタイマの bit (bank 0 と、bank 1 の合成に渡す下位 2 bit) に OR して返す。読んでも消さない。前景が 27h に D5:D4 を書いた時にその分だけ消す。quiet・reset・close で実機と保存旗を両方消す。
- 前景のレジスタの番地 → データの 1 組、27h の書き込みと保存旗の消去、status の読みと保存旗の読みは、それぞれ 1 つの irq_save の中。
- FM だけを使う間 (IRQ12 を登録していない間) の振る舞いは今までと同じ。
- 補充の間に立った旗を 3 が消すと、次の IRQ12 は旗なしになり 1 回早く補充する。FIFO は 896 + 1024 B 前後に収まるので何もしない。
- FIFO の要求とタイマが PIC の 1 回の受け付けに重なり 1 回補充が抜けた時も何もしない (次のタイマの IRQ で要求が見える)。

## 6 pcm86 backend
SndBackend は CS4231 と同じ型 ([sys/dev/sound/pcm86/pcm86_hw.c](../../../sys/dev/sound/pcm86/pcm86_hw.c) の pcm86_backend)。公開 ABI は変えない。tick は持たない (補充は IRQ12 だけ)。

|口|契約|
|---|---|
|caps|S16LE・2ch、44100 と 22050、ring 4096、period 256〜2048、volume_steps 100|
|hw_open|ring 16 KiB を取り fm_pcm86_open。失敗は ring を返して戻り値をそのまま返す (確保の失敗は NOSPC)|
|hw_start|下の開始の列|
|hw_pos|(S + 4096 − 256) mod 4096。最後に送った 256 frame を次の補充まで守る。補充も ack もしない|
|hw_ack|0 を返すだけ。HAL は呼ばない (登録の時に口が NULL でない事だけ見る)|
|hw_stop(1)|IRQ を禁じるだけで run は保つ (IF=0 で呼ばれる)|
|hw_stop(0)|reset (resync の時)|
|hw_release|止めた後なら A466 bit6 (空) を待ってから reset、共有口と ring を返す (IF=1、待ちは最大 512 frame = 約 23 ms)|
|hw_volume|左右別、q = vol × 65536 / 100 を変更の時だけ計算。100 は素通し、他は (x × q) >> 16。101 以上は HAL が INVAL|

~~~c
/* 開始: 停止・IRQ 禁止のまま */
pcm86_prepare(rate);    /* reset → A0h → 32h → |10h → |30h → 06h
                           (A468 の reset、A466 = A0h、A46A の形式 32h、A468 = rate|10h・rate|30h、A46A の閾値 06h) */
sent = 0; push(); push();          /* ring の区間 0・1 を先入れ。S = 512 */
pcm86_run(rate);                   /* A468 = rate|B0h、直後に ack を 1 回 (§2 の 1 の見かけの要求を消す) */
running = 1; fm_pcm86_ready();     /* 旗の回収 → IRQ12 を unmask */
/* 戻った HAL の start_hw が hw_pos と snd2_seg_observe を 1 回 (位置 256 で区間 0 を精算) */

/* IRQ12 (§5 の 2 から)。no_timer の時は A468 を読まない */
static int service(int no_timer)
{
    if (draining && no_timer) return IRQ_HANDLED;   /* §2 の 3: 止めた後の最後の 1 回。補充も位置も触らない */
    if (!running || !(no_timer || pcm86_requested())) return IRQ_NONE;
    push();                        /* ring の S から 256 frame を PIO、S += 256 (mod 4096) */
    pcm86_ack(rate);               /* 補充の後に 1 回 */
    snd2_advance(active->dev);     /* 位置 S − 256 を見せ、HAL が精算と次の区間の補充 (ADPCM はここで合成) */
    return IRQ_HANDLED;
}
~~~
- period は 256・512・1024・2048、lead は 1〜4096/period − 1。v1 の 2048、全ソフトの 256/7、補完の 256/1 が同じ道を通る。
- DRAIN の間も同じ補充を続け、played == written で HAL が閉じる。その後は hw_stop(1) → hw_release。abort・回収も同じ出口 (空を待つ)。
- draining は IRQ12 の登録を外した後に下ろす。

## 7 HAL の変更 (共通、PowerMac は口だけ)
- start_hw ([sys/hal/sound/snd2_stream.c](../../../sys/hal/sound/snd2_stream.c)): 開始が成功した直後に位置を 1 回観測する (86 の先入れ 2 区間を無音にしない。CS4231 は位置 0 付近で何も起きない)。
- 開始していない流れの DRAIN: 始める時に状態を DRAIN で始める (1 frame だけ書いて閉じる v1 の短い音で underrun を数えない)。
- 中で合成する流れ: render を持つ流れは、区間を埋める時に「次のまだ作っていない 1 period」だけを advance のロックの下で合成して publish する。
- chip の open ([sys/hal/sound/snd2_chip.c](../../../sys/hal/sound/snd2_chip.c) の acquire): backend が NOSPC を返したら READY のまま NOSPC を返す (他の負は今までどおり FAULTED)。
- chip の write (snd2_chip_write): backend の負の戻りはそのまま返し、FAULTED にしない。0 以上で件数と違う時だけ FAULTED。
- 登録 (snd2_register): 既定の印は登録のたびに §3 の決まりで付け直す。

## 8 ドライバ内の ADPCM (補完の時だけ)
- open (fm_adpcm.c の fm_adpcm_open): 共有口を取る → 状態 (Rust が大きさを返す、ページ単位、0 埋め) と RAM 262144 B を確保 → opna_b_init → quiet。確保の失敗は NOSPC。
- quiet (fm_adpcm_quiet): 流れがあれば ABORT で閉じて出口を返し、opna_b_reset (RAM は保つ)、実 FM の消音。reset・close・持ち主の回収は quiet を先に通る。
- close (fm_adpcm_close): 状態と RAM を返す → 共有口を返す。流れの処理は書かない。

~~~c
/* opn_chip.c の chip_write (前景の syscall だけ)。全件の検査の後、元の順で */
for (each w) {
    if (c->state && w.bank == 1 && w.reg <= 0x10) {          /* ADPCM の番地は実機へ漏らさない */
        if (w.reg == 0 && (w.val & 0x80) && !c->streaming) {  /* 流れが無い時の START = 出口を取る時 */
            rc = fm_adpcm_prepare(c);    /* snd2_source_open(86 が先・無ければ CS4231, opna_b_render, state) */
            if (rc < 0) return rc;       /* BUSY (PCM が使用中)・NOSPC。chip は READY のまま */
            start = 1;
        }
        irq_save(); opna_b_write(c->state, 0x100 + w.reg, w.val); irq_restore();
        continue;
    }
    実機へ書く;   /* 0Eh・0Fh は捨てる、07h は I/O の向きを保つ、29h は D1:D0 = 0 にして irq_shadow に控える */
}
if (start) snd2_stream_start(c->stream);   /* 列を全部当ててから先頭の 256 frame を作って始める */
return n;
~~~
- 取る契機は 00h の bit7 (START) だけ。00h = 21h・60h、02h〜10h、upload の 08h は状態にだけ通す (mucom は空の ADPCM パートでも毎 tick 00h = 21h を書く)。
- 流れは最初の START から quiet まで、鳴っていない間も無音を合成して流し続ける。STOP・自然終了では何もしない。再生中の次の START は合成の状態を変えるだけで、次のまだ作っていない区間から効く。
- 合成は常に 22050 Hz。利得・pan・level は全ソフト版と同じ Rust の計算、PCM の音量は最大。
- chip_read: what=1 の bank 1 は実機の busy (bit7) を残し、保存旗込みのタイマ下位 2 bit を渡して opna_b_status の値を返す。what=2 の bank 1 の 00h〜10h は opna_b_read (108h だけ値、他は 0)。
- bank 1 の status は BRDY・EOS・再生 bit を Rust の状態から合成する。実機の ADPCM の状態は混ぜない。
- 前景からの opna_b_write・read・status は 1 回ごとに irq_save で囲む (IRQ の render と直列にする)。
- Rust へ渡すのは 100h〜110h だけ ([lib/os32_opna/src/adpcm_ffi.rs](../../../lib/os32_opna/src/adpcm_ffi.rs) の opna_b_write)。それ以外の番地は実機へ出すだけ。

## 9 V86 との排他
- [sys/platform/pc98/legacy/v86.c](../../../sys/platform/pc98/legacy/v86.c) の v86_boot_prepare は、native が使用中 (platform_fm_native ≠ 0) なら BUSY。KAPI の selftest・disktest の入口 ([sys/platform/pc98/legacy/v86_call.c](../../../sys/platform/pc98/legacy/v86_call.c) の v86_call_dispatch) も native が使用中なら BUSY。
- V86 の排他の検査はこの 2 か所だけ。native が使用中に v86s_begin を直に呼ぶと NOSYS になる (FM のある機械では IRQ12 が released にならず、v86_sound_candidate が 0 を返すため)。
- V86 の出入りの消音 (ssg_v86_all_off・fm_all_off) は native の取得をしない (取ると次の V86 が BUSY になる)。
- 0Eh と index・29h は V86 の後に読み直さない・戻さない (§3 の取得が毎回書き直す)。

## 10 アプリと設定
- mucom・CLI・machcfg の設定 (none・soft・hw・auto) は変えない。補完の caps で既存の hw の道がそのまま通る。
- 全ソフトの OPNA は既定の PCM の 22050・S16LE・2ch を使う。条件に合わなければ NOSYS。
- START の BUSY は負の戻りで mucom に届き、「playback failed (play 番号)」になる。chip は READY のままで、PCM を閉じた後にやり直せる。
- PowerMac は同じコマンド・設定・文言。機種名での分岐は足さない。

## 11 試験と変異

|検査|見る物 (期待の出所はこの設計と [pcm86.md](../../design/drivers/sound/pcm86.md))|変異|
|---|---|---|
|pcm86_fifo|実 HAL と backend を §2 の FIFO の模型で: 両 rate の先入れ、bit4 = 0 の補充、空からの次の IRQ、位置と折返し、左右の音量 0/50/100/101、underrun、末尾 1 frame と未開始 1 frame の DRAIN、空待ち、止めた後の IRQ、v1 と全ソフト、補完の出口・FM だけの共存・再生中の START・回収・73 の除外|lost_position、skip_empty、threshold_at_refill、idle_drain_run、ignore_no_timer、ignore_tail_irq、steal_bank、stale_fm_caps、reopen_on_start|
|irq12_delivery|実スタブで両取得順、FIFO の維持、旗あり・旗なしの補充、FM だけの IRQ が 1 巡、V86 の後の native|stop_owned_fifo、native_as_absent、repeat_single_irq、v86_native_acquire|
|pcm_default|既定の選択と SND の行|prefer_fifo|
|pcm_boot_order|DMA 無しでも 86 を登録|pcm86_requires_dma|
|opna_adpcm_ffi|C ABI で全ソフト版と 22050 Hz のバイト一致|double_delta_n|
|fm_probe (週次)|RAM の 9 点、118 に FIFO を付けない、FM の quiet の FIFO 停止|ram_id_only、118_fifo、keep_pcm86_running|

- 足さない: 確保の失敗・busy 待ち切れの注入、部品の読み直し、V86 の割り込みを模型で挟む IRQ 保護の試験、BRDY・EOS の細目、NP21/W の時間の模型。
- 関門は変更の入力に当たる検査と --mutate、層の 4 本、両機種の make all。

## 12 受入 (pc98emu、利用者の入口から)
- 04・14・64・08 を冷起動し、ID・IRQ・RAM の記録・caps・既定・ver の SND の行、sampl1・2・3 と sampl1h、Esc の後の再演奏を採る。基準と候補を snd_matrix の 24 行で比べ、退行 0。
- 04: 単一 OPNA + 86 の出口。14: 実 RAM。64: 実 RAM (14 と同じ道)、アプリの PCM は CS4231。08: 今までどおり。
- 22050 Hz の単体の流れが完走する。曲の開始・停止で unclaimed IRQ12 と irq_unexpected が増えない。underrun 0。
- 86 だけの機械: FM だけの間は PCM を開ける、ADPCM の START の後は BUSY、閉じた後は開ける。
- v86 を 2 回続けて起動し、その後 mucom が鳴る。
- 04 と 64 の同時発音の録音を残す (§15 の釣り合いをユーザーが聴いて決める)。
- NP21/W は §2 の 5 の直しが入った版で回し、版を記録に残す。NP21/W の時間は合否の根拠にしない。

## 13 像の大きさ (86 の段の前後の実測、189ce3a → 067c3cf)
- vmkernel.lz4 537,049 → 538,540 B (+1,491)、fm.mod 9,173 → 15,221 B (+6,048)、pcm86.mod 5,268 B (新)、mucom 0、PowerMac は共通 HAL の分だけ。
- 再生中だけ使う物: ring 16 KiB、ADPCM の RAM 256 KiB、Rust の状態 (FIFO 65536 B を含む) と HAL の staging。
- やり直し (R1〜R3) の後は測っていない (削るだけで、部品のページ数は変わらない見込み)。

## 14 しない事
- 86 の tick、部品を外させない参照、FM の解除の拒否と外す順、caps の照会ごとの再計算、既定が変わった時の暗黙の流れの保持、underrun を chip の fault に伝える道、44100 Hz の合成と換算、発音差・IF=0 の最長・IRQ0 の遅れの計測、STOP ごとの drain、29h の復元、V86 の帰りの記憶、時刻による補充。
- 実機の 86 での確かめ、ADPCM の RAM の検出の待ち延長・再試行 (NP21/W の側を直した)。

## 15 未決と保留
- FM と ADPCM の釣り合いは今の利得と PCM 100 のまま (ユーザー 2026-12-22 に受入の録音 2 本を聴いて「たぶん、大丈夫。」。どの音が ADPCM かは聴き分けていない — sampl1 では低い太鼓とスネア)。直す時は補完の出力の飽和の直前の 1 か所だけ。64 の sampl1 の録音の clip (依頼 395 で 47、原因は未確認) も同じ録音で見る。
- 保留 (ユーザー 2026-12-21「86の件はとりあえず置いておいて」、この設計の範囲の外): Mate-X 単体の PCM・PC-9801-14 の fm rc=10 は `docs/tasks/v3/V3_PLAN.md` §9 の SND86-MATEX-PCM・SND86-14-FM-RC10。再生失敗の理由の表示 (SND86-FAIL-REASON) は MUCOM-SLOT で実装。
