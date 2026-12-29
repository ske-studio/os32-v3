# 持越し台帳 — 延ばした試験・SKIP・ホストだけの合格・未結線

> 状態: **現行 (2026-12-30)** — 開いている行は 96。実機に入っている版は Ra266 が 01b42c6 (int-1229o)、G4 が 3b679c3 (2026-12-29)。行を立てた・閉じた日と理由は各行と閉鎖台帳に書き、ここには足さない。
> 規則: **確かめ待ちの試験だけを持つ**。実装・設計・決定待ちの残りは計画の票 ([V3_PLAN §9](v3/V3_PLAN.md#9-台帳から移した残り-試験でない物) か担当の票) に置く (DECISIONS U98)。終わった行は、証拠の所在を票に書いてから 閉鎖台帳 (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`) へ移す (**元の票がアーカイブ済みなら、証拠の所在は閉鎖台帳の行と、その作業をした今の票に書く** — アーカイブは書き換えない、ユーザー決定 2026-10-22)。実行ログを貼らない。同じ延期を票・引き継ぎ・memory に写さない。
> ここに行が無い SKIP・未実行は合格に数えない ([ROLES §4](agents/ROLES.md))。FAIL・crash・timeout を延期に書き換えない。関門に着いたら、その関門の行を全部消すまで次へ進まない。

## 関門の表

1 組 = 1 回にまとめて確かめる単位。中身は下の同じ名の節。

| 組 | 行 |
|---|---|
| (i) 実機 Ra266 — rshell だけ (像はそのまま) | 3: PCI-MECH1-REALHW・V86-D88-OVER-SFS・HOSTSVC-ACK-PC98 |
| (i') 実機 Ra266 — 診断像への入れ替えか実装が先 | 5: KSTK-DF・USB-STAT-1・SND-IRQ10-RA266・SND-IRQ0-RA266・SND-HAL-RA266-IF0 |
| (ii-a) 実機 Ra266 立会い — 鍵盤 | 4: FEP-A-REALHW・TRI-TEXT-STOP-RA266・INPUT-REPEAT・INPUT-S4-CANCEL |
| (ii-b) 実機 Ra266 立会い — USB の抜き挿し | 4: USB-CLOCK-RA266・USB-TICK-BUDGET-1・USB-LANG・XUSB-RA266 |
| (ii-c) 実機 Ra266 立会い — 見る・聴く | 8: WIN-VRAM-RH・TRI-HPOS-RA266・T4T7-RH・T7B-REALHW・T3D2-D15・DEVRES-P1・GUI-TERM-LIVE-FONT・GF-DATA-RA266 |
| (ii-d) 実機 Ra266 立会い — FD と CD | 2: LAN-BULK-RESCUE-FD・RA266-CD-UNIFY-INSTALL |
| (iii) 実機 PowerMac G4 (7400) | 8: R128-3D-RAW・PPC-OPNA-S6・N11-RH・PPC-G4-EXT2-LOADER・PPC-LINK-G4・PPC-USB-RH・PPC-SPLASH-G4・PPC-IME-RH |
| (iv-a) pc98emu — 塞いでいた物が無くなった (先に回す) | 3: E9-1・T3C2-GUI・PPC-NEWLIB-HEAP-RECLAIM |
| (iv-b) pc98emu — NP21/W | 19: HDPREP-2ND-DRIVE・NOFPU-1・NETCD-LGY98-NP21W・HOSTSVC-3・HOSTSVC-4・T4C1-GUEST・T4B-EXT2・H-7・SYNTH-IL・SAFE-REPLACE-REST・FEP-MISSING-STATUS・GFX2-W0-DIRECT-GUEST・SLIM-S4AB-GUEST・REDUNDANCY-E-GUEST・T3AB-R1・INPUT-V86・INPUT-CUI-BYTES・IO-TIER-LOAD・H-2 |
| (iv-c) pc98emu — QEMU の PowerMac | 2: HSYNC-SAMESIZE・PPC-USB-LAN-RELEASE-DUP |
| v3 の最終段 — 搭載メモリ量と構成ごと | 2: H-4・GFX-MODES-C480 |
| 装置・像・道具が揃うのを待つ | 10: PPC-7450-IDLE-SPIN・PPC-745X-NAP-ERRATA・PPC-MMU-RH・PPC-DEC-RATE-G4・NOFPU-RH・FEPLEARN-2・MUCOM-J-WASAPI・SYNTH-L4・I18N-PPC-SCREEN・USB-HID-NONBOOT |
| その段の前に片付ける | 2: GUI-DIRECT-APPS・DF-NOSPC-REST |
| 揺れ・検査と道具の側 | 22: PPC-USB-LANQ-DEADLINE・PPC-HWB-CMD-DEADLINE・PPC-ATA-GUEST-DEADLINE・PPC-BOOT-RETRY・FLAKY-PPC-SNDL-EXEC-1・FLAKY-B04-LIFETIME-PPC-MUT-1・FLAKY-PPC-LINK-SESSION-PAR・CI-EARLY-PPC-WEEKLY・CI-WAIT-PPC20・VERIFIED-SYMBOLS-DISK・HEADER-CHECK-NAMES・GFX2-D12-FIXTURE-MODEL・GFX2-K1C-P3・GF2-B4-ORACLE・PPC-BUILD-ROOT-ISO・REPRO-1・X-20・SPLASH-PROBE-1・CI-DROP-TRIBURST-1・CI-DROP-CDREAD-1・CI-DROP-GFINIT-1・CI-DROP-GF5-1 |

## (i) 実機 Ra266 — rshell だけ (像はそのまま)

1 回にまとめる。スキル [os32-realhw-check](../../.claude/skills/os32-realhw-check/SKILL.md) でノートに頼む。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| PCI-MECH1-REALHW | 実機 Ra266 で、PCI の装置とドライバの結び付き (bind) を `lspci` の表示で確かめる | NP21/W に PCI が無い。書き込みのレーンはホストの検査 pci_scan_host が見る。ID と BAR は合格: 2026-12-18 は更新の前後で差なし、2026-12-30 (01b42c6) は 9 台とも起動の記録と一致。起動の記録は `[pci] bind: 1 bound, 0 quarantined of 9` (82557)。同じ回に 0:0.0 (8086:1237) の status が 1 回だけ a280 (bit 15 = パリティの検出)、再起動の後は 2280。原因は不明 | 次の更新の時に `lspci` を**引数なし**で 1 回 (`-v` は bind を出さない)。bound が 82557 の 1 台だけで、起動の記録と合えば閉じる。GeForce・OHCI・PCM は bind の表を通らない部品なので出ない |
| V86-D88-OVER-SFS | 実機 Ra266 (開発版 93ada88、2026-11-30) で `sfs run v86 -b /host/Ys.D88` (LAN 版 SerialFS の /host 越しの D88) が起動の直後に「runaway guest (#GP watchdog)」で終わる。同じ像を Ra266 の HDD に写した `v86 -b /home/user/Ys.D88` は起動してタイトルまで出る (fmtone.img の RAW は /host 越しでも HLT まで正常)。本線の NP21/W (HostDrv の /host) では /host 越しでも起動する | V86 のディスク (loop の lo0、D88) を SerialFS の上に置いた時の読みの経路と見るが未調査。Ys.D88 はユーザーの持ち物で Ra266 の /home/user/Ys.D88 にユーザーの指示で置いたまま (2026-11-30「そのまま置いておいて」) | sfs の上の D88 の読み (セクタ ID のずれの扱い・読みの大きさ・期限) を調べ、/host 越しでも起動する事を Ra266 で確かめる |
| HOSTSVC-ACK-PC98 | host_agent が通常の累積 ACK を配送の acked に入れる直し (565e08263) の後の、実機の LAN での送り直しの枚数 | 2026-12-30 の Ra266 (01b42c6) で `wget` 64 KB×20・256 KB×5 が 25/25 完了、sha256 一致 (64 KB 0.67〜0.71 秒、256 KB 1.50〜1.52 秒)。その版の host_agent には枚数の行が無かった | `delivered N frames, M resent` を出す host_agent (int-1229p 以降) で 1 回採り、枚数を記録して閉じる (合否は設計に無く、観測だけ) |

## (i') 実機 Ra266 — 診断像への入れ替えか実装が先

KSTK-DF は診断像 2 つ。USB-STAT-1 と SND-* は同じ診断像 1 回で採れる。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| KSTK-DF | カーネル・SQLite engine のスタックがガード頁に当たると、#PF の例外フレームも NP 頁に書くので #DF → トリプルフォルト (リセット) になり、診断の 1 行が出ない。#DF を専用 TSS の task gate で受ければ止まる前に診断を出せる (T4c-1 の直しの astra レビュー P1) | T4c-1 以前の固定ガード・カーネルのスタックと同じ振る舞い (`sys/arch/x86/kernel/isr_stub.asm`)。黙った破壊ではなく停止なので T4c-1 の範囲外 | NP21/W で受入 (2026-10-18、dcfe5b1: kernel/engine とも診断の 1 行を出して停止)。残りは実機の回 (T4T7-RH の T5-0b の項目) だけ。L18 の固定障害口移設後も、DF_GUARD_TEST=1/2 の各像で診断文字・属性面・停止後にリセットしないことを確認する (未実施)。NP21/Wの根拠は `~/os32-tmp/evidence/2026-10-18/t5-0b_np21w/RESULT.md` |
| USB-STAT-1 | 実機 Ra266 のシェルで `usbstat` の数が合う事 ([USB_DESIGN](../decisions/usb/USB_DESIGN.md) の 1E (h)、U36) | `usbstat` の数えは両機種とも診断像だけが持つ (製品は「この版には USB 統計の診断機能がありません」)。PowerMac 7450 (QEMU) は 2026-11-29 に確認済み | `make kernel-usb-stat-diag` の像 (tick-probe と併せるなら `make kernel-tick-probe USB_STAT_DIAG_BUILD=1`) と対の部品を入れ、KDEBUG=1 で見る。数が起動の記録と挿してある装置に合い、抜き挿しで変われば閉じる |
| SND-IRQ10-RA266 | Ra266 の PCM (INT5 = IRQ12) で、診断の `tickprobe wss-irq` の後に配線が元に戻る事 | 線と配送は合格: 2026-12-30 (01b42c6) に線 12、再生で IRQ12 の tick_stamp が 0 → 57299、irq_unexpected=0 (証拠はノートの evidence/2026-12-30/)。前の記録: `~/os32-tmp/run/snd-irq10-cause2/ev/` | tick-probe の診断像で `tickprobe wss-irq` を 1 回。`WSS IRQ12 PI acknowledged, route restored` が出れば閉じる |
| SND-IRQ0-RA266 | 実機 Ra266 で音を流している間の IRQ0 の最悪 211 µs が TICK 段 B のゲート (≤200 µs) を越えた (main 574a09a の診断像、~/os32-tmp/run/snd-accept3/RA266.md) | PI が来ないので 1 kHz の補充が全部 IRQ0 で走る疑い — SND-IRQ10-RA266 で下がるか | IRQ12 の配送は 01b42c6 で合格。診断像で同じ測りをして ≤200 µs |
| SND-HAL-RA266-IF0 | Ra266 で再生中の、PCM の割り込みと snd-advance の割り込み停止の時間 | 旧 IRQ10 像で pause・resync・teardown を含む 8 経路と CTRL+STOP を観測済み (最大 211/215 µs。`~/os32-tmp/run/snd-irq10-diag2/ev/if0.serial`、同所 `verify_if0.txt`)。計測は登録された線に合わせる形に直した (段 OBS-1、表示は `pcm-irq`)。実機では未測定 | tick-probe の診断像で `tickprobe start` → `mucom play` を終わりまで → `tickprobe stop`。欠測 0・PCM の割り込みと snd-advance の count>0・最大 ≤1,450 µs・verify_if0 rc=0 で閉じる (CTRL+STOP は条件に入れない) |

## (ii-a) 実機 Ra266 立会い — 鍵盤

ユーザーが前に居て打鍵 10 種ほど。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| FEP-A-REALHW | 日本語入力 段 A と連文節変換の実機の残り: 文のままの変換 (文節の区切り・候補・確定)、 CUI の鍵 (`ime on` と変換)、F6〜F10・XFER・NFER、GUI の単語登録 (アプリ 0 本の時も)。[FEP_A_DESIGN](../decisions/fep/FEP_A_DESIGN.md) | Ra266 main 6d4f968 の GUI の端末で、第 1 候補 3 語・変換の待ち 0.25〜0.5 秒・学習の引き継ぎは合格 (2026-12-23)。残りは遠隔から鍵を打てない | ユーザーが実機の前に来た時 |
| TRI-TEXT-STOP-RA266 | Trident の画面のアプリを CUI から流し、CTRL+STOP で強制終了した時も、流す前の文字が残る (設計の close の順)。[TRIDENT_GE_DESIGN](../decisions/realhw/TRIDENT_GE_DESIGN.md) §7-1 | 通常の終了は Ra266 で化け 0 (2026-12-22)。CTRL+STOP は離れた所から送れず未確認 | キーの物理の操作なのでユーザーが実機の前に来た時 |
| INPUT-REPEAT | 押し続けたキーのリピート配送 | NP21/W の hold はメイクを繰り返さない | TASK_INPUT_HAL。メイクを反復する鍵盤で確認 |
| INPUT-S4-CANCEL | 実機で S4 の取消が届くことを確認 | 実機の配送確認は U2-x0 に依る | TASK_INPUT_HAL の U2-x0 の後 |

## (ii-b) 実機 Ra266 立会い — USB の抜き挿し

マウスと鍵盤を 2 つの口で抜き挿しする。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| XUSB-RA266 | F310 の X 側 (Xbox 360 形) を挿し、in2_test のボタン・軸・抜き挿しを見る。[手順と期待](realhw/TASK_USB.md#xusb-の実機の確かめ) | 受けは ae6604231 で main。ホストの台 `xgip_host` だけで、実機の記録が無い | ユーザーが Ra266 の前に来た時 |
| USB-CLOCK-RA266 | フレーム番号の停止で USB を切り離す判断を削った後の実機 Ra266 の確かめ。(1) mucom を鳴らしながら USB マウスが動き、シリアルに `usb: HC dead` が出ない (2) OHCI 2 台それぞれのポートでマウスを抜き挿しし、数秒で再び動く。[USB_DESIGN](../decisions/usb/USB_DESIGN.md) | QEMU 7450 の負荷の下では 4/4 → 0/4 に直った (os32powerpc、2026-12-22)。Ra266 fbffc68 で sampl1 を 45 秒流す間と前後に `usb: HC dead` 0 行・HID rc=0 (2026-12-22)。276af37 でマウス・キーボード・パッドを 1 回ずつ抜いて挿し、どれも動いた (2026-12-24、操作はユーザー)。残り: 音を鳴らしながらのマウスの動き、OHCI 2 台それぞれのポート | マウスの物理の操作なのでユーザーが実機の前に来た時 |
| USB-TICK-BUDGET-1 | Ra266 で OHCI 完了・HID 入力・挿抜と共有 IRQ 負荷時の USB slot と IRQ0 の最大時間を測る。idle 繰り越し導入（2026-11-23）後は、完了の集中・挿抜・共有 IRQ 負荷で前景の usb_service の連続 IF=0 の最大時間と HID 入力の遅れも測る | 予約 90 µs は 3 HC × 30 µs の仮定 | 実測最大に余裕を加えて予約を再設定し、1 kHz で IRQ0 最大 200 µs 以内と入力継続を確認して閉じる |
| USB-LANG | USB 鍵盤で LANG1・LANG2 の実際の HID report を採取して確認 | 実機での採取は USB の段 1E に依る | TASK_USB の 1E の後 |

## (ii-c) 実機 Ra266 立会い — 見る・聴く

T4T7-RH が大きい束。まとめて 1 回。GF-DATA-RA266 は TV の線が要る。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| WIN-VRAM-RH | 実機の GeForce 6200 (Ra266) と Rage 128 (G4) で、カードに置いた GUI の窓の絵と、描き先の色の鍵の画素。窓は、重ねる・動かす・全画面のアプリから戻る、の 3 つ | NP21/W の hal-emu では絵と 4 形式の画素が合う。期待の出所: [WINDOW_VRAM_DESIGN](../decisions/gui/WINDOW_VRAM_DESIGN.md) §8、[GFX_DSTKEY_DESIGN](../decisions/gui/GFX_DSTKEY_DESIGN.md) §7。全画面のアプリが別の装置に画面を替えると、裏で自分の 3D を開いているアプリは終わる (前から) | 2026-12-30 の Ra266 (01b42c6) で、大きさ変え・移動・重なり・全画面からの戻りは崩れなし。ただし背景を塗らない文字の周りが黒い四角になった (8・16 bpp。GeForce の 1 色の文字の設定の誤り、int-1229p で直す)。Ra266 は直した版で GUI の文字を見て閉じる。G4 は R128-3D-RAW と同じ回 |
| TRI-HPOS-RA266 | Trident の 640×480 の絵が右へ数画素ずれ、右端の枠が切れる (8・16・32 bpp とも)。GeForce では全部見える | 実機 Ra266 main 6d4f968 のカメラで見つけた (2026-12-23、フレーム 081432-074・081452-071、GeForce は 080451-026)。期待の出所: 同じ画面が GeForce では欠けない事 (絵の位置の合否は設計に無い) | 2026-12-30 (01b42c6) も 8・16・32 bpp とも同じ (右上の印の右の辺だけ見えない)。ユーザーがモニタの自動位置合わせで直るかを見る。直れば閉じる。直らなければ Trident の水平の同期の位置を直す |
| T4T7-RH | T4〜T7 の実機 (Ra266) での確認: T5c-4 の 82557 の回帰、T7a-2c の 9821 の再描画と CG 窓 (H-5・H-6b)、T7a-2e の `v86 -g`/boot2/DOS、T7 の Ra266 の計測、T5-0b の kernel/engine 実guard→#DF task gate→シリアル/画面診断→停止 (resetなし)、通常例外/ESP0/V86と32KiB stack負荷回帰、T5c-2b の CS4231/A の実音と close・CTRL+STOP の後の DRQ/FIFO の停止と再 open、T5c-3 の CUI での `v86 -t` の反復・DOS からの脱出で画面/音/キー入力が戻る・`v86 -g -t`・boot2・実機の BIOS の page0 が起動時に取った原本のまま DOS に渡る | ユーザー決定 2026-10-17: ソフトウェアの変更は NP21/W で合否を決め、ハードウェアに触るカーネルの変更は実機のテストをまとめて行う | ハードウェアに触る段がたまった所でまとめて行う実機の回 (時期は PM が提案)。新しい段で実機の項目が出たらこの行に足す。**2026-10-19 の回 (ed9aa37/def391c、`~/os32-tmp/evidence/2026-10-19/realhw_update/`・`realhw_visit/`)**: T5c-4 の 82557 は lan.mod の LAN 版 hsync で更新が通り合格、T5c-2b の実音は鳴る (ブツブツいう音は 2026-11-04 に pcm_test の右チャンネルの frame 番号の飛びと確定、ドライバの不具合ではない)、T5c-3 の `v86 -t` OK、再生中の CTRL+STOP の後に再び鳴る (ユーザー確認)、GUI 可、FD 起動 SQLITE_ONLY。残り: `gfxdiag legacy` の各画面の目視 ([PC98_LEGACY_DESIGN](../decisions/gui/PC98_LEGACY_DESIGN.md) の L2、NP21/W は合格)、L18 の初期表示・通常例外・V86 復元失敗の文字/属性面 (固定障害口移設後、未実施)、T5-0b の #DF (試験像)、`v86 -g -t` (KDEBUG=1 が要る)・DOS・boot2・page0、T7 の項目 **2026-11-01 の回 (ee4f3f4、ノートのセッション、証拠 ノートの `~/os32-tmp/evidence/2026-11-01/realhw-rest-a/`、カメラ 06:17:40〜06:21:52 のフレーム)**: L18 の起動表示と通常例外 (`crash.bin` → `#PF (CPL=3) … kill app`・leftover=0) は合格、db_test 9/9・db_v50_test 42/42・`v86 -t` ×3 OK、KDEBUG=1 で `[display] kcg=1 A9 … restored=14`・`[selftest] 157/157`・`os32gui -t 20/30` は GeForce で GUI が写り CUI に戻る (カメラ)、`v86 -g -t` OK (failbits 0000)、実 ROM の `v86 -g` OK・画面が BIOS の文字面に替わり戻る (カメラ)。`peek -p 0xE0000` は DENY (読めない)。**残り** (手順書 `~/os32-tmp/run/realhw-rest/PLAN.md`): 立会いの回 — T5-0b の #DF の試験像 (FD で起動、HDD に入れない)・DEPDIR-D1-FD。v3 ではできない — V86 復元失敗の文字/属性面 (失敗を起こす口が無い)・boot2/DOS/page0 (DOS の像 dos5hd.nhd が 2026-09-10 に削除済み) |
| T7B-REALHW | T7b の実機 Ra266 で**画面確認が要る**ものだけ残す (画面不要の試験は 2026-10-20 に b4216e6 で合格: 更新 SERVICES_READY・部品 9 個 rc=0、font_lease_test lease/limit/other・leak 20+fault で漏れ 0、font_test -c の FONTCHK 2 行一致、gdi_test font x87 ok — 証拠はノートの `~/os32-tmp/evidence/2026-10-20/realhw_t7b/`)。**2026-10-21 立会い 5 分 (1f1d115、KDEBUG=1)**: GUI の描画・FEP の変換と候補窓・体感の描画遅れは目視で問題なし (全体の印象。Latin-1 半角・¥・題名は個別に見ていない、ユーザー「そもそもの GUI に問題があるが今はいい」は未聴取) — 証拠はノートの `~/os32-tmp/evidence/2026-10-21/realhw_screen5min/`。半角の `\` と `/` は正常 (ユーザー 2026-12-22 立会い、main 1a950e2「\や/はいぜん確認済みで今回も正常でした」)。残り: それ以外の Latin-1 半角・題名の個別確認、GUI 使用中の hsync 置換 BUSY、FEP の半角カナ (辞書に候補が無い)、FD 起動 (FD の挿入)、gshell の guard callback 中の STOP。**D15**: TASK_FONTPERF (8736b65) の後、Ra266 で散った未 cache の漢字 40 字の text() が最大 100ms (前 300ms、上限ちょうど)・seq 50ms。P100 で超える見込みが残るので、画面で入力→描画を測る。gshell の起動時間 (NP21/W 0.63 秒) も画面で。FPU 無しの構成は確かめる手段が無い (NP21/W に設定が無く実機は FPU あり)。ほか: 実機に旧 /sys/font/default.kcgfont が残る (hsync は消さない、記録だけ) | 画面確認はユーザーの立会いが要る。D15 は P100 か Ra266 の画面で入力→描画を測る | ユーザーが実機の前に来たとき (画面の項目)、D15 は対策の相談の後 |
| T3D2-D15 | D15 (前景 1 本で起動 2 秒・入力→描画 100ms、P100/32MB) の判定。T3d2 の時間は NP21/W の参考値だけ (`~/os32-tmp/evidence/2026-10-18/t3d2_np21w/RESULT.md`) | エミュレータの時間は実機の時間ではない。票 T3d2 の取り決めで「未測定として台帳へ」 | 2026-12-30 の Ra266 (01b42c6、GeForce) のカメラで、`os32gui` を打つ道具の起動から GUI が写るまで約 3.8 秒 (道具の起動の時間と、コマの間隔 0.12〜0.25 秒を含む)。入力→描画は未測定。実機の回 (T4T7-RH と同じ回)、T7b の日本語の描画の計測と合わせて |
| DEVRES-P1 | 任意デバイス予約 (DEVICE_RESERVATION) 候補 ② の実機 ID10: Ra266＋液晶で PEGC・Cirrus・GF の各 cold CUI と GUI 往復を回し、カメラで同期・桁ずれ、シリアルで順序を見る (出所: 確定設計 docs/decisions/settings/DEVICE_RESERVATION_DESIGN.md の §8 の P1 の行、2026-12-19 に未実施で登録) | 試験の未実施 (実機) | 候補 ② を main に入れた後、実機の更新 (os32-realhw-update) と確かめ (os32-realhw-check) |
| GUI-TERM-LIVE-FONT | GUI の端末 2 枚の字の形と、出力の読み手の引き継ぎ (前は端末 2 で「LIVE busy rc=-5」、端末 1 で「font: open rc= -4」が出た、req222・223) | NP21/W は合格 (req438、main 276af3789): 2 枚の字は画素単位で同じ、2 枚目は「Another terminal is reading output」、1 枚目を閉じると 2 枚目が使える。フォントはアプリの合計 12 本に拡張済み | 2026-12-30 の Ra266 で端末 2 枚の開閉は確かめたが、細い字はカメラで読めず、3 つは未確認。Ra266 の GUI で同じ 3 つを人が見て閉じる。PowerMac は GUI が入ってから PPC-GUI-TERM-SH-1 と一緒に |
| GF-DATA-RA266 | GeForce の TV の経路だけ: TV の線をつなぎ、単独の mode の設定で READY rc=0 と、TV の mode の行が出る事 ([gf_display_data](../design/drivers/video/geforce/gf_display_data.md) §6.3 の R3。前の版とは比べない、U156) | TV 以外は Ra266 8d4031c で合格 (2026-12-29、ノートの evidence/2026-12-29/remote-accept/): `module rc=0 registered=1`、EDID、mode 72 行が装置の往復の後も同じ、hello_gfx 3 回。一覧に TV の行が出ない | ユーザーが TV の線をつないだ時 |

## (ii-d) 実機 Ra266 立会い — FD と CD

FD の差し替えと CD-R 1 枚。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| LAN-BULK-RESCUE-FD | 段 8 後の main の host_agent で成果物を公開し、Ra266 を旧救済 FD で起動。 `sfs lan on` → `sfs run hsync --root /hd0` で HDD を修復し、HDD 再起動後の ver と成果物の Commit を照合 | 旧像は生の SFS を使う。救済 FD と FD 像を 8b 以降で作り直し、HDD の /boot/rescue.img も新版になったら生の受け口と案内を消す | 本線 PM → 実機ノート ([段 8](../decisions/network/LAN_BULK_STAGE8_DESIGN.md)) |
| RA266-CD-UNIFY-INSTALL | インストール CD の統一 (docs/decisions/INSTALL_CD_LAYOUT_DESIGN.md、DECISIONS U49 の追記 12-01) の PC-98 の受入の条件 6: 実装が main に入った後に、実機 Ra266 で統一盤の CD-R から FD 起動 → cdinst → HDD 起動を 1 回 | 2026-12-24 の入れ直しは FD と LAN で行う (CD を通らない) ため延ばす。次に HDD を入れ直す機会に、ユーザーの立会い | 本線 PM・実機ノート |

## (iii) 実機 PowerMac G4 (7400)

HDD への導入は済み (3b679c3)。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| R128-3D-RAW | Rage 128 で深度つきの 3D が装置の道で描けるか | `r128_3d_layout` は深度の面だけ RAW にし、中核の `target_record` は色と深度の RAW が違うと INVAL を返す。コードを読んだだけの判定 (2026-12-28、hal-emu の設計のレビューで見つけた)。実機は未確認 | G4 の Rage 128 の回で `g3ddemo -t` の経路が fixed で描けるかを見る。落ちたら深度の layout を直して閉じる |
| PPC-OPNA-S6 | PowerMac3,3 の Screamer で mucom の sampl1 を再生 (OPNA_MODULE_DESIGN §7、PPC_SOUND_DESIGN §9) | mac99 には PCM 出力が無く、実時間の余裕と初回読み込みの待ちは未測定 | G4 実機受入で 60 秒間途切れず underruns = 0 を確認し、最初の open の待ちを 1 回記録する |
| PPC-G4-EXT2-LOADER | 直したローダ (PR #90) で、PowerMac3,3 の HDD の `/boot/vmkernel.elf` からカーネルを読んで起動する (期待の出所: [PPC_HSYNC_DESIGN](../decisions/ppc/PPC_HSYNC_DESIGN.md) §4-1「ローダとカーネル」) | 2026-12-28 に、前のローダで OF の `DEFAULT CATCH!` で止まった。例外の値は取れず、原因は未確定。QEMU では前のローダでも通るので、実機でしか分からない | ユーザーの返事の後。何も置かない HDD 起動が通る事と `printenv load-base` が既定である事を先に見る。同じ版の vmkernel.elf を 1 本置き、進んだ所を番号で出す試験用ローダを網から上げる。そこまでは予備の確かめ。**合格は、直したローダを HDD に入れた後、同じ版の vmkernel.elf を 1 本置いて再起動し、HDD から上がって `ver` に `Image CRC` が出た時** (ローダは HFS にあり、hsync では替わらない)。それまで G4 への hsync はしない |
| PPC-LINK-G4 | PowerMac G4 実機で、製品像は /boot/gem.mod を読む前提で、製品の像の既定を link (KBOOT_LINK=1) にした後の受入: TFTP で読む像の SHA、HELLO/ALIVE・LOG・RSH・SFS の一巡、TX0 の 0x88B6 が 0 本、USB の押下・解放・繰返し・抜去、NAP 復帰 (SRR1[POW] が残らない。7450 は nap7450=1 の像だけ、MACHCFG P-R8) | P5 の各段 (K・C・O・U・R・D) は QEMU mac99 と host の fixture だけで確かめた。QEMU で POW が消える観測を G4 へ外挿しない | ユーザーが時期を決めた G4 の実機受入 (ノートのセッションで TFTP 媒体の SHA と左欄の観測を記録) が通ったら行を削除する |
| N11-RH | PowerMac3,3 の USB の線 0x1b・0x1c が配られること ([割り込み設計](../decisions/ppc/PPC_IRQ_DESIGN.md) §8) | mac99 と実機で配線が違う。2026-12-29 の G4 (3b679c3) は KDEBUG=0 で、線と回数が出ず未確認 | **ユーザーが G4 の前にいる時**に KDEBUG=1 で起動し (止まると戻しは人の手)、`peek` で `irq_lines` の 2 つの線の tick_stamp と `irq_unexpected` を時間を空けて 2 回読む。tick_stamp が進み、`irq_unexpected` が増え続けず、boot.log に `IRQ unavailable, polling`・`[isr] unclaimed`・`[irq] storm` が無ければ閉じる。黙っている線は鍵を押すか挿して見る。終わったら KDEBUG=0 に戻す |
| PPC-USB-RH | PowerMac 実機の USB キーボードから製品 sh への入力・修飾・行編集・抜去 | 実装段は QEMU mac99 と host のみ | P2 と H7 の 5 部品と xgip と N11-3 を載せた実機で検証する。導入後の HDD で一般の HID パッドと Xbox のパッド (GIP 045e:02d1 か XUSB) を挿し、in2_test の能力・ボタン・軸・抜去の表示を PC-98 と照合する。usb.mod を外した像で、OF が渡した後の OHCI_CONTROL を 1 回読む (部品が無いと OS32 は OHCI を止めない。動いたままなら、失敗の道で bus master を落とす)。QEMU の合格を実機の合格に数えない |
| PPC-IME-RH | [N6 §4・確定](../decisions/ppc/PPC_USB_IME_DESIGN.md) の CUI・GUI の変換・確定・取消とかな・英数の入切 | 実鍵盤での FEP 操作が未確認。usage 採取は USB-LANG | G4 の HDD 起動で Apple JIS と変換・無変換付き JIS を使って確認。かなの後のマウスキーは、本線の見直しの後に見る |
| PPC-SPLASH-G4 | [起動ロゴ段 1](../decisions/ppc/PPC_SPLASH_DESIGN.md#8-受入と試験) A6 | G4 の画面幅と行の長さは異なる。実機での位置と復帰は未確認 | PM が HDD 導入後の起動で絵が中央に出てシェルの文字へ戻ることを確認する。1920×1200 なら左上は (640,400) |

## (iv-a) pc98emu — 塞いでいた物が無くなった (先に回す)

GUI の端末 (`/bin/t5a_display`、PowerMac は `/usr/bin/t5a_display.bin`)・mem_stat・`vfs_same_file` は今の木に在る。端末は GUI.PKG (Normal 以上) に入っている (main 9df8a52db)。下の行を端末で回した合格の記録は、まだ見つからない。スキル [os32-emu-remote](../../.claude/skills/os32-emu-remote/SKILL.md)。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| E9-1 | CPL3 sh 経由の tvdump (CUI 対照つき) | v3 の sh.bin はシリアル系コマンドを持たず (D2(a))、sh の中の tvdump は「external programs need the GUI terminal」で $?=126 — 台本の前提が v3 で成り立たない。代わりに CPL3 の CUI 前景で `audit_test tvram` が PASS (2026-10-16、`~/os32-tmp/evidence/2026-10-16/guest8/E9-1/`) | GUI の端末から sh を起こして回す |
| T3C2-GUI | T3c2 の 6 命令を GUI の端末から回す (sentinel・20 回・ネスト) と、H-5 の Ra266 64MB での同条件比較 | GUI の端末の分は未実施、H-5 は実機の条件。CUI の 6 命令・CUI/GUI の往復・PT の監査は NP21/W で合格 (2026-10-17、`~/os32-tmp/evidence/2026-10-17/t3c2_t3d1_np21w/RESULT.md`) | 6 命令を GUI の端末から回す。H-5 はハードウェアの実機の回 (T4T7-RH と同じ回) **H-5 (2026-11-01、ee4f3f4、KDEBUG=1)**: `os32gui -t 30` の往復の後 kstack=4584・shell_stack=20436・resident_peak=131656・leftover=0。基準 3544 は KDEBUG=0 の値 (2026-10-16 h5_mem)、KDEBUG=1 の比較値は 4348 (2026-10-17 t3bR) — 同じ条件では +236 B、shell_stack・resident_peak は同じ |
| PPC-NEWLIB-HEAP-RECLAIM | 子が fault・正常終了で持った heap の物理ページが回収されたか、親から mem_stat の phys_free_pages の前後を比較する | PowerPC の mem_stat は KAPI の提供者がない (PPC_KAPI_FILL_DESIGN の 2c) | 2c で mem_stat が PowerPC に入った後、受入に足して通ったら削る |

## (iv-b) pc98emu — NP21/W

同じスキル。ini の変更が要る行は承認の範囲で。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| NOFPU-1 | 386 単体・486SX での起動と浮動小数点の利用 ([NOFPU_DESIGN](../decisions/NOFPU_DESIGN.md) §2〜4・§8) | 通常像に FPU 判定・#NM エミュレータ・SQLite の SoftFloat を搭載。2026-11-17 の NP21/W 試験版で fp_stop 3/3・klibc_test 52/52・単体 SQLite 19/19 合格。ホスト試験は戻した (main 3ab70fe67、1,440 件一致・変異 4/4)。今の main での NP21/W の取り直しの記録は見つからない | 閉じる方針はユーザーが承認 (2026-12-23)。現 main の試験像 (kernel-testnofpu) で受入を取り直し、#NM の実経路 (owner・ページ変換・STOP/復元) と、未確認の SQL の REAL・日時、IME の辞書検索・学習、非マスク例外でアプリだけ終了することを確認。要る診断 2 件は V3_PLAN §9 の NOFPU-EMU-REST。FPU 有りの NE=1 での #MF は NP21/W と次の Ra266 実機の回で確認 |
| NETCD-LGY98-NP21W | PC-98 のネット CD を LGY-98 (NP21/W) で動かした記録が無い | HostDrv を切る ini の写しは pc98emu で使えた (req441、main d8448464d、LGY-98 の LAN で /host と hsync が合格)。ネット CD の分は未実施。82557 は Ra266 main 6d4f968 で合格 (2026-12-23)。期待の出所: [netcd の設計](../design/drivers/block/netcd.md) の「起動の手順と設定」 | HostDrv を切った構成 (req441 と同じ、ini の変更は承認の範囲で) で、ISO の 4 MiB を読み crc32 を照合する |
| HOSTSVC-3 | 常駐の LAN 版 SerialFS の開始の表示 `sfs: transport=lan nic=` の NIC 名。PC-98 の boot_sfs_describe が固定の "82557" を返し LGY-98 だけでも 82557 と出ていた不具合は 7c142eb42 (int-1218c) で直した (結合中の登録名 net_nic_name、host 試験 sfs_stale_peer で 82557 だけ・LGY-98 だけ・併設・未結合を照合) | LGY-98 だけの構成で `sfs: transport=lan nic=lgy98` を確認 (req428、main aedd1d7cc、HostDrv の /host を umount した後の `sfs run`)。常駐の開始の表示と、併設の構成は未確認。経緯: pc98emu req350 (2026-12-18) で、枠 2 は LGY-98 だけの構成だが HostDrv が /host を持つと常駐 SerialFS が始まらず (hostsvc start rc=-17)、HostDrv を切る・82557 を足す ini の操作が derive に無い | 本線 PM: HostDrv を切った構成 (req441 と同じ) で、LGY-98 だけの起動時の表示を見る。併設で nic=82557 は、82557 を足す ini の操作ができてから |
| HOSTSVC-4 | ホスト側の同時受付は 2 本 (`tools/host_agent.py` の `ACTIVE_MAX`)、ゲストのハンドルは 8 本 (`sys/net/link.h` の `LINK_HANDLES`)。3 本目からの要求は NO_SLOT を受けて送り直す作りだが、3 本以上を同時に開いた時の動き (送り直しの頻度、呼び出し全体の 30 秒の期限で止まる事) を試験でも NP21/W でも確かめていない | 2026-11-18 の設計書の要約で見つかった (上限を 8 に揃えるかは設計の判断) | Host Services を触る次の段。NP21/W で 3 本以上を同時に開き、`link_no_slots` の増え方と、枠が空いた後に 3 本目が通る事を確かめる |
| T4C1-GUEST | T4c-1のゲスト項目のうち未照合: 欠落/混在拒否・対更新・KDEBUG ON/OFF・監査、注入/QUARANTINED・SQL の実行中の STOP の保留 | 通常DB 9/9・42/42とservices順/diff0、部品なしMINIMALはT4c-2受入記録あり (`~/os32-tmp/evidence/2026-10-18/t4c2_np21w/RESULT.md`)。項目別に突合し、T4全体の状態行だけで一括閉鎖しない | T7着手時点の残件: 注入/QUARANTINED・欠落/混在拒否・同/異世代更新/別root復旧・KDEBUG ON/OFFの項目別照合は証拠未確認。通常起動・MINIMAL・監査diff0は `~/os32-tmp/evidence/2026-10-19/t5_milestone_np21w/RESULT.md` で確認済み |
| HDPREP-2ND-DRIVE | HDD 2 台の構成で `hdprep 1 32` が成功し、1 台目の像が 1 バイトも変わらない (使い捨ての像 2 枚、PC-98 と PowerMac の QEMU で 1 回ずつ) | [HDPREP_DRIVE_DESIGN](../decisions/fs/HDPREP_DRIVE_DESIGN.md) の「実装段と受入」。1 台の成功と範囲外の拒否は確かめ済み (req187・req437)、2 台目の成功の記録が無い | pc98emu が空いた時 |
| T4B-EXT2 | 実ゲストの同一DB排他 (親子/park/RESIDENT/別名) の証拠照合 | T4b-4/4cのhost成功やCD接続取消でゲスト完了にはしない | T7着手時点も親子/park/RESIDENT/別名の同一DB排他は未受入。`~/os32-tmp/evidence/2026-10-18/t4b_np21w/RESULT.md` §5はfixture無しで未実施、T5節目にも該当証拠なし |
| H-7 | ユーザー決定 (2026-12-17) により R1 (main `003a0dcbb`) 後に apps / game を再開。S4 までの apps 10 本・game 16 本 (音なし) と DB 13 本を S5 で配備集合に追加。実媒体への配備と通し受入が残る | [再開時ゲート](v3/T2H_EXTERNAL_GATE.md) | 実媒体への配備と通し受入。GUI の端末の分は (iv-a) の E9-1・T3C2-GUI が持つ。E11-5 (端末の子・隠れた sh) も GUI の端末で回す |
| SYNTH-IL | V 段を通して DOS の FM ゲーム 1 本を NP21/W で鳴らす | 手元では通常アプリの SOFT OPNA の発音まで確認済み | TASK_SYNTH_OPNA の統合の枝で CI・NP21/W 受入 |
| SAFE-REPLACE-REST | ファイルの安全な置き換え ([SAFE_REPLACE_DESIGN](../decisions/fs/SAFE_REPLACE_DESIGN.md) §6) の受入の残り: (b) PowerMac で、使用中の宛先 (loop の像) への `cp` が BUSY で断られ元が残る (c) PowerMac の GUI のファイラの上書きの確認 | PC-98 の (a) `rshell.py --transport serial --status` の終了値と (b) は 01b42c6b2 の NP21/W で合格 (2026-12-30、req508) | (b) は QEMU の PowerMac を回す時、(c) は PowerMac の GUI の段 G2 の受入 |
| FEP-MISSING-STATUS | fep.mod または sqlite.mod が欠けても ime on が「FEP enabled.」を返す。fep.mod だけが欠けても services が MINIMAL まで戻る | A7 の合否外で観測 | 各構成の表示と services の遷移が仕様どおりか確かめる |
| GFX2-W0-DIRECT-GUEST | DIRECT 構成で CUI 同期子から再結線し、親の写像と staging を解放する | CR3 切替と写像解除はホストの `gfx2_rebind` の模型で確認済み | DIRECT 構成の次の PC-98 ゲスト受入で同じ再結線を行い、旧写像の解除と staging の解放を確認する |
| SLIM-S4AB-GUEST | S4a・S4b (kernel_main のシェルループ・サブマウントの抽出) の GUI 失敗→CUI・shell の読み込み失敗の経路と、媒体を入れたサブマウントの読み出し・FD 起動 | 2026-10-25 に PM が S4a・S4b の成果物で起動・root・/host・サブマウントの試行 (ブートログが元の kernel_main と一致)・db_test・CUI→GUI→CUI・mem の監査を確かめた (証拠 `~/os32-tmp/evidence/2026-10-25/slim-s4a/RESULT.md`)。残りは故障の注入か媒体の差し替え (ini) が要る。機械語は S4a が CFG 等価、S4b が cmp の左右の入れ替え 1 命令 | 次に FD 起動か媒体を入れたゲスト試験を回すときに PM が同じ経路を通す |
| REDUNDANCY-E-GUEST | E 群 a 段のゲスト受入の残り: E01a の GUI park/resume の `verify` (例外ベクタの外部証拠 — 今のカーネルに数える口が無い) と pf 以外の 5 モード。**済み**: MINIMAL (2026-10-31)・82557 (Ra266)・**E03a の ext2 format (2026-11-01、隔離 NHD に FD の `install` → ext2_format_range、書いて読む・cmp・e2fsck -fn clean、`~/os32-tmp/run/gui-accept/format/`)**・**E01a の park/resume の pf モード (2026-11-01、resume_pending=1・consumed=1・reclaim rc=0、`~/os32-tmp/run/gui-accept/h3/`)** | 2026-10-31 に NP21/W で main 06c1e230 の最小回帰 (ver・自己試験 1748/0・mem 残留 0・guest_tests 21/21)・raw_wait fm/db/log/fault と CUI の CTRL+STOP (kind=3)・v86 -t・recover status は PASS (`~/os32-tmp/run/e-group/guest-06c1e230/`)。ホストは test_hdd_stage1 (format の e2fsck)・sqlite_module_host (MINIMAL の巻き戻し)・h3_park_resume.py が観測を照合する | format: 次のインストール媒体の受入 (隔離 NHD)、park/resume: 次の GUI の受入 |
| T3AB-R1 | T3ab の R1 像の一式のゲスト受入 | 実機の回帰 T3bR は 2026-10-17 に全項目 PASS (閉鎖台帳)。R1 像だけ未実施 | 次の R1 の回 |
| INPUT-V86 | V86 ゲストへのキー配送 | ゲストで配送を確認する手順が無い | TASK_INPUT_HAL。V86 の受入手順を整えた時 |
| INPUT-CUI-BYTES | CUI で GRPH+A・KANA+A が返す生のバイトを前の版と比べる | 前の版との実測比較が残る。**2026-12-18 (pc98emu req348)**: d952d33 の CUI で GRPH+A も KANA→A も 0x61、SHIFT+A=0x41・CTRL+A=0x01。残りは比べる前の版の指定と比べ | TASK_INPUT_HAL の CUI 受入 |
| IO-TIER-LOAD | 音・LAN・入力の同時負荷を 30 回かけて応答を測る | 前景のシェル 1 本では同時に負荷をかけられない | TASK_LAN_BULK 着手時に同時負荷の方法を確認する。HAL 中心期による保留は 2026-12-17 に解除。着手の順は PM が決める。 |
| H-2 | (3) 前景以外の張本人の明示観測 (猶予中に別アプリをクリックしても前景が移らず、形を作れなかった)。(1) は 2026-10-16 に道具を組み替えて PASS、(2) の STOP の連打は 6d5549f で直して PASS (`guest8/H-2b/`) | 観測の形が作れない | 次に gshell の入力・前景を触る段で、観測の手順から考える |

## (iv-c) pc98emu — QEMU の PowerMac

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| HSYNC-SAMESIZE | PowerMac で同サイズ・同 mtime の差し替えを確認する。[設計・受入 §6](../decisions/fs/HSYNC_SAMESIZE_DESIGN.md) | Ra266 は 2026-11-30、NP21/W は req199c で受入済み。PowerMac は hsync の提供待ち | 提供段で宛先 CRC・再起動後の版・再実行時の SAME を照合する |
| PPC-USB-LAN-RELEASE-DUP | ppc_usb_lan/link-sh の正常像で、link の無通信の失効が先に RELEASE を予約した後に上位の close が来る場合 (最初の終了理由が IDLE、run 46030555317 の 7455 rid 17)、ホストに同じ rid の RELEASE が 2 回出ていないか。 | 成功した run は証跡を残さず、失敗の証跡にも gate の RELEASE の記録が無かった。今の製品の挙動の確認で、仕組みは足さない (ユーザー指示 2026-11-28「シングルタスクには不要な機能は実装しないように」)。 | 次に ppc_usb_lan の証跡を取る時 (失敗時か、PM が 1 回だけ証跡を残して回す時) に、IDLE が先着した rid の operator・gate の記録で RELEASE の回数を数える。1 回なら行を消す。2 回なら別の票にする。 |

## v3 の最終段 — 搭載メモリ量と構成ごと

ユーザー決定 2026-10-14: 搭載メモリ量ごとの確認は v3 の最終段まで後回し。それまでのゲスト受入は NP21/W 64MB (`np21x64w.ini` の ExMemory=64、実機 Ra266 と同じ) の 1 構成で回す。8MB の最低条件 (V3_GOALS §3) は目標のまま、その判定をこの段で行う。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| H-4 | 構成別に閉じていないもの — **17MB Cirrus**: 台本 M の全通し (FEP・高位 HostDrv・lease 切替・map 枯渇・trim・STOP)、`e12-17mb-cirrus` の残りの observe (R3 は guard C・20 回・V86 往復・gdi_test だけ)。**17MB planar**: V86 往復後の alias UC の PTE 照合 (h9 再回 §2 は全画面 DISPLAY・SHM lock・font_load_test・旧 token 失効だけ、alias UC は PEGC と Cirrus で採った)。**cirrus-off (fallback)**: 日本語 present・CLIENT/DISPLAY geometry・旧 token revoke・両 SDK 再 attach・alias UC (R1d は gfx200_test・db_test だけ。planar での旧 token / 再 attach は h9 再回 §2 だが fallback 経路での実施ではない)。**8MB planar**: `e12-8mb-planar` の残り (V86 後の alias UC・SHM lock・font_load_test NOSYS 等 — h9 再回 §4・h_small §1 に観測が無く、17MB planar の証拠では代用しない)、`f12-8mb-startup` (同等の試験 mem_map/sbrk_grow/malloc_arena/exec_heap は h_small G-9 で PASS、台本 entry そのものは未実行)。**8MB PEGC**: 台本 M の全通し、`e12-8mb-pegc` の残りの observe、`f12-8mb-startup` (R5 は guard・db・20 回、h9 再回 §5 は G-1〜G-4 と guard D)。**64MB**: (a) 高位 buffer の通過の証明、(b) GUI での再生の park/resume、(c) PEN (CS4231 I9 bit0) と 8237 DMA マスクのレジスタ読み | 時間の都合で各回の M を 17MB PEGC と 8MB planar でしか通していない (h9 再回 §1・§4)。(a) はアプリのページが pool の下から割り当てられ (32MB 超 0 本) 32MB 超に I/O buffer を置く fixture が無い、(b) は GUI で鳴らす fixture が無い (CUI 再生は OP_WAIT に入らない)、(c) は読む API が無い (IMR の変化と STOP 後の解除は PASS)。閉じた分 (R1d・R3〜R6・h9 再回・h_small の対応表) は閉鎖台帳 | Cirrus / planar / cirrus-off / 8MB の残り (8MB で `KDEBUG=1` の起動 — kdebug 部品の load_span (今の値は [08_build §8-2](../08_build.md) の表) が池に収まること — を含む) → 「v3 の最終段」の組 (派生 ini は t2h_cirrus / t2h_8mb、M は `guest_acceptance.yaml` の h-R*-* 行)。(a) → T3 (帯変更、fixture と一緒)、(b)(c) → TASK_PCM_CS4231 |
| GFX-MODES-C480 | 票 TASK_GFX_MODES の Cirrus の受入 (guest_acceptance の gfx-modes-c480): **NP21/W で** GD5430 を有効にした構成で (実機 Ra266 に Cirrus は無い — 表示は Trident と GeForce 6200、RA266 §1-1)、対の kernel と cirrus.mod で 640×480/256 色・下端 479・HW fill/blit・小さい矩形の CPU 代替・終了と CTRL+STOP の後のリレーの戻りと再入場。別の周波数の構成での P480/P400 も | 構成の変更を段ごとに行わずまとめる (PM 決定 2026-10-26、確定設計 GFX_MODES_DESIGN の A10)。未実行は未合格 | v3 の最終段の構成別の関門で PM が採る |

## 装置・像・道具が揃うのを待つ

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| PPC-7450-IDLE-SPIN | PowerMac の 7450 は CUI の空のプロンプトで CPU が空回りする (QEMU で約 101%、7455 は nap で約 19%)。7450 は NAP=0 を正式とする (sys/arch/ppc/kernel_cpu.c の ppc_cpu_power_init、機種設定 nap7450 の既定 0) | QuickSilver (7450) で観測した固まり。MPC7450CE の Erratum 39 (rev ≤2.1、L3E=1) か 49 (rev 2.3) と見られる。機体の rev は未採取。今の G4 は 7400 で確かめられず、QEMU はエラッタを模さない。sys_halt は共通の idle_wait_step を通る (wt/int-ppc-idle 927c748) | PowerPC の PM: 745x の実機が手に入った時に PVR の rev と L3CR を採り、エラッタの回避を足して nap を許せるかを決める |
| PPC-745X-NAP-ERRATA | 7455 の nap の前の手当て: MPC7455CE の 9 番 (L3 が動いている時、nap に入った直後の snoop を落とす) と 18 番 (L2 の先読みが止まる前に QREQ)。nap の前に MSSCR0 の L2PFE を落とし、dssall・sync・isync を置いて、戻りで戻す | 手本は FreeBSD powerpc/cpu.c と MPC7450UM 10.2.4・表 2-33、番号は MPC7455CE Rev 23。7450 は nap を使わない (同じ事は MPC7451CE の 39・49・57)。動く実機は 7400 だけ (7450 の PowerMac3,5 は故障中) で、QEMU でも効き目を確かめられない | PowerPC の PM: 7455 の実機が手に入った時に設計する |
| PPC-MMU-RH | 製品の MMU の実機確認の残り: 7455 (G4 の受入は 1 台だけ)、OF の後の ESCC の配線、ch-a の open と非ページ境界の `map` (窓 0x20) | G4 で切り離しの後の独自の変換・DSI/ISI・DEC・HPT・DMA の cache の同期は動いた ([TASK_PPC_REALHW](ppc/TASK_PPC_REALHW.md) §2)。HIGH_BAT・HID0 の CPU 別の違いは 1 種しか見ていない | 7455 の機械が手に入った時、ESCC を観測できる機械か配線ができた時 |
| PPC-DEC-RATE-G4 | G4 実機の DEC 処理速度 / 対応 G4 | 現用 7400 では確認不可 | PowerPC の PM: 対応機で同一正常像の起動と半速・100 Hz 像の診断・停止を採取 |
| NOFPU-RH | FPU の無い実機 (386・486SX の PC-98) で、判定・SoftFloat の SQLite・x87 のエミュレータを確かめる | 手元に FPU の無い実機が無い (ユーザー 2026-11-16「実機の受入は延期」)。NP21/W の受入は NOFPU-1 で行う | FPU の無い実機が手に入ったとき |
| FEPLEARN-2 | (a) ROFS 上で空・既存の学習 DB への書き込みを断り、システム辞書で変換を続けられること。[学習 DB の設計](../design/kernel/ime/ime_user_store.md#開く手順-fep_user_open) | 現行の mount には読み取り専用の指定がない。(b) は req199 で PROTECTED 3、学習 DB の CRC は不変。大文字小文字違いの別名は Windows で作れず未確認 | ROFS を用意できた時に両方の DB で変換と書き込み拒否を確認する |
| MUCOM-J-WASAPI | MUCOM88 段 J (req136、手渡しの像 a204ebf-dirty、2026-11-30) の演奏を Windows の出力の WASAPI ループバックで録る項目。ほかの項目は全部合格で、soft の演奏・消音は NP21/W の内部出力 (/api/sound?pcm=1)、hw は SSG のレジスタの経過で代えた (~/art/req136/) | pc98emu の機械の既定の出力機器がミュート (MUTE=True、音量 0.26) で、ループバックが全部 0 になる。ミュートは部屋に音が出るため触らず、外すかはユーザーに伺い中 | ユーザーがミュートを外す (または pc98emu に外す許可) と、sampl3・my song.mub の soft・hw を WASAPI で録り直す。内部出力の録音で足りるとユーザーが決めれば閉じる |
| SYNTH-L4 | PC-98・PowerMac の実音源での発音・消音 | PC-98 は段 D（req308）で受入済み。[段 E](../decisions/sound/MIDI_HOST_DESIGN.md) の候補では PC-98 の再受入と PowerMac の実音源確認が未実施。ppc_sndl_host は偽音源を使用 | 同じ候補で PowerMac の製品 HDD への導入・単独起動を確認後、両機種の全 mode で発音・消音を §9 の Pulse・FluidSynth の記録と照合する。聴取はユーザー決定により対象外 |
| I18N-PPC-SCREEN | PowerMac の GUI の日本語の画面 (Start・窓のメニュー・ダイアログ) と、GUI から CUI へ戻った後の文字の色。[I18N_DESIGN](../decisions/gui/I18N_DESIGN.md) | PC-98 は合格 (2026-12-23、pc98emu の req416)。PowerMac の製品の像に GUI が無く、試験の像は RAM root で /etc/system.cfg を書けない | GUI を入れた HDD の PowerMac の像ができた時 |
| USB-HID-NONBOOT | boot を名乗らない USB の鍵盤・マウス (鍵盤とマウスの両方の用途を 1 つの interface に持つ物を含む) の実機 | 実物が無い (ユーザー 2026-12-23「3.ない」)。選び方・入力・返却はホストの検査 input_work_hid で見ている。期待の出所は [USB_HID2_DESIGN](../decisions/usb/USB_HID2_DESIGN.md) §2。両方の用途を持つ物は鍵盤だけが動く | 該当する機器が手に入った時に、挿して入力・抜き挿しを 1 回 |

## その段の前に片付ける

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| GUI-DIRECT-APPS | GUI を 16・32 bpp にする段の前に片付ける物。直接色の親の下で困るアプリ: gdi_test・hwscroll_probe・gfx200_test・paldac の色表、gfxdiag の display・owner・surface・rotate・mode が rc=1、tilemap の既定色 | 親が直接色になると色の表を前提にした診断・アプリが合わない。期待の出所: [GFX_DIRECT_DESIGN](../decisions/gui/GFX_DIRECT_DESIGN.md) の「パレット利用側と色の口」と [GUI_MODES_DESIGN](../decisions/gui/GUI_MODES_DESIGN.md) の「直さない」の表 | GUI を 16・32 bpp にする段の前 |
| DF-NOSPC-REST | tar・wget・install・cdinst の満杯の時の表示と、GUI の edit の保存失敗で変更の印を残す事 | df の段 (2026-12-23) は転送・tee・hsync まで。tar は 01b42c6b2 で不合格 (2026-12-30、req508): 終了値は 1 だが「write error」と「bad checksum」が出て、空き不足と分からない (tar は os32-userland の物)。edit (apps) は H-7 で保留 | それぞれを次に改修する時に、小さい媒体で確かめる |

## 揺れ・検査と道具の側

2 回目が出たら原因を調べる。`CI-DROP-*` と `SPLASH-PROBE-1` は対象の道を触る前に戻すかを決める。

| ID | 何を残したか | 理由・今までの記録 | 次にする事・閉じる条件 |
|---|---|---|---|
| PPC-USB-LANQ-DEADLINE | ppc_usb_lanq/link-sh、両 CPU、ack・保留・解除後1応答・ESC 行、half_line。 / CI の ppc-qemu で時々「deadline guest queued LAN command」(2 回目: 本線 wt/int-rs-p1-0 cdcb83049 の組 8、2026-11-25 — 同じ「echo resumed」の submit で host_rshell が RuntimeError('not ready')、失敗のジョブだけ回し直して success、run 45617975528。変更は文書・移行台帳・棚卸し用の道具だけで無関係。証拠は失敗の成果物 ppc-qemu-failed-8 に残っているはず — 原因を採る) (本線 int-1124d 7dc42bd91 の組 9 の 7455、2026-11-24)。回し直しで通る | 原因は未特定 — 失敗の成果物にゲストの証拠が無かった。QEMU の GEM の受信再開漏れとの関連は未確認。待ちの期限は延ばさない。失敗の証拠を保存して同じ run の全ジョブを回し直す。取り込みは最新 attempt の証拠一式に限る。**2026-12-18 (pc98emu req348)**: d952d33 の像を -icount shift=auto と -icount 無しで各 1 回、全部 PASS (LANQ 44/40 s、HWB 100/93 s、期限は各 180・300 s)。時間切れは再現せず、icount が原因かは未確定 | PowerPC の PM: 失敗の rid と世代から原因を特定し対処後に同列で確認。 |
| PPC-HWB-CMD-DEADLINE | PowerPC の `check-ppc-hwb-commands` の打鍵の受け (hwb_commands_accept.py (旧版 8de9b597d972) の observe — Ctrl+Pause で HW run を止めた後、QMP の send-key (USB のキーボード) で打った「cho retained-…」が画面に出るのを 20 秒待つ所) / CI の ppc-qemu で時々「deadline queued ordinary input」(本線 int-1124d 86c6000ab の組 18、2026-11-24)。回し直しで通る | 原因は未特定 — 失敗の成果物にゲストの証拠が無かった。LAN ではなく USB の入力の道。待ちの期限は延ばさない。失敗の証拠を保存して同じ run の全ジョブを回し直す。取り込みは最新 attempt の証拠一式に限る。**2026-12-18 (pc98emu req348)**: d952d33 の像を -icount shift=auto と -icount 無しで各 1 回、全部 PASS (LANQ 44/40 s、HWB 100/93 s、期限は各 180・300 s)。時間切れは再現せず、icount が原因かは未確定。**2 回目 (2026-12-25、pc98emu req446、main e7596af38 の週次専用の行)**: 「7450/hwb lan poll expected ABORT, got TIMEOUT」。単独で 3 回回して 3 回とも PASS | PowerPC の PM: ppc_hwb_command/link-sh、7450、4組の retained と再 load、hwb_sticky。失敗の QMP・POINT・画面から原因を特定し対処後に4組再確認。 |
| PPC-ATA-GUEST-DEADLINE | ppc_ata_guest/link-sh、両 CPU、read・absent・write・deny、ata_read_lba・ata_write_count。 / CI の ppc-qemu で時々 (同じ組 10・いずれも 7455): (1)「guest stopped or timed out: …/lba/7455/serial.log」(本線 int-1124f 75b1b5d90、2026-11-24)、(2)(3) 253 行の `ATA-TEST metadata=` の assert (a5e6f669b と 85b6af69c、2026-11-24)。7450 の同じ像は通る。回し直しで通る | (3) の証拠 (失敗の成果物の serial.log): write-count の 7455 は `ATA-TEST done` だけで metadata 以下の行が無い — 書き込みの試験の準備 (ata_write_diag.c (旧版 e0f6e79cd2a5) の prepare_disk か mount) が黙って戻った。シリアルの欠けではない。見立て: sys/dev/ata/ide.c の待ち (DRQ の 50 ms ほか) が tick_clock の実時間で数えるので、混んだ CI の TCG で QEMU の IDE の応答が遅れて時間切れの誤り (未確認)。2026-11-25 に準備の各段が `ATA-TEST failed=<段> rc=<値>` を出すように直した。待ちの期限は延ばさない。失敗の証拠を保存して同じ run の全ジョブを回し直す。取り込みは最新 attempt の証拠一式に限る。2026-12-18 の照合 (pc98emu req347): この検査は起動に -icount を付けないので、時間切れは icount では説明できない | PowerPC の PM: failed 段・rc・raw で原因を特定し対処後に8起動と両 RED を確認する。IDE の時間切れ (rc=IDE_ERR_TIMEOUT) なら、待ちを実時間でなく QEMU の応答の回数で区切るか等をユーザーに上げる (期限を延ばす直しはしない)。上の 2 行と同じ系統 (7455 だけ・QEMU の側) かを見比べる |
| PPC-BOOT-RETRY | ppc_boot で link-sh が到達点を欠き、sh が dec_rate で停止した（各 1 回）。いずれも同じ像の再実行で通った。run 46041986041 (本線 1128e の途中、2026-11-27) の ppc_boot core 7455 は OpenBIOS が CD の PPCKERN.ELF を読めず「No valid state has been set by load or init-program」で停止 (OS32 のコードの実行前、同じ像の 7450 は通過)。QEMU のファームウェアの読み込みの揺れと見る (1 回のみ)。2026-12-26 の ext2_format_shell_more (powermac) は OpenBIOS の `milliseconds isn't unique.` の後、OS32 読み込み前に 240 秒進まず時間切れ。単独で再実行し合格。 | A7 の合否外で観測 | os32powerpc が再現条件を調べる |
| FLAKY-PPC-SNDL-EXEC-1 | 揺れる検査: ppc_sndl_exec (powermac) が「QEMU observation deadline expired」で ERROR (140.7 s) / CI run 50439832232 (2026-12-19、候補 505d59bdc) | 製品が同じ次の候補 434ecf7ef の run 50441897708 では通過。原因は未確認 | 本線 PM: 2 回目が出たら原因を調べて直すまで閉じない |
| FLAKY-B04-LIFETIME-PPC-MUT-1 | 揺れる検査: b04_boot_lifetime (powermac) の変異 direct_lan_before_usb が UNDETECTED (RED になるはずの変異が検出されなかった) / pc98emu の週次専用行の変異の回 (2026-12-21、候補 int-1221g df4c5ee)。link-sh の行と並べ、QEMU 2 本で回した時。記録は pc98emu の ~/art/u62-1221g2/summary-r2.txt | 同じ変異を単独で回し直すと 6/6 RED (pc98emu の ~/art/u62-1221g2/alone/summary-r2b.txt)。月曜の週次の main でも RED。原因は未確認 | 本線 PM: 2 回目が出たら原因を調べて直すまで閉じない |
| FLAKY-PPC-LINK-SESSION-PAR | 週次専用 `ppc_link_session` link-sh が、QEMU 2 本を並べた回で「7455/early: missing OUT 0000000b」(291.9 秒) で落ち、単独の回し直しで PASS (257 秒)。シリアルに `HC dead` は無い / pc98emu 依頼 406 (2026-12-22、2341089)。1 回目 | 単独の回し直しで PASS。原因は未確認 | 本線 PM: 2 回目が出たら原因を調べて直すまで閉じない |
| CI-EARLY-PPC-WEEKLY | CI の束の順の変更 (x86 の先発 7 束・後発 1 束、2026-12-13) の後で、ppc_boot と ppc_product_rshell が配布物を使って PASS する事 ([ci_v2](../design/tools/ci/ci_v2.md) の束の節) | ゲストの検査なので手元では回せない (Opus の実装レビューの P3、2026-12-13) | PM: 取り込み後の最初の週次の候補の run で確かめる。**2026-12-18 (pc98emu req348 の照合)**: 2026-12-13 以降に workflow_dispatch の weekly の run が無く、ppc_boot が CI で走った run も無い — 次の週次の run を待つ |
| CI-WAIT-PPC20 | GitHub Actions の push から最後のジョブまで約 28〜32 分。PowerPC の check の 20 組が同時の runner の上限を越え開始が最大 12 分待つ | 組の数は 2026-11-24 のユーザー決定「20組に」 — 変えるならユーザーに諮る | 2026-11-25: 文書・作り直しの道具だけの変更は独立した `ppc-scope` で判定し、統合枝と main でもジョブの `if` で ppc-qemu の 20 組と ppc-compile を飛ばす。PPC が必要な変更の待ち時間は引き続き実測する |
| VERIFIED-SYMBOLS-DISK | VerifiedSymbols が `ambiguous ELF symbol: disk_ioctl` で kernel.map を拒否 | pc98emu の週次で発覚。2026-12-18 の照合 (pc98emu req347): d952d33 の kernel.elf にも disk_ioctl が t と T の 2 つあり、条件は残る | シンボルの扱いと map を調べる |
| HEADER-CHECK-NAMES | ヘッダの注記 11 か所に古い検査名が残る | A7 の合否外。注記も部品の識別値に入るため残した | P8 の候補で hash を見直す時に注記を更新する |
| GFX2-D12-FIXTURE-MODEL | 詳細 1・2 の host fixture のうち、製品を観測していない所を直す: gfx2_planar_landing の alias 期限の照合と変異 (製品の rebind は期限を受け取らないので必ず通る。期待 RED には替えず、期限に固有の期待として後の段で整理する。右の欄の 2026-12-08 の決定)、gfx2_packed_recovery の present の模型 (模型と明記し、fixture 自身を壊す変異 7 件 old_scan_geometry・parent_draw_lost・alias_fresh_deadline・of_saved_physical・packed 3 件を製品の検出の数から分ける)、gfx2_endpoint_restore の新側の起動と gfx2_candidate_window の revoke の注記、gfx2_planar_budget の fixture の now（実 mode_set の待ち引数・stop を観測し、製品の時刻取得は未観測） | Opus のレビュー R2 A・B、R3 C〜E (2026-12-05)。取り込みは止めない判定。2026-12-08 の設計者の決定 (詳細1 §6 の K1a の行): 4面の 2 件 (gfx2_planar_landing の alias の期限、gfx2_planar_budget の now) は、2026-12-06 の棚卸しで設計から外した仕組み (期限・予約) に固有の期待で、製品の rebind と present は期限を受け取らない。K1a はこの期待を期待 RED に替えず、削りもせず、K1a の合格に数えない (数えるのは製品の sid・画素・順を壊す変異だけ)。製品に期限を足して期待を満たす事もしない | 4面の 2 件: 詳細1 の末尾の「後で削る候補」を削る段 (K1a では触らない)。packed の分 (gfx2_packed_recovery・gfx2_endpoint_restore・gfx2_candidate_window): 旧口 (gfx_set_palette_hal など 4 つ) を撤去する段と同じ段 (PM 2026-12-23) |
| GFX2-K1C-P3 | K1c の試験の 3 点: session_switch で切替の前の色を公開の gfx2_palette で入れて §5 B の例を観測する、apply_palette が失敗した時に影と旧 shadow が変わらない、CUI の leave の後の head_info (mode_id=0・connector_mask=1) | Opus のレビュー (2026-12-06) の P3。K1c の取り込みを止める物ではない | K1a-統合 (2026-12-08 の決定、詳細1 §5 の「K1a の段と受入」の C の項)。1 点目 (切替の前の色を公開の gfx2_palette で入れる) と 3 点目 (CUI の leave の後の head_info) は新設の gfx2_pc98_bind。apply_palette を結んだ製品では 0x090000 の影は切替の前も後も 0x110000。2 点目 (apply_palette の失敗で影と旧 shadow が不変) は、製品の口が失敗しないので、既存の gfx2_draw_abi の結線済みの模型に 1 つの場合として足す。draw_bind.c の gfx2_restore_palette16 は確かめた結果、今の形 (GfxBackendV2 の palette → shim) のまま変えない (詳細1 §2.4) |
| GF2-B4-ORACLE | B4 の fixture と MIT nouveau c03c1a1 の ctxnv40.c/.h の直接の照合 (CI は fixture と製品を照合する) | 外部の手本のソースはリポジトリに置かない | `sys/dev/video/geforce/grctx.c` と B4 の入力を変更するとき、PM が記載の MIT 版と直接照合し、変更後の契約を登録する |
| PPC-BUILD-ROOT-ISO | PowerPC の像の RAM の root の ISO が、sh などの USER の bin を変えた後の 1 回の `make ARCH=ppc PLATFORM=powermac IMAGE=kboot-link-sh kernel` で作り直されない (2 回目で入る、2026-11-18 に sh の reboot の追加で踏んだ) | build/ram-root.mk の ROOT_ISO は ROOT_BINS (sh.bin) に依存するが、同じ make の中で sh.bin の作り直しが ISO より後になる順の見込み (未調査) | 原因を直して、USER の bin を変えた後の 1 回の make で ISO と ELF が変わることを試験で確かめたら行を削除する |
| REPRO-1 | CI の成果物の `bin/gshell.bin` が、材料の変わっていない ce30be3 → 5971615 で content_changed になった (ノートの hsync -n、2026-10-15)。2026-10-16 の調べ (sol、`~/os32-tmp/run/tools1/repro.txt`): 手元の clean ビルド 2 回と CI 相当のパスで gshell.bin は一致、配備物 204 個中 202 個が一致 (差は `vmkernel.lz4`・`kdebug.bin` のビルド時刻と CRC で、想定どおり)。再現せず、CI 側の道具の版の変化 [推] | 配備のたびに無関係な差分が出ると、実機に何が入ったかの照合がぶれる | 次に CI の成果物で材料不変の content_changed が出たとき、その 2 回の CI 成果物と rustc の版を比べる |
| X-20 | gtool1 再レビューの P3: (N1) OCR の読めないセルと本物の `?` が文字列上で区別できず `\?`/`.` が一致する — 読めないセルにも私用文字を割り当て一致させない、(N2) は gtool3 で閉じた (launch が `since` を返す)。gtool2 レビューの P3 (G2-4 i686 記述子の照合を check に、G2-5 動いている像と ELF の照合)。abort_target を読む道具 (G-7 で導出に頼った)。h3fix レビューの P3 (mem_stat_test を os32_test_summary に、h3 の layout に gshell.elf の sha、単独 stop の後は stop の capture を trace に、v1 経路の試験)、h1fix の P3 (配備元は target/ の外の注記)。ci-r7 の P3 (配布 CI の照合失敗時に両方の sha256 を CI ログへ tee、ISO / PKG 内の vmkernel.lz4 の照合)、h1c の P3 (PRUNE_STALE に HOSTDRV_DIR を渡す、08_build の deploy-kernel 行に「make all 済みの木で」と gen_deploy_set の OSError 文、deploy.mk の recipe 内コメント)。gtool3 レビューの P3: launch が送信前の consink の例外で止まる (fail closed、害なし)、hold 中に np21w の core_lock が失敗すると鍵が押下のまま残る (`core_busy`、台本 g-G-3 に「ok:false なら同じ seq を hold 無しで 1 回送って離す」を足す、Fable 再レビュー R-2)。R1c の気づき: 試験像 (`kernel-r1`) では `Gui.launch` に `OS32_KERNEL_ELF=build/out/r1/kernel.elf` が要る (注記候補)。h3 の道具: 前景 (RUNNING+in_wait) の fixture を arm するときは先に別窓を前景にする手順が要る | 道具の改善 | 保守 |
| SPLASH-PROBE-1 | 起動の画面の診断の測り (`sys/platform/pc98/splash_probe.c`) の host 試験 `splash-probe-host` を CI から外した (**ユーザー決定 2026-11-20「一度壊れることを覚悟で外して」** — CI の実測で 1 本 約 29 分、x86 の build の一番重い検査)。同じソースは `splash-raster-diag` が組むので、コンパイルと診断の像の照合は残る。外れたのは 1 行の OUT の列の計測 (PL の列・M1) の有限走査と変異 2 本 | 改善 (決定による持越し) | 起動の画面の診断の測りを次に触る段で、軽い形 (変異の数・走査の大きさを絞る) で戻すかを決める |
| CI-DROP-TRIBURST-1 | Trident の連続書き込み (burst) の落ちを偽のバスで確かめる host 試験 `tri-burst` を CI から外した (**ユーザー決定 2026-11-20**、CI の実測で 1 本 約 14 分)。偽のバスの上だけの確かめで実際のカードは保証しない。`tri-burst6` と hwb の台本 (`userland/tests/hw/tri_burst*.hwb`) は残る | 改善 (決定による持越し) | Trident の連続書き込みの調べ (退避の枝 `wt/tri-burst-cr55`) を再開する段で、軽い形 (変異の数を絞る・並列) で戻すかを決める |
| CI-DROP-CDREAD-1 | CD の読み (ATAPI・ISO9660・パッケージの読み) の host 試験 `cd-read-host` を CI から外した (**ユーザー決定 2026-11-20**、CI の実測で 1 本 約 14 分)。旧ハーネスと当時の実測は基点 dafe81642 にある | 改善 (決定による持越し) | `sys/dev/ata/atapi.c`・`sys/fs/isofs/iso9660.c`・`userland/lib/rt/pkg.c` を触る段の前に、軽い形で戻す (外したままその道を変えない) |
| CI-DROP-GFINIT-1 | `gfinit-host` は合成 ROM と模擬バスで初期化手順を検証。**ユーザー決定 2026-11-22「これを外して」** (CI 実測 421 秒)。個別の台本と gfinit*_host.c は残り、gf-runner-host も gfinit_decode.c を組む | 改善 (決定による持越し) | GeForce の初期化・表示 (`kdebug/gfinit*`・`hwdev/gf/`・`drivers/video/geforce/`) を触る段の前に、軽い形で戻すかを決める |
| CI-DROP-GF5-1 | `gf5-host` は温度・ファン・ROM などの制御分岐を host で検証。**ユーザー決定 2026-11-22「これを外して」** (CI 実測 420 秒)。gf5*_host.c と test_gf5.py は残り、fancheck・therm_t1・rom_guard が同じ試験関数を使う | 改善 (決定による持越し) | GeForce の初期化・表示 (`kdebug/gfinit*`・`hwdev/gf/`・`drivers/video/geforce/`) を触る段の前に、軽い形で戻すかを決める |
