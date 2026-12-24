# GUI の操作音と起動音を FM 音源で鳴らす

> 状態: **現行 (2026-12-24)** — 段 E1〜E3 は main 5b34996ac、NP21/W で合格 (req437)。残りは Ra266 の耳と PowerMac。M の決定も反映済み。ユーザーの返事待ちは無い。段の状態は計画 V3_PLAN §5 が持つ。
> 出所: fable が起草し、Opus と sol がレビューした。確定 2026-12-24。

**何を作る物か**
1. 出所は V3_PLAN「FM 音源の効果音 (GUI の操作音・起動音)」とユーザー 2026-12-24「操作音や起動音」(DECISIONS U114)。曲に重ねる仕組みは対象外。
2. 鳴らすのは gshell (新設 `userland/gshell/src/se.rs`)。音は「音色 + 音程 + 何 tick 目か」の小さな表で、FM1〜3 へのレジスタ書き込みの列になる。chip が空いている時だけ開き、鳴っている間 (0.08〜1.6 秒) だけ持ち、過ぎたら閉じる。ほかのアプリが持っていれば黙って飛ばす。
3. 時計は 100 Hz の tick。減衰は FM のエンベロープに任せ、key off の段も Timer も使わない。カーネルに足すのは設定の鍵の名前 1 つ (約 10 B) で、HAL・部品・KAPI の版・libos32snd・mucom は変えない。

## 0. 実物の確認と、PACK・計画との食い違い
| # | PACK・計画 | 実物 | 扱い |
|---|---|---|---|
| K1 | 「chip が空いている時だけ開いて鳴らす」(どこからでも開ける前提) | gshell がアプリの gui_call の中で走る間、持ち主の番号はアプリの ID (gui.c、lib.rs)。chip の持ち主はその番号 (snd2_chip.c) で、同じ番号の開き直しは通る — そこで開くと、アプリが鳴らしている chip に書けてしまう。アプリが 1 本の間 gshell は top-level に戻らない (multiapp.rs) | chip の口は top-level (owner 1) だけで呼ぶ。入口は番号を覚えるだけにし、設定の保存と同じ型 (settings.rs、multiapp.rs) でアプリに譲らせる |
| K2 | 「鳴り終わったら返す」 | 実チップの close は消音してから返す (snd2_chip.c → opn_chip.c が全 key off と TL 最大)。ソフトの普通の close は残りを流し切るまで待つ (soft_opna_run.c) | 音ごとに「持つ時間」を表に持つ。過ぎたら、実チップは close、ソフトは reset → close (play.c と同じ道、待たない) |
| K3 | 「部品の読み込みを操作音のたびに払わない」 | opna.mod (166,080 B) は 1 度読めば載ったまま (opna_module.c)。毎回払うのは、状態 18 ページと ADPCM 64 ページの確保と 0 埋め (soft_opna.c)、rhythm.pak 12,528 B の読み、流れを開く | 毎回開く。所要は §8 の M で測る |
| K4 | 「開いたままにする」との折り合い | ソフト OPNA は 1 本だけの PCM の流れを持つ (soft_opna.c、snd2_caps.c)。持つ間は PCM のアプリも BUSY で、無音でも合成を回し続ける事になる | 開いたままにしない |
| K5 | PACK「system.cfg の鍵」 | 読み書きできる鍵はカーネルの表に在る物だけ (lib/bootjson.c、sysconfig.c) | 表に UISND を 0・1 の鍵として足す (の並び) |
| K6 | V3_PLAN「PCM だけの機械では fmgen で作った PCM」、昔の起動音 | Pentium 以上で 22.05 kHz の PCM が在れば、ソフト OPNA がその場で鳴らす (pc98/machcfg.c、soft_opna.c)。昔のカーネルの起動音は R0 で消えた (AV0_V90_ADDENDUM:110、AV_HAL_DESIGN:858) | 作り置きの PCM は Pentium 未満だけの話で、後の段。起動音はカーネルに戻さず gshell に置く |

確かめて合っていた事: gshell は libos32snd を結んでおらず、KAPI を直に呼ぶ (Rust の口は kapi_generated.rs)。soft_opna の登録は PC-98 だけ (pc98/kernel.c)、PowerMac は S6 で足す (PPC_SOUND_DESIGN:180)。opna.mod・fm.mod は起動 FD に無く (packages.yaml:119-122)、gshell は GUI の荷物 (deploy.yaml:132-133)。実チップの open が普段失敗するのは BUSY と、86 で ADPCM の RAM を補う構成の確保の失敗 NOSPC (fm_adpcm.c) で、どちらも装置を故障にしない (snd2_chip.c)。

## 1. 誰が・いつ鳴らすか
- **gshell が鳴らす**。別のコマンドにしない (前景 1 本なので、起動すると GUI が止まる)。カーネルにも置かない (K6、ユーザー「カーネルに直にミキサーを実装するのは反対です。」)。
- **起動音は GUI のデスクトップが出た時**。電源投入で GUI に入る時 (pc98/kernel.c の GUI=1) も、CUI から `os32gui` で入る時も同じ 1 か所。CUI の起動では鳴らさない (未決 B)。
- 鳴らさない物: ファイル選択・1 行入力・Settings (open_wm を直に呼ぶ: modal.rs)、アプリの窓の中のボタン (gshell を通らない)。キーボードだけの操作は同じ関数を通るので同じに鳴る。

| 番号 | いつ | 入口 (既存) | 音 (段の tick) | ソフトの機械 |
|---|---|---|---|---|
| SE_START 1 | デスクトップが出た時 | lib.rs run_standalone の頭 | ベルで ド 0・ミ 12・ソ 24 | 鳴る |
| SE_NOTICE 2 | OK だけのダイアログが開いた時 (お知らせ・エラー) | modal.rs open (アプリの依頼)、open_wm_message (gshell 自身)。buttons が GUI_MODAL_OK (proto.rs) | ベルで ラ 0 | 鳴る |
| SE_ASK 3 | 選ばせるダイアログが開いた時 | 同じ 2 か所。buttons が OK_CANCEL・YES_NO・YES_NO_CANCEL (proto.rs) | ベルで ミ 0・ラ 10 | 鳴る |
| SE_MENU 4 | メニューが開いた時 (Start・Programs・右クリック・窓のメニュー) | startmenu.rs set_open | クリックで 高いド 0 | 鳴らす (M の結果、2026-12-24) |

## 2. se.rs の口 (全部 新設)
覚える要求は 1 つで、後から来た物が勝つ。起動音だけは先勝ち (起動の時のお知らせと重なっても起動音が残る)。待ち行列・優先度・期限は作らない。pick_poll (multiapp.rs) には足さない — 足すと、鳴っている間ポーリングのアプリ (端末の sh) が止まる。
```rust
pub trait Chip {                             // 製品の実装は KAPI 7 本 + get_tick、試験は書き込みを記録する偽物
    fn now(&mut self) -> u32;                // get_tick (100 Hz、memmap.h)
    fn pick(&mut self) -> Option<(u32, bool)>;   // 装置探し (§4)。(dev, ソフトか)。snd2_dev_count・snd2_dev_info
    fn open(&mut self, dev: u32) -> Result<u32, i32>;  fn write(&mut self, h: u32, w: &[SND2_RegW]) -> i32;  // av.rs
    fn run(&mut self, h: u32) -> i32;  fn reset(&mut self, h: u32);  fn close(&mut self, h: u32);
}
pub fn set_on(c: &mut impl Chip, on: bool);  // top-level だけ。切にした時は stop も行う
pub fn request(id: u8);    // どの文脈からでも。番号を覚えるだけ (KAPI を呼ばない)。切の時と、起動音が待ち・鳴っている間は何もしない
pub fn pending() -> bool;                    // 要求が在る、または chip を持っている
pub fn step(c: &mut impl Chip);              // top-level だけ (§3)
pub fn stop(c: &mut impl Chip);              // top-level だけ。持っていれば閉じる (実チップ close、ソフト reset → close)。要求も捨てる
```
| 呼ぶ場所 (既存) | 足す物 |
|---|---|
| lib.rs (settings::load の次) / run_standalone の頭 | UISND を読んで set_on / request(SE_START) |
| lib.rs (settings::consume の次、top-level の 1 周) | 全画面の子が居る (fullscreen.rs active) なら stop、居なければ step |
| lib.rs (exec_start の前。Start・Run…・起動要求表・全画面の全部がここを通る)、switch_cui の頭、shutdown の頭 | stop |
| multiapp.rs should_park の (a) / modal.rs・:651 (開けた後)、startmenu.rs | `\|\| crate::se::pending()` / request |

## 3. 時計と鳴り終わり (step の中身)
1. 持っている時は、まず終わりを見る: now − 始め ≥ 持つ時間 (ソフトは +10 tick) なら閉じて、この音を終える。
2. 要求が在る時: 番号を取り出す。ソフトでも全 4 音を鳴らす。持っていなければ pick → open。装置が無い・open の失敗 (BUSY・NOSYS・NOSPC) なら、捨てて戻る (黙って飛ばし、再試行しない)。持っていれば (入れ替え) 開き直さず、28h に 3 声の key off を書く。続けて 1 回の write で 2Dh・使う声の音色・0 tick 目の段を書き (100 個未満。上限は 256: snd2_chip.c)、ソフトなら run を 1 回。**その後で** 始め = now() と読む。
3. それ以外の周で持っている時: 期限 (段の tick。ソフトで新しく開いた音だけ 9 tick 早く。入れ替えた音は早めない — 0 tick 目の段も作り置きの後ろに付いて同じだけ遅れるため) を過ぎた段が在れば、**最後の 1 つだけ**書く (A4h → A0h → 28h に F0h + 声)。ソフトは、段を書いたかどうかに関わらず、持っている間の毎周 run を 1 回。どの周でも write・run が負なら stop。
- key on のあと自分で消える音色 (§5) にするので、1 音は書き込み 1 回で済み、Timer A/B・IRQ・新しい時計は使わない。待ちは無く、重いのはソフトの open と最初の run だけ (§8 の M で測る)。
- **ソフトの遅れ**: run は空き (2048 フレーム = 93 ms: snd2_caps.c、soft_opna.c) を全部埋める (soft_opna_run.c) ので、後から書いた key on は約 9 tick 後に鳴る。2 段目以降を 9 tick 早く書けば、どの機械でも段の間隔が同じに聞こえる。reset は鳴り残しを捨てる (soft_opna_run.c) ので、持つ時間に 10 tick 足して鳴り切ってから閉じる。入れ替えの時は前の音の作り置きが先に鳴り、新しい音は約 0.09 秒遅れる (受け入れる)。
- **アプリが居る時**: gui_call の中では request だけ。pending() が真の間、アプリは次の OP_WAIT で top-level に譲る (handler.rs → multiapp.rs maybe_park → should_park)。譲る回数は「持つ時間」で頭打ち。OP_WAIT を呼ばない忙しいアプリの間は鳴らず、戻った時に 1 回だけ遅れて鳴る。
- **BUSY との折り合い**: (a) アプリを起動する前に必ず閉じる。(b) CUI へ切り替える前・停止の前に閉じる — owner 1 は CUI のシェルと同じ番号で、閉じ忘れると CUI のコマンドが BUSY になる。(c) **仕様**: 動いているアプリが、gshell の音の持つ時間 (0.08〜0.55 秒) の間に自分で chip か PCM を開くと BUSY になる (起動音は 1.6 秒まで)。塞ぐ仕組みは作らない。逆に、アプリが chip (ソフトの機械では PCM も) を使っている間は、操作音は全部黙る。曲は 1 バイトも乱れない。

## 4. 機械ごと
装置探し (pick) は play.c と同じ規則: 装置を数え (kapi_snd2_chip.c)、snd.fm=none (machcfg_root.c) なら無し。実チップ (種類が FM で SOFT_CPU の印が無い) が在ればそれ 1 つ、無ければソフト (snd.fm=hw なら使わない)。実チップが BUSY の時にソフトへは回らない。OPN と OPNA は見分けず、同じ列を書く — YM2203 に B4h〜B6h は無く、今の libos32snd も OPN へ落とす時に B4h を捨てずに通している (chip.c が捨てるのは bank 1・10h〜1Dh・29h)。鳴らない機械では、request が 1 バイト書き、step が装置を数えて捨てるだけ。「切」なら request が何もせず、KAPI を 1 本も呼ばない。

| 機械 | 出口 | 鳴るか | 増える物 |
|---|---|---|---|
| 86・73 (YM2608)、86 と WSS の両方 | 実チップ (fm.mod) | 鳴る。遅れなし。PCM のアプリと同時でも鳴る | 無し (86 で ADPCM の RAM を補う構成は、持つ間だけ 256 KiB と状態) |
| 26K (YM2203、FM 3 声) | 実チップ | 鳴る (同じ列) | 無し |
| WSS だけ・Pentium 以上 (Ra266) | ソフト OPNA | 鳴る (メニューの音も)。遅れは open の所要 + 1 周期 12 ms | 最初の音から opna.mod が載ったまま (約 172 KiB)。持つ間だけ 98 ページ (392 KiB) と合成の CPU |
| WSS だけ・Pentium 未満、音源なし、snd.fm=none | 無い (部品を読む前に NOSYS: soft_opna.c) | 鳴らない | 無し (作り置きの PCM は後の段) |
| PowerMac | S6 までは FM の装置が無い | S6 の後、同じコードと同じ手順で鳴る | S6 の後は WSS だけの行と同じ |

## 5. 音のデータ
- 置き場は se.rs の const の表 (100 バイト台)。ファイルにしない。差し替えの口は作らない。数字は OS32 で書く自作 (MIT)。MUCOM88 の voice.dat と核 (CC BY-NC-SA、U38)・ほかの製品の音色は使わず、起動音は特定の製品の音を写さない (TASK_PPC_SPLASH:20)。
- 音程は式から: fnum = f × 2^20 × 144 ÷ 7,987,200 ÷ 2^(block−1)。block 4 で ド 618・ミ 779・ソ 926・ラ 1040。使うのは block 5 の ド・ミ・ソ・ラ と block 6 の ド。OPN (3.9936 MHz) でも同じ値。
- 書くのは bank 0 の FM1〜3 だけ: 2Dh、1 声 30 個の音色 (30h〜9Eh の 7 系 × 4、B0h、B4h = C0h)、A4h・A0h、28h。SSG・RHYTHM・ADPCM・Timer・bank 1 は使わない。
- **条件: 閉じる時に搬送波が −48 dB 以下**。SL を最大 (−93 dB) にして DR 1 本で落とす。傾き (dB/秒) = 1733.3 × (4 + r mod 4) ÷ 8 ÷ 2^(11 − r÷4)、r = 2 × DR + block÷2 (KS = 0。EG は標本 3 つに 1 回、0.09375 dB 刻み)。式は整数で検査に入れる (mdB で)。

| 音 | 搬送波の DR | r | 傾き | 最後の段 + 48 dB 落ちる時間 | 持つ時間 (tick) |
|---|---|---|---|---|---|
| SE_START | 12 (0Ch) | 26 | 40.6 dB/秒 | 0.24 + 1.18 = 1.42 秒 | 150 |
| SE_NOTICE / SE_ASK | 16 (10h) | 34 | 162.5 dB/秒 | 0.30 秒 / 0.10 + 0.30 = 0.40 秒 | 35 / 45 |
| SE_MENU | 21 (15h) | 45 | 1083 dB/秒 | 0.044 秒 | 8 |

- 音色 (起点の値。並びは +0・+4・+8・+C、ALG 4 で搬送波は +8 と +C。共通: 50h = 1F ×4、70h = 00 ×4、90h = 00 ×4、60h の搬送波は上の表の DR)。ベル: 30h = 03 07 01 02、40h = 28 32 0C 14、60h の変調 = 0E 12、80h = F8 ×4、B0h = 1C。クリック: 30h = 01 05 02 04、40h = 20 28 0C 18、60h の変調 = 18 1A、80h = FA ×4、B0h = 04。
- 「入」の大きさは搬送波の TL の 1 つだけ。耳で直してよいのは 30h・40h と変調の DR。搬送波の DR と持つ時間は、上の条件の式ごと直す。

## 6. 設定
- 置き場: /etc/system.cfg の鍵 `UISND` (0 切・1 入)。GUI などと同じ 0・1 の鍵で (lib/bootjson.c)、カーネルが 0・1 以外の書き込みを断る。gshell は bootcfg_get (boot.rs と同じ口) で読み、"0"・"1" 以外と鍵なしは既定の入 (§10 A) にする。settings.db の無い機械でも効く。
- 画面: Start → Settings… の今の 1 枚に 7 行目「操作音 : 入 / 切」を足す (modal.rs SET_ROWS を 7 に、set_bump、settings_row_text に bool 1 つ。幅の計算 は 2 値のまま通る。高さは 252 で 640×400 に収まる)。
- 保存: OK の時は予約だけ (modal.rs、LANG と同じく on_ok の前)。予約は settings::pending() (settings.rs) に含め、top-level の consume_boot で bootcfg_save。書けたら set_on (切なら鳴っている音も止まる)、書けなければ今の通知。

## 7. 大きさと触るファイル
| ファイル | 中身 | 大きさ・行 |
|---|---|---|
| lib/bootjson.c | 鍵の名前 UISND を 0・1 の並びに足す | 1 行。カーネル (常駐・起動 FD・MINIMAL、両機種) が約 10 B 増える。KAPI の版 (v109)・部品の番号は不変 |
| userland/gshell/src/se.rs (新設) | 表・口・Chip の製品の実装・`#[cfg(test)]` | 約 280 行。gshell.bin (330,976 B、GUI の荷物) が約 +2.5 KB (見積もり) |
| lib.rs・multiapp.rs・startmenu.rs・modal.rs・settings.rs・boot.rs、assets/i18n/en.po・ja.po (app:gshell) | §2 の呼び出し、Settings の行、保存の予約と枝、UISND の読み書き、文言「操作音 : 」「入」「切」 | 約 90 行 |
| userland/diag/snd2_test.c (診断の荷物: deploy.yaml:456) | mode `chipopen N` (新設): ソフトの装置を「開く → 1 音書く → run 1 回 → reset → close」N 回。計時は入れない | 約 30 行 |
| tests/support/fixtures/gfx2/wm_gx.rs、fixtures/bootcfg/main.c、tests/registry.toml、新しい検査の台本 | 偽の KAPI に snd2 の 7 本、UISND の 0・1・2、検査 gshell_se | 約 90 行 |
| 文書 | V3_PLAN、KAPI_SPEC と 07_shell の鍵の一覧、[gshell の操作音と起動音](../../design/userland/gshell/src/se.md) | — |

## 8. 段・検査・変異
各段で両機種の make all と層の検査 (gshell は PowerMac でも組む: build/ppc-user.mk)。回す登録検査は os32-touched-checks で引く — userland/gshell/src を入力に持つ gfx2_wm_* 6 本、gfx2_session_handoff、gfx2_gf_user_mode、bootcfg、input_work_context (週次)、assets/i18n を読む物。mucom・opna・fm のソースと検査には触らない。E1 と E2 は同じファイルなので並べない。M は E2 と並べられる。

| 段 | 中身 (半日〜1 日) | 見える変化 | 検査 | 変異 |
|---|---|---|---|---|
| E1 | se.rs、top-level の結び (step・stop・起動音・全画面)、snd2_test の chipopen。UISND は読まず「切」 | 無し | 新 gshell_se (L1、ホスト、偽の Chip、試験の中で set_on(true)): §3 の 1〜3、起動音の先勝ち、ソフトの 9・10 tick と、入れ替えた音の段の間隔が 10 tick のままな事、4 音の減衰の条件 (§5 の式)、音程の式、切で Chip を呼ばない | 「持つ時間を過ぎても閉じない」「BUSY でも書く」 |
| M | 測定 (コードなし、実機 Ra266、os32-realhw-check): 再起動の直後に `time snd2_test chipopen 1` (opna.mod を読む回)、続けて `time snd2_test chipopen 20` を 20 で割る。PM がその値で「ソフトの機械でメニューの音を鳴らすか」を決める | — | — | — |
| E2 | 操作音 3 つの入口、should_park、CUI 切替・停止の前の stop | 無し | gfx2_wm_gx (gshell 全体 + 偽の KAPI): run_standalone を通して起動音が書かれる、アプリ 1 本が待つ間のメニューで譲って書く、起動・CUI 切替の前に close、全画面の間は開かない | 「CUI 切替の前に閉じない」「全画面の間も開く」 |
| E3 | 設定 (鍵・Settings の行・文言)、既定を決定どおりに、M の決定を表に入れる。se.md (新設) を書く。E1 の版では切が固定なので、最適化で se.rs の本体は gshell.bin に入っていない。ここで初めて入るので、両機種の大きさの前後と se の記号が在る事を報告する | 音が鳴る | bootcfg (UISND の 0・1 を受け 2 を断る)、gfx2_wm_gx (UISND の書き込み、切で止まる)、i18n_gen | 「切でも開く」「切にしても止めない」 |
| E4 | PowerMac: S6 の後に §9 と同じ受入 (コードは無い) | — | — | — |

**M の結果 (実機 Ra266、像 177aefb4e、2026-12-24)**: 再起動の直後の `chipopen 1` は 0.570 秒 (opna.mod とプログラムの読み込みを含む)、続けた `chipopen 20` は 0.880 秒 (プログラムの起動を含む)。1 回の開閉は 44 ms 以下なので、PM の決定でソフトの機械でもメニューの音を鳴らす。最初の 1 回の重さは起動音が払う。

## 9. 受入 (pc98emu、利用者の入口から)
NP21/W の 86 の構成 (実チップ) と WSS だけの構成 (ソフト) の 2 つで、同じ手順。
1. Start → Settings… →「操作音」を 入 → OK。再起動して GUI に入る → 起動音が 1 回、ド・ミ・ソ の間隔が 2 つの構成で同じ。
2. Start を押す → クリック。Start → CUI mode → 確認の音 (No で戻る)。Run… に `/x` → お知らせの音。
3. 端末 (sh) で `mucom play /sys/share/mucom88/sampl1.muc` → 曲の間に Start を開いても曲は乱れず、操作音は鳴らない。曲の後はまた鳴る。
4. Start を開いてすぐ Programs から端末を起動 → 起動でき、端末の mucom が鳴る (音源が使用中の文言が出ない)。
5. WSS だけの構成で、GUI の端末から PCM を使う曲を鳴らしている間に Start を続けて 10 回開く → 曲が途切れない (開くたびに音源を開きかけて BUSY で戻るため)。
6. Start → CUI mode → Yes。CUI で `mucom play …` が鳴る。`os32gui` で戻る → 起動音。最後に「操作音」を 切 → OK → その場で無音。再起動しても無音。
- 見方: NP21/W の音の観測 (emu_sound) か PCM の取り込みで、key on・段の間隔・閉じる時の大きさを見る。Ra266 (WSS) は耳で 1〜6 と引っ掛かり。PowerMac3,3 は S6 の後に同じ 1〜6。

## 10. ユーザーが決めた物 (2026-12-24、DECISIONS U115)
| # | 問い | 決定 |
|---|---|---|
| A | 入れた直後から鳴らすか | 鳴る。切るのは Settings の 1 行 |
| B | CUI で起動した時の起動音 | 鳴らさない。GUI のデスクトップが出た時だけ |
| C | 音を付ける場面 | 起動・お知らせ・確認・メニューの 4 つ |

## 11. 作らない物・未確認・反論
作らない物: HAL・部品・KAPI・libos32snd・mucom の変更 / chip の明け渡し / 開いたままの保持 / 音のファイル化と差し替え / 待ち行列・優先度・期限 / 音量の段 / 終了音・CUI の音 / アプリから鳴らす口 / SSG・RHYTHM・ADPCM・Timer / 作り置きの PCM (後の段) / 曲に重ねる仕組み (対象外) / 製品の中の計測 (U103)。
- 未確認: −48 dB の計算は実チップの EG の式で、ソフト (fmgen の移植) が同じ傾きかは E3 の受入の PCM で見る。音の良し悪しは耳。実物の YM2203 が B4h を無視する事 (26K の実物は無い。NP21/W の 26K の構成で見る)。emu_sound でどこまで見えるか。シェルの切替でカーネルが owner 1 の chip を回収するか (回収の呼び出しは exec_finish.inc しか見つからなかった。明示して閉じるので頼らない)。2026-11-04 のユーザーの原文 (現行の棚には要約だけ)。
- 反論: 無し (1〜13 を全部入れた。5 は「定数 1 つで早く書く」、8 は「最後の 1 つだけ書く」、11 は「caps ごと消す」を選んだ)。
