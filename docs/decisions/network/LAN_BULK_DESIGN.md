# LAN_BULK_DESIGN — LAN の一括転送 (link の新しい op、/host の LAN 経路を link へ一本化)

> 状態: **現行 (2026-11-14)** — 確定 (astra 起草 r0〜r2、Opus 5.5 の独立レビュー 2 回、ユーザー参加の往復、残りを PM 決定で反映)。段の状態は票 TASK_LAN_BULK が持つ。
> 出所: 往復の版は `~/os32-tmp/run/lan-bulk/` (ISSUES.r0) と `~/os32-tmp/run/lan-bulk-r1/` (DESIGN.r1・r2・final、REVIEW.r1)。Tier との口は IO_TIER_DESIGN。

- 2026-11-14。設計のみ。実装・配備・実測は行わない。
- 照合基点: origin/main `9e39176a`（/home/hight/os32-v3 の git show）。
- PACK.r1.md、ISSUES.r0.md と指定された現行ファイルの該当箇所を照合。保存先はユーザー指定により lan-bulk-r1 に変更。 r1の関係箇所だけを改訂。REVIEW.r1 / R2_REQの決定を優先。新しい口・opは実装済みを意味しない。
- 読取り限定の設計依頼につき preflight --fix-fonts、ビルド、lint、変異試験は未実行。作業木は変更しない。
## r1→r2 の変更
- F1: x86のSW RX/NICをC=16〜22＋制御1へ拡張する段とRAM増分、GEMの制約・調査根拠を追加。
- F2: OPENをVFS呼出し単位に固定、累積closed_ridで台帳を回収。
- F3/R4: linkディスパッチのFG移行をLAN独立段とし、KAPIとの排他を明記。
- F4: VFS待ちからRX/lan_bulk_stepを直接駆動し、入口のFG1契約に従い、HLTしない。
- F5: grantを転送全体の通し番号にし、burst境界の全ACK待ちを撤去。
- F6: ゲスト保存は通し番号順、穴の後ろはRAM保持。
- F7: ゲストディスクへの一括コピーを初版の遅延合否対象から除外。
- F8: io_slice/IO_DONE/MORE/WAIT/io_clock_usへ統一、bulk_work.cをLAN所有、io-tier D6は削除する契約。
- F9: 1枚37〜104µsの推定から初期予算440µs/4枚をLAN側で定義。
- F10: Bを送受信2ファイルへ分割、状態・遷移・C実体のhost試験を追加。
- F11: NIC取り込みは既存FG、IRQ0に残るlink dispatch/82557救済を区別。
- F12: 照合基点をorigin/main 9e39176aへ変更。
- F13: 1フレーム以内のreadはOPENEDに本文とclose結果を同梱、CLOSEを省略。
- U1/U2: 共通遅延合否を確定、同じ道具で非転送基準を先に測定。Tier初版は案B（FGのみ）。

## 1. 決定と r0 の閉じ方
|決まったこと|r0|
|---|---|
|本文領域1024B固定、末尾はlenで有効長を示す|Q4 本文長を閉じる|
|輻輳制御なしで実装し問題を測る、受け手creditは必須|Q5 方針を閉じる|
|同一セグメント内のみ、外へはホストサービス経由|Q5 適用範囲を閉じる|
|/host の全LAN操作をHost Services、link 0x88B5の新opへ統合|Q1 を閉じる|
|旧LAN SFS形式は互換もfallbackも作らず、HostDrvの機能は残す|Q7 LAN移行を閉じる|
|serial SFSは現形式のまま、リンク未確立時の逃げ道、一括転送外|Q7 serialを閉じる|
|OPENでパスを一度送り、以後ID。フレームACKとclose完了応答を分離|Q10 操作単位を閉じる|
|書込み完了はホストOS受理＋close、fsync不要|Q10 完了意味を閉じる|
|offsetはu32、バーストACKに書込み失敗を載せる。TRUNC・作成・closeは一度|Q6/Q10 を閉じる|
|creditはホストpwrite／ゲスト保存先への書込み完了で返す|Q5/Q10 返却時点を閉じる|
|速度と入力・表示遅延を受入、100Mbpsで8.75MB/s。共通合否はp95≤50ms・max≤100ms、非転送との差も記録|Q9 数値も閉じる|
|Tier初版は案B（FG協調点のみ、IRQ出口なし）。一括転送はTier2、µs予算でフレーム境界復帰|Q8/Q9 境界を閉じる|
- Q2/Q3、Q4のN、Q8の換算は以下の推奨で具体化。測定後の調整は実装判断とする。
- セキュリティ、9801互換、固定CPU配分率は扱わない。整数演算のみ。

## 2. 線上形式と操作の寿命
- Ethernetの型だけBE、既存link 20Bと以下の整数はLE。byte accessorで直列化する。
- sess/epoch/peer検証を共有。新opは既存DATA/WDATAのGBN・8KiBリング・256B creditと別窓。
- 提案op: 12 OPEN、13 OPENED、14 BULK_DATA、15 BULK_ACK、16 CLOSE、17 CLOSED、18 PROBE、19 FS_META、20 FS_RESULT。
- 新opのflags/seqは0。ackは要求側が受領済み終端結果（CLOSED、FINAL/失敗OPENED、FS_RESULT）の累積closed_rid、応答側は0。ridはOPEN/OPENEDで要求ID、他はホスト採番の非0転送ID。
- OPEN.ver=1。LISTのos32.fsにbulk-v1を広告。未対応は明示エラー、旧LAN SFSへ戻さない。
- 以下は線上配置を示す記述用構造体。byte配列なのでpaddingなし。実装ではパケットを構造体castしない。
```c
struct BulkOpen { u8 ver, direction, flags, nmax; /* 16B＋path、@0: dir 0=host→guest,1=guest→host */
    u8 offset_le[4], size_le[4];    /* @4,@8: 開始位置・要求長 */
    u8 path_len_le[2], rx_slots_le[2]; /* @12,@14: path 1..255B(NULなし)、枠1..32 */
}; /* pathが続く。flags bit0=CREATE, bit1=TRUNC。rid=要求ID */
struct BulkOpened { u8 status_le[4], id_le[4], size_le[4]; /* 20B＋本文、@0,@4,@8: status/ID/実長 */
    u8 nmax, mode, rx_slots_le[2];  /* @12,@13,@14: mode bit0=FINAL_INLINE */
    u8 data_len_le[2], reserved[2]; /* @16,@18: 0..1024、予約0。本文が続く */
};
struct BulkData { u8 burst_le[4], offset_le[4], len_le[2], k, n; /* 1036B、@0,@4,@8,@10,@11 */
    u8 bytes[1024]; /* @12: len=1..1024、末尾余白0、k=0..n-1 */
};
struct BulkAck { u8 base_frame_le[4], received_le[4], written_le[4]; /* 24B、@0,@4,@8 */
    u8 grant_le[4], status_le[4], failed_offset_le[4];  /* @12,@16,@20 */
}; /* base未満は累積written、bitmapはbase相対、grantは排他的右端、status負で失敗 */
struct BulkClose { u8 abort_le[4]; }; /* 4B: 0=正常、1=中断 */
struct BulkClosed { u8 status_le[4], written_bytes_le[4]; }; /* 8B: @0,@4 */
struct BulkProbe { u8 base_frame_le[4]; }; /* rid!=0は4BでACK再提示、rid=0は本文0B */
```
- burstは0始まり。stride=nmax×1024、offset=OPEN.offset+burst×stride+k×1024。
- n=min(nmax,残りフレーム数)、lenは最後だけ短い。加算前にsize≤UINT32_MAX-offsetを検査。
- 最大ファイル長0xffffffff B、u32を周回させない。VFSのint戻り値を超える単一呼出しは分割する。
- READは開始時長で範囲を固定、途中短縮・読出し失敗はエラー。スナップショット保証はしない。
- OPENはVFS read_stream/write_stream等の呼出し1回が単位（ファイルopen寿命ではない）。同時1転送、完了後に次を許可。cpは1回read完了→writeで2本常駐を要さない。
- OPENの鍵=(sess,epoch,要求ID)、本文も照合。重複は同じOPENEDを返しTRUNC/CREATEを再実行しない。
- 同一世代で転送IDを再利用しない。失敗OPENも記録、ID枯渇時は新規受付を止めて世代更新。
- receivedはRAM受理、writtenはpwrite_all成功／ゲスト保存完了。receivedだけで送り手の再送本文を解放しない。
- ホストは1KB単位でpwrite_all、短いwriteは残りを継続。途中失敗は即ACKに載せ、次burstへ進まない。
- ゲスト保存はnext_writeから順に実行し、穴の後ろはRAM保持してwrittenにしない。一括コピーはディスク保存、通常/host readは呼出し側bufferへの順次引渡しでcredit返却。
- 全written後にCLOSE。ホストはclose結果をCLOSEDに載せ、closeエラーを成功にせず再closeもしない。
- 中断は未完ファイルを残し部分バイト数を返す。自動再OPEN/TRUNC・自動serial切替はしない。
- 要求ridはbulk/META共通の非周回連番。CLOSED受領を次の要求のack=closed_ridで累積通知し、ホストはwatermark以下の台帳を回収（飛行中＋直前の1〜2件）。古い要求はwatermarkでSTALE、再実行しない。 次要求がない時もrid=0・本文長0のPROBEを「closed_rid通知だけ」として送れる。転送ID付きPROBEは従来どおり本文4B、rid/長さの不一致は拒否する。累積値は連続完了済みまで、未発行/未完了ridを越す通知は拒否。300KBを1KBずつ読む300呼出しもBUSYにしない。
- READ実長≤1024BはFINAL_INLINE OPENEDに本文とclose後statusを載せ、CLOSE不要。失敗なら本文なし、0Bも対応。再送OPENへ同じ本文/結果を返すため最大1KBを回収まで保持。WRITEは通常手順。
- 再起動・世代変更はSTALE。永続的exactly-onceは保証せず、完了不明を返す。旧IDで新規操作を起こさない。
- /hostのstat/list/mkdir/rmdir/unlink/rename/syncもFS_META/RESULTへ移す。METAはver u8, kind u8, reserved u16, count u32, cursor u32, bodyの順、整数LE、pathはu16長＋bytes。
- RESULTはstatus i32＋next_cursor u32＋件数u16＋予約u16＋長さ付きレコード、全体≤1400B。listはページ化。METAは既存rid台帳で重複抑止、200ms再送。
- HostDrv利用側機能・常駐/host・hsyncを新transportへ接続。serial SFSとネットCDを退行させず、旧LAN SFS利用者を列挙してから旧経路を撤去する。
## 3. 選択再送・credit・優先順位
|項目|推奨|
|---|---|
|方式|最大32枠のスライド窓＋bitmap選択再送。burstは番号付けだけでACK待ち境界にしない|
|N/C|N=1..32、標準8。C=1..32は独立、Ra266は16/22比較。N=8でも複数burstを飛行させる|
|RAM|送信/受信ともC×(1024+約16)B、C=3/16/22で各3.05/16.25/22.34KiB。1転送の逆方向用領域は共用可|
|追加RAM|base/grant/bitmap等≤128B、台帳2×約64B＋短read再提示1024B。NIC/SW queueは別|
|再送|NIC受理から200msで未receivedだけ、5回無進捗で停止。TX未受理は1秒、新着雑音で延長しない|
|保存待ち|received済みは200msごとPROBE、5秒written無進捗で失敗。ゼロcreditも同じ|
|ACK|保存2枚ごと／grant使切り／穴／失敗／PROBE／転送末尾で即時、他は最大1ms|
- 通し番号f=burst×nmax+k。total=ceil(size/1024)、baseは先頭未written、grant=min(total,base+C)。初期grant=min(total,C)、送信はf<grantのみ。N境界でも止まらない。
- ACKはbase未満を累積保存済み、baseから32bitを選択状態として表す。旧baseのACKは絶対番号へ戻してマージ、bitmap/累積状態を後退させない。grantは最大値で統合し加算しない。
- base≤grant≤total、written⊆received、ACK対象は送信済みであることを検査。転送ID/世代違いは拒否。消費前に枠を解放せず、再送で権利を二重消費しない。
- 受信重複は再保存せず現ACKを再提示。ゲストはnext_write順、ホストも穴がある間grantを先送りしないためC枠以内。最後のACK消失はPROBE/重複DATA、CLOSED消失は同じCLOSEで回復。全written後にCLOSE、closed_ridまで完了応答を保持し回収後もID水位を残す。
- 制御とrshell/gshell通知を先に選択、bulkは1フレームごと再選択。TX FIFOへbulkを大量予約しない。
- NIC/SW RXとも制御用最低1枠（NE2Kは最大フレーム6ページ）確保。既存DATAとbulkは共通allocatorから容量予約し二重広告しない。
- 初版はbulk中の非制御DATA窓を絞る。通知ACKはbulk creditから独立（現link.c:256と整合）。
- 制御連続時も8フレーム選択ごとにbulk1枚を候補に戻す。Tierでの最低機会は将来scheduler側が保証する。
```c
struct bulk_tx { u32 total, base, next, grant, recv_bits, done_bits, due_us; u8 state, retries; /* C個の再送slot */ };
struct bulk_rx { u32 total, base, next_write, grant, recv_bits, done_bits, due_us; u8 state; /* C個の保持slot */ };
/* bitmapは各base相対、期限はio_clock_us、相対期限<2^31µs。本文はwrittenまで保持。 */
```
|状態→事象|遷移・所有者|
|---|---|
|OPEN_WAIT→OPENED|TX/RX初期化、INLINEならDONE。重複OPENはホスト台帳で結果再提示|
|ACTIVE→DATA/ACK|RXは検証/保持/順次保存、TXはbase/grant更新・未送信補充、双方ACTIVE|
|ACTIVE→RTO/保存失敗|欠落だけ再送、上限/IO失敗はFAILED。全writtenでCLOSE_WAIT|
|CLOSE_WAIT→CLOSED|DONE、次要求でclosed_ridを通知。期限なら同CLOSE再送、世代変更はSTALE|


## 4. CPU と線上の予算（推定、実測値ではない）
- 8,750,000B/s=8545 DATA/s。266,000,000/8,750,000=30.4 clk/BがCPU全量の上限。
- DATA線上長=14+20+12+1024+4+8+12=1094B、本文効率93.6%。ACKは最小84B、2枚に1ACKなら合算約96.4Mbps。
- 1枚に1ACKでは合算約100.5Mbps、半二重の目標を超える。全二重では方向別帯域も記録する。
- LANの追加CRC32は省く。Ethernet FCSをNICが検査する前提で媒体破損を検出する。RAM/ソフト破損まで保証するものではない。serial CRCは維持。
|処理|仮予算clk/B|検証するもの|
|---|---:|---|
|NIC/DMA buffer→SW frame→bulk slot→保存先buffer|3コピー×1..3=3..9|実経路のコピー数、cache冷温、借用buffer寿命|
|PIO/DMA管理|DMA 1..3、PIOは別実測|NE2KのI/O待ちをmemcpyから推測しない|
|ヘッダ検査・bitmap・ACK生成|1500..3000clk/frame≒1.5..2.9|異常経路も測る|
|IRQ入口・回収|1000..4000clk/IRQ≒1..4|1IRQ/frame仮定、RX/TX別IRQなら増加|
|保存先FS処理・協調切替|3..8|同期ディスク待ちとCPU busyを区別|
|DMA合計|約9.5..26.9|残り3.5..20.9clk/Bを入力・表示等へ、保証値ではない|
- TXは読出しbuffer→再送slot→送信frame→NICの2..3コピーを計上。両方向を別測定。
- 1DATA/IRQなら約8545 IRQ/s、ACK/2もRX IRQなら約12817/s、別のTX完了IRQがあればさらに増える。
- 100Hzだけの駆動でC=3なら最大約307kB/s。短周期化後はコピー・PIO・ディスク・Python送受信が律速候補。
- C=3で目標達成に必要な補充周期≤351µs、C=8でも≤936µs。旧2.2ms周期が残れば8枚で約3.72MB/s。
- 合計9.5..26.9clk/B×1024/266≒37..104µs/枚（概算を丸め約40..110µs）。初期budget=440µs、max_units=4。io-tierはこの値を引用し独自値を置かない。
- 旧往復2.2msの目安なら必要C=ceil(8.75MB/s×2.2ms/1024)=19、余裕を含め16〜22を比較。GEMの4枠経路/C=3のままではこの条件で目標未達、PPCはC内の実測値を記録。
- CPU不足で未達なら内訳を報告する。入力・表示遅延を犠牲にして速度だけを合格にしない。
## 5. Tier との口・前景駆動・排他
```c
#include "sys/kern/io_work.h" /* io-tier A1所有。LANはio_sliceの内部を複製・参照しない */
int io_slice_begin(struct io_slice *s, u32 budget_us, u32 max_units); /* A1の口 */
int lan_bulk_step(void *transfer, struct io_slice *s); /* IO_DONE/IO_MORE/IO_WAIT/負値 */
/* bulk_work.c（LAN所有）。io_slice_beginの失敗は転送エラーへ。時計の取得はA1に任せる。 */
static void bulk_idle_work(void) { struct io_slice s; int rc=io_slice_begin(&s,440,4); if(rc<0) fail_clock(active); else lan_bulk_step(active,&s); }
int bulk_init(void) { return idle_work_register(bulk_idle_work); }
int link_fg_enter(void) { irq_state f=irq_save(); int ok=!link_busy; if(ok) link_busy=1; irq_restore(f); return ok; }
void link_fg_leave(void) { irq_state f=irq_save(); link_busy=0; irq_restore(f); }
/* kapi_link_update: 各操作の既存 cli 区間で確認・更新する（末尾の E0k の取り下げを参照）。 */
int link_dispatch_fg(struct io_slice *s) { if(!link_fg_enter()) return IO_MORE; int r=dispatch_rx_timers_tx(s); last_link_fg_jiffy=tick_count; link_fg_leave(); return r; }
void link_irq0_rescue(void) { /* IRQ0内、共有busyでFGと排他。既存の限定処理のみ */
    if ((u32)(tick_count-last_link_fg_jiffy)>=10 && link_fg_enter()) { link_tick(); link_fg_leave(); }
}
int host_wait_round(void *t) { /* 擬似コード。共通FG1待ちからだけ呼ぶ */
    struct io_slice s; int rc=io_slice_begin(&s,440,4); if(rc<0) return rc;
    if(nic->fg_service && io_slice_take(&s)) { rc=nic->fg_service(); if(rc<0) return rc; }
    net_rx_ingest_fg(&s); link_dispatch_fg(&s); rc=lan_bulk_step(t,&s);
    fg_service_input_display_once(); /* キーを入力queueへ格納するだけ。描画/アプリcallbackなし */
    return rc; /* IO_WAITでも次周のNIC/期限を確認。HLT/idle_work再帰なし */
}
int host_vfs_wait(void *t) { return fg1_wait_rounds(t,host_wait_round); }
/* fg1_wait_roundsは共通FG1待ちの仮名。終端/負値まで有限のroundを繰り返す。 */
int lan_bulk_step(void *t, struct io_slice *s) { /* 擬似コード、所有者単位の印 */
    irq_state f=irq_save(); if(bulk_busy(t)) { irq_restore(f); return IO_MORE; }
    set_bulk_busy(t,1); irq_restore(f); int rc=bulk_advance(t,s);
    f=irq_save(); set_bulk_busy(t,0); irq_restore(f); return rc; /* 全終了経路で解除 */
}
```
- 口はio-tierと同一、時計はio_clock_us（AC-TIME-4）、x86 TSC/PPC TBはそのprovider内に隠す。io-tier D6は削除する合意で、本稿から別設計ファイルは書き換えない。
- io_slice_takeは時間・総unitsを開始前に検査、RX取り込み/link処理/bulkで同じsliceを使い途中で予算を作り直さない。frameを再カウントしても安全側。最後の1単位超過を測り、次回は実測上限で開始可否を判断。
- 現NIC取り込みはnet_rx_idle/net/rx_work.cで既にFG。link dispatchの通常経路をFGへ移すが、FGが10 jiffy（100ms）linkを回していなければIRQ0で既存link_tickを1回実行する救済を残す。busyなら実行せず次回に持ち越す。nic.cの既存e82557限定回収も維持。
- KAPIは短いcli区間でhandleを確認・更新し、区間をまたぐ世代は再確認する。FGはbusyのまま待ち・アプリcallback禁止。E0の不変条件は「通常FG＋既存IRQ0救済、共有busyによる単一所有」。IRQ0は救済条件成立時だけlink状態を進め、他はpending/時刻を記録する。短いirq_saveはbusy/pending受渡し用、NICのticking guardと相互待ちしない。救済は新bulk/保存処理やTier dispatcherを実行せず、新opはFGへ保留する。
- JはAC-CTX適合入口から共通FG1待ちを使い、終端/負値まで有限のroundを反復する。IRQ・共有busy/lock保持・再入状態では待たず、条件不成立はエラー。IRQ出口dispatcherは作らない。
- Tier前の登録はidle_workの1本、4枠満杯は初期化失敗。VFS待ちは直接駆動で進め、IO_WAITも再受信/期限を確認しHLTしない。lan_bulk_stepは自身のbusyを持ち、入れ子では状態・sliceを変更せずIO_MORE。Tier導入後も同じstepを使う。
- 段GでNetNicOpsにint (*fg_service)(void)を追加、NE2K adapterはne2k_bh（リングPIO読出し・tx_dequeue・reinit）の予算付き1単位を接続する。各adapterは不要時の無処理を定義。待ちloopはこの口→net_rx_ingest_fgを毎周回し、下半分の時間もslice経過に含め、無制限走査にしない。
- 通常/host readのメモリ引渡しを予算化する。ゲストディスクへの一括コピーは同期保存が超過し得るため初版の入力・表示遅延合否から除外し、時間を別記する。ホストpwrite待ちは通知loopを止めないworker/完了キュー方式とする。
- RTOは割込禁止中も経過するio_clock_usで判定、clock失敗は継続せずエラー。時計換算にlibgcc依存64bit除算を導入しない。

## 6. W2 へ渡す容量契約
- ARCH_COMPAT_CONTRACT §5: AC-NET-1はadmission/消費、AC-NET-2は総走査＋時間＋単一RX所有、AC-NET-3はRTO/close ACKの予約。W2担当へ本案を渡して確定する。
- C=min(32,NIC予約可能枚数,SW予約可能枚数,保存待ちslot数)。段の容量を足さず、許可済み未着分も予約に含める。
|NIC/段|固定DATAの換算|Nとcredit|
|---|---|---|
|NE2K 256Bページ|管理4+Ethernet14+link20+bulk12+本文1024+FCS4=1078B→5ページ|C≤floor((空きページ−制御6ページ−他予約)/5)|
|e82557 slot|短い末尾も1slot、制御1slotを確保|C≤空きslot−1−他予約、byte換算で枠を増やさない|
|GEM条件4×1514B|4枠から制御1を除き最大3枚|C≤3、N=8でも初期grant=3、保存に応じ増加|
|x86共通SW RX|現RX_SLOTS=4→link用23枠（C22＋制御1）|SFS用queueは4を維持、上流NICも拡張|
- 4×1514BはPACKの経路容量条件で、GEMハードdescriptor総数と同一視しない。P1gのSHA照合はW2/F5で行う。
- 1枠しかない段ではbulk停止。旧byte/256−12・1枚6pageと新枠予約を二重課金しない。
- H1でx86 link SW queueを4→23へ（+19×(1514+4)=28,842B）、受信bulk slotはC3→22で+19×1040=19,760B。送信slotも増やすなら別に同量、両方向同時確保しない初版は共用する。
- H2で82557 RFDを8→23、stride1552なので+23,280B。現DMA16KiBに収まらずRFD_OFF1616+23×1552=37,312B、64KiB境界を跨がない領域へ（確保単位64KiBなら増分48KiB）。登録/再開/周回試験も変更。
- NE2KのC16/22には5C+6=86/116ページ（22,016/29,696B）のRX領域にTX・管理分も要る。16KiB機は不可、32KiB機だけ実配置を照合して増枠、未達機は実Cを記録。10Mbpsに100Mbps目標を課さない。
- GEMは現gem.h:176–177が32descriptor/28公開、4枠は経路制限。まずSW/adapterを23枠へ広げればハードring増設なしでC22を狙える。さらに32→64ならdescriptor+512B、buffer+32×2048=64KiB、pool配置変更・DMA同期の再検証が必要。
- HW3資料: [Sun Platform Notes 806-3985-10](https://docs.oracle.com/cd/E19455-01/806-3985-10/806-3985-10.pdf)はGEM driverを説明するがRX ring最大値は確認できない。[OpenBSD gemreg.h:164–172](https://github.com/openbsd/src/blob/master/sys/dev/ic/gemreg.h#L164)（BSD許諾）の符号化は32〜8192。これは手本上限でApple派生の保証ではなく、メーカーの該当register資料・実機照合を増設のゲートとする。GPL実装は根拠に使わない。 H3でGEM経路容量を確認・拡張、上限資料が得られない/増設不可の間は「Cの範囲で出る値を記録」。W2担当と照合してから容量保証を確定する。

## 7. 先に測るものと実機計画
|新規道具|測定|
|---|---|
|userland/commands/lanbench.c|memcpy/CRC32、1KiB/4MiB、整列/非整列、cache冷温、空ループ差引き|
|net/bulk_probe.c|RX入口→dispatch→保存完了、コピー別cycle、IRQ数、CPU busy、最長非yield|
|tools/lan_bulk_bench.py|4MiB両方向、N=1/2/4/8/16/32、欠落注入、通知往復、CSV回収|
- Ra266でまず現行経路の受信1枚費用と保存先単体速度を測る。その後bulkの各条件を5回、中央値と最悪値を残す。
- CPU使用率=busy cycle/経過cycle。idle/IRQ/foregroundを排他的集計し、I/O待ちと二重計上しない。
- 遅延試験の1回のVFS read/writeは≤32KiB（合計4MiB）、各呼出しの間にアプリを進めて表示する。fg_service_input_display_onceはキーの入力queue格納だけで表示しない。同じlan_bulk_bench/lanbenchで非転送時の入力→応答/表示を先に測定。次に4MiB転送中にrshell入力・gshell更新を20回/s発生、p95≤50ms・max≤100msを唯一の共通合否とし非転送との差も併記。io-tierの増分p99≤2ms/max≤5msは参考記録へ下げる。
- payload速度、closeまでの総時間、cache条件、NIC、SHA、budget、N/C、drop/再送数を記録。異なる時計の片道差を計算しない。
- Ra266の8.75MB/sなら4MiB本文約0.479秒。NP21/W 10Mbpsの70%は0.875MB/s・約4.79秒、DATAのみ媒体下限約3.59秒。
- NP21/Wはエミュレーション費用を分け、速度だけでRa266を否定しない。正確性・遅延・容量試験の先行環境とする。
- 実装後にNP21/W停止→配備→再起動。Ra266の物理操作は担当へ依頼。本ラリーで実行しない。

## 8. ファイル割当と段（各ファイル1段・1実装者）
|段|ファイル（新/変更、概算行）|機能・依存／並列|
|---|---|---|
|A|net/bulk_wire.h 新180|形式・定数・内部口、最初に固定|
|B1|net/bulk_tx.c 新280|送り手・再送timer、A後|
|B2|net/bulk_rx.c 新280|受け手・順次保存・ACK、A後B1と並列可|
|C|tools/host_bulk.py 新350|ホスト台帳・fd worker接続、A後B1/B2と並列可|
|Cw|tools/host_bulk_io.py 新160|pwrite/close workerと完了キュー、Cの口確定後|
|D|sys/net/link_rx.inc 変更60|新op長さ/世代検証・dispatch、B後|
|E0a|sys/net/link.h 変更50|通常FG＋IRQ0救済の単一所有口/不変条件、A後|
|E0b|sys/net/link.c、sys/net/link_rx.inc 変更180|通常dispatchをFG化・共有busy/最終FG時刻・救済、E0a・H1後（改め: E0b の欠けの補い・E0c のレビューで決めたこと を見る）|
|E0b 試験|link の実体と実キュー|DATA → ACK の救済で ACK だけを抜く。予算切れなら両方を残して期限処理を進める。先頭取り出し・予算判定削除の各変異で失敗|
|E0k|取り下げ|KAPI は既存の短い cli 区間を維持|
|E0c|sys/net/nic.c 変更100|IRQ0の10jiffy/busy条件付きlink救済、既存RX接続、E0b/G後|
|E0c 試験|hostsvc-boot: `hostsvc_boot_host.c (旧版 7fe738067b67)`|通常 FG 駆動と 10 jiffy 無活動時の IRQ0 救済を検証する|
|E0c 試験|hostsvc-nic: `hostsvc_nic_host.c (旧版 fbeb1c91b642)` の `link_tick()`・`test_hostsvc_nic.py (旧版 144988ea1d46)`|通常 FG と IRQ0 救済の駆動・変異を分けて検証する|
|E0c 試験|net-rx-work-host: `net_rx_work_host.c (旧版 0d7823568fbf)`|FG の LINK 消費と 10 jiffy 救済を検証し旧 wrapper 保証との世代差を解消する|
|E|sys/net/link.c 変更100|失効・送信優先・bulk接続、共有予約と WINDOW・OPENED/ACK の送出、D/E0c後。G1・H2・H3 の容量の口の後 (未着の NIC は従来の rx_credit_bytes)（改め: G1 の実装で設計者が決めたこと を見る）|
|F|tools/host_agent.py 変更100|bulk dispatch・LIST・送出、C後Eと並列可|
|G|sys/net/nic.h 変更70|W2容量予約・予算口とNetNicOps.fg_service、Bに先行可|
|G1|sys/dev/net/ne2000/nic_lgy98.c 変更60|GEM の共有 FG は H3 へ。NE2Kのfg_serviceをne2k_bhへ接続、G後（adapter所在を実装時照合）（改め: G1 の実装で設計者が決めたこと を見る）|
|H/H1|sys/net/nic_rx.c、sys/net/nic.h 変更180|既存FG取り込み維持、link23枠・SFS4枠、G後（改め: E0b の欠けの補い・E0c のレビューで決めたこと を見る）|
|H1 試験|nic.h の公開口から実キューを操作|途中取り出し後の FIFO・空き枠再利用、reset 後の再充填、SFS 指定の拒否を確認。添字復元・protocol 判定の削除で失敗|
|H2a|sys/dev/net/e82557/e82557_regs.h 変更30|RFD23・DMAサイズ、G後|
|H2b|sys/dev/net/e82557/e82557_desc.c 変更100|ring初期化/周回/回収、H2a後|
|H2c|sys/dev/net/e82557/e82557.c 変更60|DMA領域確保・境界検証、H2b後|
|H3|sys/platform/powermac/nic_gem.c 変更120|GEM の fg_service 結線と4枠経路のadmission拡大、G/W2後（改め: G1 の実装で設計者が決めたこと を見る）|
|H3 試験|gem-adapter-host: `gem_adapter_host.c (旧版 fdfc9d80457b)` の `_start()`|公開 credit から満杯・解放・wrap を検証し、23 枠の受入を別に置く。tick 側 RX 所有を維持|
|I|net/bulk_work.c 新180|io_slice_begin/idle_work・bulk自身の再入guard、B1/B2/H/E0cとio-tier A1・A3・T1・T2後、LAN専有|
|J|fs/hostsvc/hostsvc.c 新380|VFS OPEN・fg_service/RXを回す共通FG1待ち、I/G1とio-tier A1・A3・T1・T2およびAC-CTX受入後|
|K|tools/host_fs_meta.py 新250|stat/list等、A後並列可|
|L|sys/fs/serialfs/serialfs.c 変更80|serialを残す経路整理、J後|
|M|tools/lanfs_host.py 変更60|旧LAN起動撤去・移行エラー、F/K後|
|N|net/bulk_probe.c 新150|測定hook、B/H/I後|
|O|userland/commands/lanbench.c 新180|ゲスト測定、N後|
|P|tools/lan_bulk_bench.py 新220|ホスト測定、C後並列可|
|Q0|tests/support/fixtures/lan_bulk_host.c 新350|実bulk_tx/rx.cを偽NIC/時計/保存先で駆動、A後B1/B2と並列可|
|Q|tests/net/lan_bulk.py 新300|Q0をhost compilerで組み実行・Python peerと共通vector・変異、Q0/C後|
|R|tests/net/lan_bulk_capacity.py 新250|容量・予算・変異、G後Hと並列可|
|S|userland/tests/lan_bulk_test.c 新220|実guestのVFS・通知・再起動、J後|
- 表のBはB1/B2両完了を指す。同一ファイルは直列、B1/B2/Cは共通ベクトルで突合。QのCHECK inputsにC実体・ヘッダ・harnessを列挙、source文字列検査で代用しない。
- mount/HostDrv/hsync/netcd/起動CLI/ビルド登録の呼出し元は統合前にrgで棚卸しし、実ファイル1個につき補助段1つ（20..100行）を追加。今回の読取指定範囲外なので所在を確定扱いにしない。
- /hostと旧LAN SFSの全利用者移行までMを完了にしない。NIC adapter変更はW2担当が同様に分割。Tier本体は発注しない。

## 9. 受入→試験→変異
|受入|host/ゲスト試験|変異（runtime RED）|
|---|---|---|
|LE/長さ/末尾/上限|共通byte vectorをx86/PPC、0/1/1023/1024/1025B、4MiB、u32境界|LE反転、len検査除去、offset周回|
|OPEN/CLOSE/回収|300回1KB read、cpのread→write、CLOSED/INLINE欠落と遅延旧OPEN|watermark照合除去、未完了rid回収、再TRUNC|
|選択再送|N=8/C=22で境界を跨ぐ、穴/最終ACK欠落、旧base ACK|burst待ち復活、grant加算、bitmap基準誤り|
|保存後credit|順不同受信でもguestの書込みoffsetは昇順、部分write/ENOSPC/close失敗|穴を越して保存、receivedで返却、status無視|
|制御枠・単一RX|4枠満杯と通知併走、NE2K境界、他窓同時予約|制御予約除去、二重広告、予算reset|
|FG排他・予算|link/bulkのbusy・KAPI/IRQ、共通FG1待ち、440µs/4単位。IF/EE許可と復帰はarch入口/出口で検証|busy解除漏れ、bulk入れ子実行、HLT、入口/出口のEE復帰誤り|
|IRQ0救済|syscallなし30秒の計算中もセッションがSTALEにならない、10jiffy境界・busyなら不実行|救済削除、busy無視、閾値誤り|
|待ち内進行・通知|NE2KのPIO/TX/reinit進捗、≤32KiBごとのアプリ表示、rid=0/本文0B通知|fg_service欠落、待ち内描画、PROBE長さ検査除去|
|/host機能・経路|全VFS操作、常駐＋hsync、HostDrv、serial、CD退行|LAN fallback復活、経路選択誤り|
|内容と性能|4MiB両方向照合・hash、同一道具の非転送基準→転送p95/max、短read1往復|INLINE close前成功、再提示本文欠落、max記録欠落|
- 共通遅延合否は通常/host転送と入力・表示の併走。ゲストディスクへの一括コピーは初版の遅延合否対象外（内容/順序/credit試験は対象）。性能は実機、変異は偽時計/NIC/保存先のC実体でruntime RED、anchorは一意。
- 実装段は変更試験だけ--mutate、対応ビルドとlint。全mutation/check-changedは実行せずCIの担当とする。

## 10. 未決と実物との照合
- ユーザー判断の未決 **0件**。p95≤50ms・max≤100ms、非転送時との差も併記を採用済み。GEMのメーカー上限資料照合は実装ゲートでありユーザー判断ではない。 N/予算調整、W2確定、棚卸し、実測は担当工程の作業とする。
- 実物との食い違い **2件**（設計による変更予定は数えない）。
  1. r0「ARCH_COMPAT_CONTRACTが作業木になく未確認」→今回のorigin/mainには存在。§5はW2の予約で、確定容量保証ではない。
  2. PACK「今はpwriteしてclose」→serialfs_host.pyはsecure側がpwrite_all、他方はseek/write＋withのclose。両方fsyncなし、完了意味は一致。
- 基点9e39176aではlink.c:543、nic.c/310がlink駆動、net_rx_idle:257は既存FG取り込み。E0で旧不変条件と新op受付を更新。TASK_NET_HOSTSVC §0の旧共存方針より今回の決定を優先する。
- 反論: 0件。F1〜F13、R4とユーザー/PM決定を採用。

## 確定 (2026-11-14、Opus 第 2 回、PM 決定を反映)
- N1: io_sliceの内部は複製せずio-tier A1のio_slice_beginを使用、I/JはA1・A3・T1・T2に依存。
- N2: GでNetNicOps.fg_serviceを追加、VFS待ちでNE2K下半分とRX取り込みを直接進める。
- N3: FG不実行10jiffyかつ共有busyなしでIRQ0が既存link_tickを1回救済し、30秒syscallなしでもSTALEなしを受入。
- Tier側N3: lan_bulk_step自身がbusyを持ち、入れ子は無変更でIO_MORE、全終了経路で解除。
- N4: 待ち内はキーの入力queue格納だけ、表示せず、遅延試験のread/writeは1回≤32KiB。
- Tier側N4: JはAC-CTX適合入口から共通FG1待ちを使い、終端/負値まで有限のroundを反復する。
- N5: rid=0・本文長0のPROBEはclosed_rid通知だけ、転送ID付きの4B PROBEとは区別。

## 追記 (2026-12-19) — main 1a1f7ee97 との照合と M0 の前の確定

> 出所: 照合 24 件 (astra) → sol のレビュー 19 件 → astra の r2 → Opus の条件付き確定を PM が反映 (U82 の 1 巡)。以下の追記が本文と食い違う所は追記を正とする。


### r1→r2 の変更

- 予算　共有 slice は1単位目から take 成功を要する。
- 割込　FG の link 実行中は IF/EE を有効にする。
- 保留　IRQ は最古の救済対象を選択して抜く。
- 登録　常駐 descriptor の全項目と登録失敗の戻りを固定。
- 枯渇　最後に実行した段の次から再開。
- GEM　poll 内の TX/RX 回収にも同じ slice を渡す。
- 予約　旧 DATA と bulk の広告から保存までの枠移動を定義。
- 診断　FIFO 件数を5 bit に広げ、ホストの読出しを同期。
- CD　L で PC-98 の netcd を専用 CALL に結線。
- META　追加 kind の要求・結果を byte 単位で固定。
- 起動　共通 CLI の入力、保存先、回数、測定区間を指定。
- 観測　kdebug_call に開始・終了・読出しを割当。
- 配置　集計を sys/kern/kdebug に移す。
- 表示　連番をアプリの応答・present 完了まで渡す。
- 欠測　件数を残し、該当試行を判定不能とする。
- 冷温　両機種で同じ予熱・追い出し手順を使う。
- 割当　計測・受信・回収の所有ファイルと段順を追記。
- 依存　I と G1 の完了、実行文脈と時計を J の関門とする。
- 契約　G/W2 で共通契約を更新。

### §7 を最初に実装する（段 M0）

bulk 未実装の像とホストで M0 を完了できる。計測構成の観測点、guest の操作、host の収集を先に固定し、同じ道具で後続段を比較する。

|入口案・置き場|操作|出力・試験|
|---|---|---|
|両機種の userland/diag/lanbench.c、lanbench micro|1KiB/2MiB の memcpy・CRC32。整列と1Bずれ、予熱直後と測定前に作業領域を追い出した条件を分け、同じ反復数の空ループを差し引く|経過、バイト数、反復、空ループ費用、照合値。偽時計と既知 CRC、コピー後の全バイトを検査|
|lanbench sink / baseline / read / write|保存先単体、非転送、現行 /host の順。read/write は1呼出し最大32KiBで計4MiB、呼出し間に制御をアプリへ返す|呼出結果、実バイト、先頭から close 完了まで、内容 hash。短い read、部分書込、末尾不一致を検出|
|sys/kern/kdebug/bulk_probe.c（測定構成のみ）、kdebug の開始・終了・読出し|旧 RX 入口、dispatch、引渡し、各コピー、yield の境界に採番。開始時にカウンタを初期化し、測定中はメモリに集計、終了後に回収|1枚の費用、コピー別 cycle、RX/TX IRQ 数、最長非 yield、idle/IRQ/FG の排他時間。割込みを挟む偽時系列で総和と busy 比を検査。時計能力不足は欠測を明示|
|tools/lan_bulk_bench.py --mode baseline/legacy/bulk --csv FILE（案）|まず baseline で rshell 入力と gshell 更新を20回/秒。legacy と bulk の各方向でも同じ刺激を与える。送出と応答／表示確認を同じ時計で対にし、入力 queue 到達時刻と区別|試行ごとに機種・NIC・SHA・方向・保存先・cache・budget・N/C・実バイト・経過µs・payload B/s・CPU busy・drop/再送・p95/max を CSV。未着応答や表示未確認を成功標本にしない|
|tests/system/lan_bulk_bench.py、tests/support/fixtures/lan_bulk_bench/、tests/registry.toml|既知の遅延列、欠測、close 遅延、欠落注入0/1、偽時計と guest 出力で集計を固定|中央値・nearest-rank p95・最大・非転送との差、ms/µs 換算を検査。max 欠落、close 前終了、転送なしを0ms扱いする変異を RED にする|

- 共通書式 `lanbench micro|sink|baseline|read|write [--path P] [--dest D] [--repeat N] [--bytes B] [--seconds S]`。既定 P=/host/lanbench.dat、D=lanbench.out（書込可能な guest ディスクの作業ディレクトリ）、N=5、B=4194304、S=10。micro は固定2サイズ。baseline は S 秒無転送、sink は生成パターンを D に保存、read は P を読み検算、write は同パターンを P に保存。ディスク保存比較は read に明示した --dest へ順次保存。例 `lanbench read --path /host/read.bin --dest read.out --repeat 5`。host が read 用既知内容を事前配置し write は専用試験ファイルを使用。
- 1反復につき準備後・最初の操作直前に開始、最後の close（保存比較は D も含む）直後に停止。micro は各サイズ・配置で直前に同じ領域を1回走査した温条件、後半2MiB（memcpy の dst）を64B刻みで全走査した冷条件をこの順で測る。配列確保失敗は試行エラー。
- 測定像だけが既存 kdebug_call に LANBENCH_START / LANBENCH_STOP / LANBENCH_READ を登録。開始は集計をゼロにして稼働、停止は凍結、両者の戻りは0または負の OS32 エラー。READ は凍結後に版1の列（u64、native、順に elapsed_us, frames, dispatch_cycles, handoff_cycles, copy_cycles[経路ごと], rx_irq, tx_irq, max_no_yield_us, idle_us, irq_us, fg_us）を返す。copy の順は NIC→共通、共通→link、link→保存。lanbench が名前付き十進値を出力。IRQ は中断された区間を一時停止し、復帰時に再開。
- host は rshell と gshell を別試行で各20Hz駆動。host_rshell の通知要求IDを刺激連番にし、rshell_lan のコマンド入力で echo した連番を rsh_lan_flush の出力で照合。gshell は gserial_link の通知で連番を受け、作業中の gshell 画面に連番を描画、wm の該当領域の flush_present 成功後に同じ ID の完了を gserial_link で返す。各対象で同一の転送操作を分割してアプリのイベント処理に戻す。host の未応答・未表示件数を記録し、1件でも欠測した試行は判定不能。
- ホストが通知ごとの連番と送信時刻を保存し、同じ連番の応答・表示完了報告を回収。guest cycle と host 時刻の差は取らない。表示完了はアプリが該当更新を反映した地点で報告する。
- legacy では N/C を適用外と記す。bulk 結線後は N=1/2/4/8/16/32、実 C と欠落条件ごとに各方向5回。中央値・最悪値・個々の試行を保存。Ra266 は 8,750,000 B/s と CPU 内訳、共通遅延は p95≤50ms かつ max≤100ms。ゲストディスク一括保存は時間・順序・内容を別集計。NP21/W と実機の測定は PM が手配する。

### §2・§5　既存の所有とつなぐ口

- LIST は現行4列を保つ。新しい os32.fs 行の数値版1を bulk-v1 の能力と定義し、現行 os32.file と os32.iso9660 の行は個別に扱う。両端で同じ一覧を試験する。ファイル操作は bulk/META へ移し、不対応なら明示エラー。netcd のブロック操作は os32.iso9660 の既存 SFS CALL が引き受けられることを両機種で確認してから raw を外す。
- FS_META は現行 VFS の unlink_target と same_file を独立 kind とし、通常 unlink と分ける。resource_check/refresh は常駐 owner の世代照合に接続。0B write_stream と write_file の作成、列挙、エラー、部分長を現 VFS と突合。ホストの worker が open/pwrite_all/close、イベントループが台帳と完了通知を所有する。
- A の META v1 は stat/list/mkdir/rmdir/unlink/rename/sync=1..7（順番通り）。8以降の count/cursor/reserved は要求・応答とも未使用欄0。P は u16LE 長＋その長さの path bytes。成功 status=0、失敗は負の OS32 値でレコード0。成功の単一レコードは u16LE 長を前置し件数1。

|kind|要求本文|成功 RESULT と VFS 戻り|
|---|---|---|
|8 unlink_target|P|レコード0、戻り0。旧 unlink_target の意味で実行|
|9 same_file|P(a),P(b)|長1＋u8（0=別、1=同一）、その値を返す|
|10 resource_check|空|長4＋u32LE 資源世代。常駐 owner はセッションと値を照合しローカル世代を generation に渡す。VFS が FD 世代を比較|
|11 resource_refresh|空|長4＋同じ資源世代。owner が現行セッションと照合・更新し0を返す。旧 FD の世代は書き換えない|

- 以下は新設口の案。bulk_transfer は VFS 呼出し1回分の通番・再送/保存 slot・busy・結果を所有。link が peer/sess/epoch と既存 handle、NIC が poll/demux と待機中の再開位置を所有する。

```c
int lan_bulk_step(void *transfer, struct io_slice *slice);
int net_rx_service_slice(struct io_slice *slice); /* 既存 rx_service へ */
int link_dispatch_fg(struct io_slice *slice);
struct bulk_transfer; /* 同時に一つ。tx/rx の slot 領域を共用 */
int host_wait_round(struct bulk_transfer *t); /* 新周回でだけ begin(440,4) */
/* NetNicOps の追加メンバ案 */
int (*fg_service)(struct io_slice *slice);
```

- I の io_desc 初期値は id=IO_SVC_LAN_BULK、default_tier=2、default_budget_us=440、budget_min_us=1、budget_max_us=500、max_unit_us=110、reserved={0,0,0}、step=lan_bulk_step、state=&常駐 bulk_transfer。io_register の負値は初期化元へ返し bulk を開始しない。成功後に要求ごと io_request。再入なら slice 未変更で IO_MORE。dispatcher の slice は limit(440,4)、時計失敗は失敗結果、全復帰で所有を返す。
- J は開始前に FG1、IRQ/例外深さ、共有所有・再入を確認。周回で NIC 下半分→共通 RX→link→bulk、入力はキューまで。装置・フレーム単位で take し、各段で begin し直さない。下半分が全単位を使ったら次周回へ進行位置を渡し、常時 RX でも保存・通知を枯渇させない。IO_WAIT は NIC と期限を再確認し、HLT・idle_wait_step・アプリ描画を呼ばない。入力 repeat は既存 input_step、通常キーは既存入力源が所有する。
- E0 は rx_finish 内の link_due と net_jiffy の両方を変更。FG の最後の link 処理時刻を別に持ち、10 jiffy 未満は IRQ で進めず、以上かつ共有 busy が空いた場合だけ旧 link を1回救済する。新 op を IRQ が取り出して破棄しないよう FG までキューに保持し、旧制御の救済を塞がない。NIC の2 jiffy 回収、pending/reset/unbind、通知 ACK、旧 handle の perf deadline はそれぞれの所有者に残す。（改め: E0c のレビューで決めたこと を見る）
- G1 は ne2k_bh の running/nic.busy と既存予算付き処理を共有。adapter は slice を下半分に渡し、先取り take と内部 take を同じ作業に重ねない。RX 走査と link の dequeue も共通予算を使う。

|部品の境目|E0/H/G1/I/J の実行規則|
|---|---|
|FG 所有|FG1・IF/EE=1 で irq_save、bound と ticking を確認して ticking=1、期限を取り出し irq_restore。link_dispatch_fg は IF/EE=1 のまま実行。末尾で irq_save、pending/reset/unbind を既存順に引渡し ticking=0、irq_restore。IRQ は所有中に due を記すだけ。rx_finish の割込禁止区間で FG link を呼ばない|
|IRQ 選択|10 jiffy 救済時だけ最大23枠の op を先頭から調べ、旧制御（op 1..11 から DATA/WDATA を除く）の最古1枚を抜いて残りの相対順を保つ。該当なしなら終了。新 op と DATA は FG が先頭から取得。救済は旧制御専用の処理を1回、新 op の送受信は FG のみ（改め: E0c のレビューで決めたこと を見る）|
|周回|段番号0=NIC、1=共通RX、2=link、3=bulk、初回0。各段は1単位まで。空段を飛ばし、成功単位の直後に next=(段+1)%4 を保存。take 不可なら当該段で次周開始、全段空なら WAIT。時間が1単位分ある周回が続けば常時 ready の各段は高々4成功単位で1機会。link 内の8選択規則は別に維持|
|共有予算|共有 FG の demux は回収済み先頭 1 枚の引取りを試せる。他の実作業は最内の所有者が先に take し、失敗なら再開位置を保存する。IRQ の既存 2 jiffy 回収と FG の走査所有を重ねない。（改め: H3 の設計 を見る）|
|poll の入口|共有 FG は NetNicOps.fg_service(slice) へ。GEM は状態・watchdog・TX 最大 8 完了を 1 take、RX descriptor ごとに 1 take。82557 の RFD 確認と RU 再開にも take を要する。（改め: H3 の設計 を見る）|

### §6　PC-98 の受信容量

|段|変更先・計算|受入|
|---|---|---|
|H1|sys/net/nic_rx.c の配列・満杯判定・head/tail 剰余を queue 別にする。link は23枠、SFS は4枠。link 増分28,842B、bulk 本文保持 C3→22 は概算19,760B|各 queue の満杯→1枚解放→wrap。最終制御枠の予約と既存 DATA・bulk の同時広告は E で確認|
|H2|e82557 RFD 8→23。1616+23×1552=37,312B。DMA 確保と検査・descriptor 初期化を一緒に更新、64KiB 境界内に置く（改め: H2 の欠けの補い を見る）|割付失敗・全 RFD 使用・RNR から再開・先頭周回。旧8件を超える16/22の実 credit を確認|
|H2n|ne2000.c の RXQ 8枠も制御込み17/23枠を収容する場合に広げる。利用可能 RX ページは実際の rx_start/stop、TX、管理ページから算出。5C+6 は86/116ページ|16KiB 機を16/22扱いしない。32KiB 機も ring と RXQ の小さい方を採用し、不足時の実 C を記録|

- C=min(32, NIC の未予約容量, 共通 link queue の未予約容量, 保存待ち slot)。各段で制御予約・他窓・広告済み未着を控除してから最小値を取る。旧 page margin と二重控除しない。1枠しかない段は bulk 停止。

|受入種別|予約と解放（各段が空きと未着分を一度だけ数える）|
|---|---|
|旧 DATA/WDATA|旧 credit 広告前に既存窓の枚数分を共有 allocator に確保（NE2K は1枚6ページ）。受信時に該当未着枠を占有へ振替。次段への引渡しで元段を解放。ACK だけでは未着予約を解放しない|
|BULK_DATA|OPENED/ACK の credit 拡大を送る前に各段と保存 slot を確保（NE2K は1枚5ページ）。初着だけ振替、重複は保持せず既存 ACK。保存完了で保存 slot を解放、終端・世代失効で残予約回収。旧窓も終了・失効で残予約回収|
|制御|上記以外は空き制御枠を使用し dispatch 後解放。最終1枠（NE2K は6ページ）は DATA の両窓に広告しない。予約なしの DATA は制御枠へ enqueue しない。SFS は別 queue|
|H3 診断|gem_rx_diag の bit 0..15=serial、16..20=packet_count、21..27=head、28..34=done、35..41=kick、42..63=0。u64 にしてからシフトし tools/ppc/link_sh_run.py も同じ位置と幅で読む|

### §1・§6　PowerMac の統合判断（POLICY_DEV §1 の3点）

1. 同じ機能は common link、Host Services、VFS にある。PowerMac の SFS CALL と GEM FIFO は既設。両機種が同じ op、同じ /host、同じ計測 CLI を使う。
2. wire・状態機械・待ち・予約と UX は共通。PIO/DMA と FIFO 容量は NetNicOps の adapter、µs 時計は既存 provider。GEM は RX128/124公開と FIFO 4×1514B を区別する。まず C≤3、H3 で FIFO 23・共通 queue 23 を確認して C22 を測る。descriptor の変更は不要。
3. AC-NET-1〜3 の現行 page 窓・旧 RTO を維持し、新 op の予約と µs RTO を追記。AC-CTX-4/5 と AC-TIME-4 を入口・時計の関門にする。PC-98/PowerMac 共通 vector、満杯/解放、待ち内通知、世代変更、VFS と CD を確認。GEM は一回の総 descriptor 走査上限と DMA 同期も確認する。能力差は実 C・実測値として報告する。

### §8 差替え段表（同じファイルを触る段は直列）

|段・依存|割当ファイル|完了点|
|---|---|---|
|M0（旧 N/O/P の先行部分）|sys/kern/kdebug/bulk_probe.c、userland/diag/lanbench.c、tools/lan_bulk_bench.py、上記測定試験|bulk なしで baseline/legacy を採取。後続はイベントと bulk モードを同じファイルに直列追加|
|A → B1/B2|sys/net/bulk_wire.h → sys/net/bulk_tx.c、sys/net/bulk_rx.c|共通 byte vector、別々の TX/RX 実体|
|A → C/Cw/K|tools/host_bulk.py、tools/host_bulk_io.py、tools/host_fs_meta.py|台帳、fd worker と完了 queue、META の再提示|
|G → G1|sys/net/nic.h、sys/dev/net/ne2000/nic_lgy98.c、sys/dev/net/ne2000/ne2000.c|容量・slice 口、実 BH。82557 の共有 poll は G1、GEM は H3 に改める（改め: G1 の実装で設計者が決めたこと を見る）|
|E0a・H1 → E0b → E0c|sys/net/link.h、sys/net/link.c、sys/net/nic.c|FG/IRQ 所有と旧 op 救済。nic_dispatch の実体と b04_boot_lifetime の起動試験を更新（改め: E0b の欠けの補い・E0c のレビューで決めたこと を見る）|
|G → H1/H2/H2n/H3|sys/net/nic_rx.c、sys/dev/net/e82557/{e82557_regs.h,e82557_desc.c,e82557.c,nic_e82557.c}、上記 NE2K、sys/platform/powermac/nic_gem.c|各段の実容量、GEM は tests/support/fixtures/nic_dispatch/dispatch.c に満杯・wrap 追加（改め: E0b の欠けの補い・E0c のレビューで決めたこと を見る）|
|G1/H2/H3 → E|sys/net/link.c|各 NIC の容量の口を使う。未着の NIC は従来の rx_credit_bytes を使う（改め: G1 の実装で設計者が決めたこと を見る）|
|B・E0 → D/E|sys/net/link_rx.inc、sys/net/link.c|新 op 検証、失効、制御優先と bulk の最低機会|
|C/K → F|tools/host_agent.py、tools/host_services.py|LIST、受信 dispatch、worker 完了、通知優先|
|B/H/E → I、I と G1 → J|sys/net/bulk_work.c、sys/fs/hostsvc/hostsvc.c|AC-CTX-4/5 の FG1・IRQ/例外深さ・IF/EE 復元、AC-TIME-4 の両機種 µs 時計を確認して J に進む。既存 Tier と FG1 直接待ち、VFS 1呼出し1転送|
|J → L・起動結線|sys/fs/serialfs/{serialfs.c,serialfs_persistent.c,sfs_session_fg.c}、sys/platform/pc98/kernel_boot_memory.inc、sys/platform/powermac/{hostfs_boot.c,hostfs_link_io.c}|sys/dev/block/netcd.c の open・読取・再接続を PC-98 の os32.iso9660 専用 SFS CALL client に結線。常駐 mount の世代、両機種の CD、UART、sys/dev/hostdrv/hostdrvfs.c と userland/system/hsync.c の公開動作を確認|
|F/K/L → M|tools/lanfs_host.py、tools/host_agent_service.py、tools/host_sfs_link.py|旧起動を整理。tools/host_agent.py の旧 MARK import も解消し、CD 専用 CALL と serial を試験|
|A → Q0、B/C → Q、G/H → R、J → S|tests/support/fixtures/lan_bulk_host.c、tests/system/{lan_bulk.py,lan_bulk_capacity.py}、userland/diag/lan_bulk_test.c|§9 の実 C と Python peer の vector、偽時計/保存先の失敗、guest で通知・再起動|
|各段の登録|build/sources/ownership.mk、対応 source set、build/programs.mk、build/ppc-user.mk、tests/registry.toml|両構成への結線、実体入力と変異を登録。nic_dispatch、perf_select、e82557_irq、ppc_netcd、work_time_diag の関係入力を更新|

同一ファイルの追記順と上表の追加所有先を次に示す。

|段順|実ファイルと分担|
|---|---|
|M0 → E0/G1 → H → I/J|sys/net/nic.c（計測・FG 所有・共有 poll・予約・周回）、sys/net/rx_work.c（計測・先頭 take）、sys/net/link_rx.inc（計測・E0b の選択・H1 admission・D dispatch）。同一ファイルでは H1 後に D|
|M0 → E0 → D/E|sys/net/link.c（dispatch/コピー観測点と所有）、sys/net/nic_rx.c は M0 のコピー観測 → H1 の queue。sys/kern/idle_work.c と sys/kern/io_work.c は M0 の idle/yield 計測 → I の登録試験|
|M0|sys/include/kdebug_measure.h、sys/kern/kdebug/kdebug_module.c、sys/kern/module/kdebug_call.c が測定構成の入口。tools/host_rshell.py、userland/shell/rshell_lan.c、userland/gshell/src/gserial_link.rs、userland/gshell/src/wm.rs に連番経路。IRQ 入口・出口は既存 tick probe と区間端を共有|
|G/W2 → G1 → H|docs/decisions/ARCH_COMPAT_CONTRACT.md は G/W2。sys/net/nic.h は G→G1。sys/platform/powermac/nic_gem.c と sys/dev/net/gem/ の共有 FG は H3 に改める、tools/ppc/link_sh_run.py は H3。sys/dev/net/e82557/{nic_e82557.c,e82557.c,e82557_desc.c} は G1→H2。ne2000.c は G1→H2n|
|L → M|L で netcd の両機種 BREAD を CALL 経由で試験してから M で raw 起動を外す。tools/host_agent.py は F→L の CD 試験→M|

未決のユーザー判断は0件。実機の速度と遅延、DMA 容量と IF/EE 復元の実証は実装段の受入事項。

反論なし。

### 確定 (2026-12-19、Opus の第 1 回は条件付きで確定、PM が反映)

- N1 予算: 全経路で demux の先頭 1 単位に既存の例外を使う。（改め: H3 の設計 を見る）
- N2 抜く: link の queue は、フレームの本体は動かさず、u8 の順序の表 (23 項) で並べる。IRQ が最古の救済対象を抜く時は添字だけを動かす (H1 の変更に入れる)。
- N3 救済: IRQ の救済は既存の `link_tick` を 1 回回し、pump だけを「旧制御の 1 枚」に替える。deadlines・timers (HELLO の再送を含む)・notify は今のまま回る。その救済の中の tx_round は新しい op と bulk を送らない。（改め: E0c のレビューで決めたこと を見る）
- N4 表示: rshell (userland/shell/rshell_lan.c の内部コマンド `lanbench`) と gshell (動作 1 つ) の中から、lanbench と同じ core を 32KiB ずつ呼ぶ入口を置く。core は userland/diag/lanbench の関数を両方から呼べる形に分ける。M0 の段表にこの 1 行を足す。
- N5 観測: kdebug_call の op は LANBENCH_START / LANBENCH_STOP / LANBENCH_READ を kdebug の op の表の末尾に足す (番号は表の次の空き、header は kdebug の op の定義と同じ所)。READ は 13×u64 = 104B の本体と、別欄の版 (u32)。渡された大きさが 104 と違えば OS32_ERR_INVAL。
- 細かい点: nic_gem.c の bit 配置の注釈も H3 の変更先に入れる。
- PM 決定 (段の大きさ): M0 は 1 段に収まらないので 3 つに分け、順に出す。M0a = lanbench の CLI (micro・sink・baseline・read・write) と tools/lan_bulk_bench.py の集計・CSV と試験 (kdebug と刺激なし、時間は lanbench の経過だけ)。M0b = kdebug の LANBENCH_START/STOP/READ と観測点 (bulk_probe)。M0c = rshell・gshell の刺激と表示完了の連番の経路 (N4) と遅延の集計。
- M0a の直しで決めたこと (PM): PowerMac 7450 の単一確保上限は実測 5,787,616 B。両機種で前後 2MiB の領域を反復間で再利用する。冷条件の走査は P-II・G4 の L2 を追い出すが、7455 の 2MiB L3 の完全な追い出しは保証しない。
- M0b で決めたこと (PM): READ の版は戻り値。成功は版番号 1 (u32)、失敗は負の OS32 エラー。buf には 104B の本体だけを書く。
- M0b で決めたこと (PM): cycle の列は機種の細かい計数器の刻み (TSC / Time Base)、tick_hz を lanbench が出す。
- M0c で決めたこと (PM): rshell の刺激の内部コマンドは lanstim (/bin の lanbench と重ならない)。gshell の連番はタスクバー右端の 64×16 に描き、時計と重なるが次の描き直しで戻る (計測中の見た目として受け入れる)。PowerMac の C-GUI 受入の root には lanbench を入れない (staging 1004/1024 KiB)。
- 段 A で決めたこと (PM): op の番号は既存の link の表の次の 12〜20 (OPEN・OPENED・BULK_DATA・BULK_ACK・CLOSE・CLOSED・PROBE・FS_META・FS_RESULT)、線上の定義は sys/net/bulk_wire.h、既知の byte 列は tests/support/fixtures/lan_bulk_vectors.txt (ホストの peer も同じ表を読む)。META の成功レコードは既存の SerialFS に合わせ、stat は kind・size・mtime、list は 1 件ごとに kind・size・name_len・name とする。
- 段 B1・B2・C で決めたこと (設計者 astra、PM が確定): 送り手 (sys/net/bulk_tx.h) と受け手 (sys/net/bulk_rx.h) は、転送の状態と C 個の slot を呼び元が持ち、外との口は関数ポインタ (送信は受理/未受理を返す、読み出し元・保存先) と u32 µs の時計の引数。1 回の step で 1 フレームまで。session・要求 ID・世代の検査は link (段 D)、転送 ID と転送の状態の検査は送り手・受け手。ACK の grant は min(total, base+C) と等しい物だけ受け付ける (C は OPENED の rx_slots)。受け手は保存で進む grant と ACK で知らせた grant を分け、DATA の受理は知らせた方で判定。送り手は自分の失敗 (OS32_ERR_IO・OS32_ERR_TIMEOUT) と相手の失敗 ACK のどちらでも CLOSE(abort=1) を出して CLOSED で終え、最初の失敗の status を残す (ホストの台帳が active を閉じるため)。ホストの台帳 (tools/host_bulk.py の BulkLedger) は確立した (sess, epoch, peer) ごとに 1 個、Cw の I/O は io.submit の Future、DONE の後は終端の結果だけを残す。
- 段 B1・B2・C の取り込みで次の段へ送る項目: (C) CLOSE の後の ACK・DATA の無視と DONE の後の解放に専用の変異を足す。(M0a から) 最初の空ループの暖機、write の CRC を期待値と比べる。(M0b から) BUSY の移動の試験。
- E0a の取り込みで設計者が決めたこと: link_dispatch_fg は再入時に状態・slice を変えず IO_MORE。通常は link に今すぐ処理できる作業が残れば IO_MORE（予算切れを含む）、処理し切れば IO_DONE、入口から処理できる作業がなければ IO_WAIT。
- E0a の取り込みで E0b へ送る項目 (PM、Opus のレビューの P3): link_dispatch_fg の IO_WAIT は「入口が空」の意味で、IO_TIER の credit 待ちとは別 (io_dispatch は DONE と WAIT を同じに扱う)。所有中に IRQ が記した link_due を「今すぐ処理できる作業」に数えて IO_MORE にするかは E0b で決める。
- G の取り込みで設計者が決めたこと：NE2K の NIC 予約可能枚数は、ring のページ容量と RXQ の枠容量をそれぞれ枚数に換算し、小さい方を採る。
- E の設計で確かめる送り項目：E0c から E の間に 82557 の RFD 23 枠が DATA で埋まると、ACK・HELLO が NIC に残る。E の「最終制御枠」の試験でこの場合を閉じるか、E の設計で確かめる。

#### E0b の欠けの補い (2026-12-19、PM 決定、設計者 astra)（2026-12-20 取り下げ、縮めの節を見よ）

**r2→r3 の変更**

- P1・容量取得：G1・H2・H3 が各 NIC の個別容量を E の allocator に渡す。（改め: G1 の実装で設計者が決めたこと を見る）
- P1・旧窓：H1 は旧 credit の値を保つ。共有予約、単位換算、絶対値窓の再広告条件は E が担当する。
- P2・担当ファイル：§8 の WINDOW 送出変更を E の sys/net/link.c に割り当てる。

**r1→r2 の変更**

- P1・FG の返値：E0b は link の作業だけを数え、due は E0c の NIC 所有者が扱う。
- P2・reset：初回と reset 時に全添字と count を初期化する。
- P2・取り出し対象：選択取り出しは NET_RX_LINK 専用とする。
- P2・救済予算：tick 予算切れでは取り出しを飛ばして期限処理へ進む。
- P2・§8：E0b と H1 の担当ファイル、実体試験と変異を追記する。

**IRQ0 の入口（E0b、N3）**

```c
/* sys/net/link.h */
void link_irq_rescue_tick(void);

/* E0c の呼び手。bound かつ NIC 所有可能な IRQ0 の割込禁止区間内 */
if (link_irq_rescue_due(now_jiffy))
    link_irq_rescue_tick();
```

- 判定は共有 busy が空き、最終 FG から 10 jiffy 以上なら真。状態は変えない。
- 判定から救済終了まで割込禁止を保つ。救済入口が FG と共通の busy を取得し、
  1 周回の終了時に解放する。最終 FG 時刻は FG の完了時にだけ更新する。（改め: E0c のレビューで決めたこと を見る）
- E0b で sys/net/link.h の宣言を追加し、E0a のコメントを「真なら同じ割込禁止区間で
  `link_irq_rescue_tick()` を 1 回」に改め、試験 `lan_link_contract` も合わせる。
- sys/net/link.c の link_tick と周回処理を共有する。E0c が IRQ0 を結線するまでは
  製品の呼び手は従来の link_tick を使い、通常の pump と送信動作を保つ。

|救済の処理|1 周回の範囲|
|---|---|
|RX pump|op 1..11 のうち DATA/WDATA を除いた最古の 1 枚まで。残りは FG に残す。link_rx_pump の tick 予算判定を維持し、予算取得に失敗したら取り出さず期限処理へ進む（改め: E0c のレビューで決めたこと を見る）|
|deadlines・timers・notify|一致が 0 枚でも通常どおり進める。HELLO 再送を含む|
|tx_round|旧 op の送信を進める。新 op と bulk の送信、bulk の保存、Tier dispatch は FG の担当|

**選択取り出し（H1、N2）**

```c
/* sys/net/nic.h で宣言し、sys/net/nic_rx.c で実装する */
int net_rx_take_match(u16 protocol, int (*match)(const u8 *frame, u32 len),
                      void *out, u32 cap, u32 *len);
```

- net_rx_take_match は NET_RX_LINK 専用。SFS の指定も OS32_ERR_INVAL。sys/net/link.c の判定関数が長さを確認して旧制御を選ぶ。（改め: E0c のレビューで決めたこと を見る）
  判定関数は状態を変えず、キュー所有者は op を解釈しない。
- キュー内だけを受信順に走査する。割込禁止のまま最初の一致を out にコピーし、成功は 0。
  一致なしは OS32_ERR_AGAIN。容量不足は必要長を *len に返して OS32_ERR_NOSPC とし、枠を保持する。
  対象外の protocol、NULL の match・out・len は OS32_ERR_INVAL。
- link の RxQueue は u8 の添字 23 項を持ち、先頭 count 項を受信順、残りを空き枠とする。
  初回使用時と net_rx_reset() 時に順序表を添字 0〜22 の昇順に戻し、count を 0 にする。
  成功時は後続の使用中添字を一つ詰め、抜いた添字を空き側に戻す。残留フレームは元の枠に保つ。
- enqueue は空き側の先頭を使い、通常の net_rx_take は使用中の先頭を抜く。
  空き数は従来どおり容量 − count。成功した取り出しだけが count を 1 減らす。
- H1 は配列・満杯判定・head/tail の剰余を queue 別にする。link は 23 枠、SFS は従来の FIFO で 4 枠とする。
- H1 は sys/net/link.c の link_credit_pages() が sys/net/nic.c の net_rx_credit_bytes() を通じて各 NIC の rx_credit_bytes から得る値をそのまま広告する。
  現行の旧 credit (sys/net/link.c の link_credit_pages) は NIC の容量 (net_rx_credit_bytes) と link の stream の空き (link_stream_free) の小さい方から LINK_CREDIT_MARGIN を引いた値で、sys/net/nic_rx.c の RX_SLOTS（4 枠）は計算に入らない。link を 23 枠に広げても広告値は同じで、受けられる枚数だけが増える。
- E は sys/net/link.c の bulk 接続時に共有予約の allocator を導入する。旧 WINDOW の 256 B 単位と bulk 予約のフレーム単位の換算、および既存予約を踏まえた絶対値窓の再広告条件をこの段で定め、WINDOW と OPENED/ACK の送出に適用する。
  E の試験で旧窓と bulk 窓が同じ枠を二重に広告しないことを確認する。
- G1 は NE2K の ring ページと RXQ 枠を個別に、H2 は 82557 の RFD、H3 は GEM の FIFO の空き容量を allocator に渡す口を NetNicOps または各 adapter に加える。（改め: G1 の実装で設計者が決めたこと を見る）
- 送り項目：容量を渡す口の形は E の前の E-cap で決める（改め: G1 の実装で設計者が決めたこと を見る）。
- 手本は FreeBSD の sys/sys/queue.h の STAILQ_REMOVE（途中の要素を外し、残りの順序を保つ）。

**FG の返値と段順**

- E0b の link_dispatch_fg は共有 busy による再入時の IO_MORE を保ち、通常は link 自身の作業だけで MORE/DONE/WAIT を決める。
- E0c で sys/net/nic.c が static の link_due を FG 周回の入口で引き取り、期限と受信を再確認する。
  FG 経路で link_dispatch_fg を呼んだ後、所有中に IRQ が新たに記した due が残れば IO_MORE を返し、それ以外は link の返値を返す。
- §8 は G（現 main で完了）→ H1 → E0b → E0c とする。E0a は引き続き E0b の前提。
- H1 のキュー試験で途中の枠を抜いた後の順序・空き数・再利用を確認する。
  E0b のホスト試験は実キューに DATA → ACK と入れ、救済 1 回で ACK だけを処理し、（改め: E0c のレビューで決めたこと を見る）
  次の通常取り出しが同じ DATA を返すことを確認する。E0c は IRQ0 からの結線を検証する。（改め: E0c のレビューで決めたこと を見る）

反論なし。
- 確定 (2026-12-19、sol の第 3 回で条件付きの承認、PM が反映): 「E0b の欠けの補い」r3 の旧 credit の記述を link_credit_pages の実物 (NIC の容量と stream の空きの小さい方から margin を引く) に合わせた。共通 queue の枠が計算に入らない結論は同じ。

**H1 で設計者が決めたこと**

- link の順序表は静的初期値で初回の昇順を保証し、reset 時だけ昇順を書き戻す。
- 取り出した添字は空き列の末尾へ戻す。demux がコピー中に取り出しても、予約済みの空き先頭が次の公開位置に残る。
- 通常・選択取り出しは、必要長の通知・コピー・成功時の枠解放を共有する。

**E0b で設計者が決めたこと**

- 旧 tick と救済は周回本体を共有し、pump の取り出し方法と上限だけを切り替える。予算切れでも同じ周回で期限を確認する。
- 救済の頻度は最後に完了した FG から判定し、救済実行で起点を更新しない。1 回は IRQ0 の呼び手 1 周あたりの上限とする。（改め: E0c のレビューで決めたこと を見る）
- FG は RX、ハンドル期限、再送タイマ、旧 TX、通知を巡回し、共有 slice で 1 枚または 1 遷移を処理する。予算不足なら位置を保持し、成功後に次の種類へ進む。
- 通知の保留判定は既存の ACK/WINDOW 送信口で AGAIN を返し、保留状態を通知所有者に残す。送信可能な周でも 2 枚目は次に残す。
- IO_WAIT は入口で link の作業が空の場合。処理後に残れば IO_MORE、空なら IO_DONE。NIC の link_due は E0c に委ねる。

#### E0k の取り下げ (2026-12-19、PM 決定、設計者 astra)

KAPI の排他は sys/net/link_host_api.inc の短い cli 区間に残す。
U71 の前景 1 本・協調切替の下で、KAPI と FG 周回が入れ子になる入口はない。

- アプリの host KAPI は CPL=3 の syscall で入る。x86 の入口は
  sys/arch/x86/kernel/syscall_entry.c の ring3_syscall_dispatch。
  open なら sys/kapi/kapi_generated.c の wrap_host_open から sys/kapi/kapi_host.c の
  kapi_host_open、sys/kern/dev/device_host.c の platform_host_open を経て link_host_open に届く。
  IRQ0 の sys/net/nic.c の net_jiffy は link_tick を呼び、host KAPI を呼ばない。
- sys/net/link.c の link_dispatch_fg は前景で link_fg_enter から link_fg_leave までを所有する。
  link_fg_unit が実行するのは RX・期限・再送・TX・通知の 1 単位で、アプリ callback はない。
  KAPI 側も状態を確認・更新して前景の呼び元に戻る。所有中に他方を呼ぶ箇所はない。
  close と owner_exit は従来どおり解放を完了し、busy 取得失敗による再試行を要しない。
- IRQ0 は LINK_IRQ_SAVE から LINK_IRQ_RESTORE までの間に入れない。
  link_host_read のリングからのコピー・読取位置更新・返却長の確定は同じ区間に収まる。
  E0c で net_jiffy が link_irq_rescue_tick を呼ぶようになっても、この確定点は変わらない。
- 2 区間の間のコピー中は、現在の link_tick と同じく救済が状態を進め得る。
  link_host_open は最初の区間で空き枠の世代を控え、要求コピー後の区間で
  FREE・同じ世代・RELEASE 保留なし・接続 UP を再確認してから枠を使う。
  link_host_write もコピー後に所有者と世代を再確認し、STALE を処理して
  SENT・未送信枠の空き・要求 ACK を確かめてから WDATA を公開する。

host API の実体を直接呼ぶ前景の経路は、アプリの syscall のほかに PowerMac の sys/platform/powermac/link_log.c の pm_link_log_poll、link_diag.c の pm_link_diag_poll、lan_service.c の TIME の open と、link のビルドの sys/platform/powermac/hostfs_link_io.c の pm_hfs_link_poll (sys/platform/powermac/hostfs_boot.c で idle_work に登録、platform_host_* と device_host.c を通る) がある。前の 3 つは sys/platform/powermac/lan_service.c の pm_lan_poll から、pm_hfs_link_poll は前景の idle_work から呼ばれ、pm_lan_poll の呼び元は前景の周回 (terminal_input.c・ppc_kernel.c・system.c・hostfs_io.c の待ち、link_platform.c の pm_link_service_once) だけで、link_dispatch_fg・link_tick・link_irq_rescue_tick の中からは呼ばれない (sys/net/link.c の LINK_IDLE は link_selftest.inc の起動時の待ちだけ)。J の VFS 待ちの周回 (host_wait_round) も所有中にアプリ callback を呼ばない (§3 の箇条)。よって host API と FG の link 処理は入れ子にならない (PM 追記、sol の第 1 回 P2、Opus の P3)。

§5「Tier との口・前景駆動・排他」の擬似コード kapi_link_update と、§5 の今の「handle 世代」の箇条は、
各 cli 区間で確認した世代の状態を更新し、区間をまたぐときは更新前に読み直す、と読む。
共有 busy は FG と IRQ0 救済の間で使う。§8 は E0k を取り下げ、E0c は E0b の後に結線する。
E0c への送り項目：sys/net/link.h の「所有は KAPI とも共有」「共有所有中は handle 世代を固定」をこの区別に合わせる。
- 確定 (2026-12-19、sol の第 1 回で条件付きの承認、PM が反映): 「E0k の取り下げ」に PowerMac の前景の直接の呼び元 (pm_lan_poll の系) と J の callback 禁止を根拠として足し、読み替えの参照を §5 の今の箇条に直した。

#### E0c で設計者が決めたこと（2026-12-20 取り下げ、縮めの節を見よ）

- 登録済み NET_RX の FG 周回は毎回、直接の RX 入口は link_due を引き取った時に link を再確認する。直接入口は従来の受信数を返す。
- demux と link は同じ RX 予算の slice（provider、batch、または既存の局所 slice）を使う。通常は demux の後、link が MORE を返した次の機会は先に link を試し、受信走査による予算の使い切りを続けない。
- IRQ0 の due は FG 入口で計測して引き取る。処理中の due、pending、継続 poll は provider の MORE に合流し、それ以外は link の返値を渡す。

#### E0c のレビューで決めたこと (2026-12-19、PM 決定、設計者 astra)（2026-12-20 取り下げ、縮めの節を見よ）

- 媒体待ちの起動試験は、FG 周回で最終 FG 時刻の更新を観測してから前景を止め、DEC 救済までの時間を測る。
- E0b の最終 FG 時刻を改める。1 単位進めた時か入口が空 (IO_WAIT) の時だけ時刻を更新する。
- N3 と「部品の境目」の IRQ 選択を改める。IRQ0 は DATA・WDATA を含む旧 op 1..11 の最古 1 枚を救済し、op 12..20 は FG に残す。30 秒 syscall がなくてもstream の空きの範囲で旧 handle の本文を進める。
- E0c の FG は link_more の時に link → poll → demux の順で共有予算を使う。
- nic_dispatch の模型も slice を消費し、予算切れが続くと最後の進捗から 10 jiffy で救済が入ることを検査する。
- nic_dispatch のクロスコンパイラは CROSS_DIR 未設定時に ~/opt/cross を使う。

#### G1 の実装で設計者が決めたこと (2026-12-19、設計者 astra)

- §8 の G1 行の容量は送り項目。ring ページ・RXQ 枠を allocator に渡す口は E の前段「E-cap（NIC 容量設計）」で設計する。
- NE2K の共有入口と登録 BH は running と nic.busy を共有し、共有周回は下半分の内側で 1 単位を取る。単独 BH の batch と先行 demux は従来どおり。
- 82557 の FG は 既着 RFD の確認・停止 RU の再開確認と、保留 TX の完了確認を交互に行う。共通 RX は確認済みの RFD を渡す。復旧の段進めは tick が所有する。
- idle の poll 型 NIC は共有 FG でも静止中は 1 ms に 1 回、受信直後は毎周装置を進める。demux と HELLO の期限・送信は毎周機会を持つ。 最初の製品の利用者は H3 の GEM (G1 では poll と fg_service を両方持つ製品の NIC は無く、模型 shared_poll_adapter で確かめる)。
- GEM の共有 FG は H3 に移し、G1 は旧 poll を使う。PM の link-sh 照合では b16f226a8 は 3 回失敗し、GEM の 3 ファイルだけを f2851126e に戻すと通過した（基点も 3 回通過）。H3 の受入では ppc_link_session の early・late をそれぞれ複数回通す。
- 共有 FG で demux が予算を得られなければ次回は NIC より先に試す。link_more の優先、旧 IRQ poll・2 jiffy 回収は元の所有者に残し、共有 FG 中の IRQ は次回を要求する。 最初の製品の利用者は H3 の GEM。

- NIC 下半分・demux・link にまず各 1 単位の機会を渡し、残予算で続ける。82557 は既着 RFD を処理する。
- G1 の link 作業は NIC 由来の 23 枠と有限個の handle の仕事が対象。FG_TX・FG_TIMER・FG_DEADLINE・FG_NOTIFY は KAPI の handle からも立つ。独立した bulk 作業が生じる D・E で段間の巡回位置を設計する。
- 82557 の credit は従来どおり全 RFD から正確な容量を求める。E-cap で、予算付き走査と個数の保持のどちらを採るか決める。

#### H3 への送り項目（GEM の共有 FG）

- 静止中の同一 ms で装置の再走査が HELLO 再送の予算を使い切らず、再接続後の応答を回収できることを確認する。
- 旧 poll は状態・RX watchdog と TX 回収に同じ時刻を使う。RESETTING では reset を一段進め、途中で reset に入った場合も TX を回収しない。bind 外の reset/PHY は機種サービスが進める。
- TX 完了は最大 8 件。完了ごとに pending と tx_started を更新し、残件が 5 秒経過すれば reset する。送信時には回収せず ring 長−1 で AGAIN になるため、1 件回収に縮めた場合の満杯への影響も照合する。
- TX の後で FIFO の空き（最大 4 枠）まで、異常分を含め最大 8 descriptor を走査する。共有 FG での descriptor ごとの take、予算切れからの再開、IRQ poll への引渡しを照合する。
- 装置なし・poll 失敗・READY 喪失では全 packet と途中の走査状態を破棄し、RX 打切りでは既受信分を保持する。週次失敗時の ring 使用量と時間切れの位置は未観測。
- sol の読み取りの調べ (2026-12-19、仮説・未観測): 最も確からしいのは共有 FG で GEM の装置処理・demux・link が同じ 120µs・8 単位を分け合い、装置処理で時間を使い切ると受信済みフレームが packet キューに滞り、HELLO・ACK・WINDOW が遅れること。sys/net/rx_work.c の最初の demux 1 件の保証が時間切れで外れたこと、ticking 中の IRQ poll の繰越の廃止と 2 jiffy の RX 救済の判定も候補。H3 の設計の前に QEMU で io_slice の時間・単位切れの回数、demux と link の実行数、packet_count・rx_head・RX_COMPLETION・RX_KICK・last_idle_jiffy・last_fg_jiffy・link_hello_ok を時系列で取り、HELLO・ACK の pcap と照合して原因を決める。他の候補は fg_rx_left の IRQ poll による中断、RX_KICK の 4 descriptor 単位の補充の遅れ、TX watchdog による reset。

#### D・E への送り項目（G1 の実機 Ra266 の観測、2026-12-20、PM）

- 82557 は IRQ で受信を取り込まない（poll なし、E0c から同じ）。開いた要求を残したまま前景が計算に入ると、要求は無進捗 1 秒で STALE になる（sys/net/link_host_api.inc の link_deadline_step）。IRQ0 の救済が RELEASE を送るが RELACK を取り込めず、送り直しの上限で link_resync に入る（sys/net/link.c の link_timer_step）。計算の間は同じ sess・epoch+1 の broadcast HELLO SYN を約 1 秒おきに出し続ける。計算の後は CONFIRM で同じ sess に戻り、落ちるのは開いていた要求 1 回分だけ。G1 の c 項目（rid=121、41 往復）で観測し、E0c の c 項目は開いた要求が無く起きなかった。D・E の失効と制御の優先の設計で、IRQ で受信できない NIC の救済中に再同期を起こすかを決める。

#### H2 の欠けの補い (2026-12-20、設計者 astra、sol・Opus レビュー済み)

##### r2→r3 の変更

- P2 寿命：e82557_irq を拡張し、実 probe・停止・解放と実 DMA wrapper・pool を同じ試験で通す。
- P3 [C4]：領域容量と R4 の要求を共通のページ数から導き、allocator の上限を静的検査する。
- P3 根拠：RU_BASE の設定値と link・RU_START に渡す PA の関係を明記する。

##### 案 B の配置と容量

23 RFD の末尾 4 件を独立した DMA 領域に置く。各要求の align=16、limit と 64 KiB 境界条件は現行どおり。第 0 領域は CB/TCB と RFD 0..18 で 31,104 B（8 ページ）、第 1 領域は RFD 19..22 で 6,208 B（2 ページ）。制御用 1 枠を控除した DATA 上限は 22。実 C は §6 の各段の未予約容量の最小とする。

以下は e82557_regs.h と e82557_desc.c の断片。領域上限は選んだページ配分、END は allocator に渡す要求長である。既存の CB/TCB 非重複と RFD_HEADER＋RFD_SIZE＝STRIDE の検査も維持する。

~~~c
#define E82557_RFD_COUNT       23u
#define E82557_RFD1_COUNT      4u
#define E82557_RFD0_COUNT      (E82557_RFD_COUNT - E82557_RFD1_COUNT)
#define E82557_RFD1_OFF        0u
/* ページ数の定義は R4 と共有する sys/include/e82557_dma_layout.h に置く。 */
#define E82557_DMA0_PAGES      8u
#define E82557_DMA1_PAGES      2u
#define E82557_DMA0_CAP        (E82557_DMA0_PAGES * MEM_PAGE_SIZE)
#define E82557_DMA1_CAP        (E82557_DMA1_PAGES * MEM_PAGE_SIZE)
/* e82557.c で dma_pool.h の要求上限と突き合わせる。 */
STATIC_ASSERT(E82557_DMA0_CAP <= DMA_POOL_MAX_BYTES, dma0_pool_limit);
STATIC_ASSERT(E82557_DMA1_CAP <= DMA_POOL_MAX_BYTES, dma1_pool_limit);
#define E82557_DMA0_END (E82557_RFD_OFF + E82557_RFD0_COUNT * E82557_RFD_STRIDE)
#define E82557_DMA1_END (E82557_RFD1_OFF + E82557_RFD1_COUNT * E82557_RFD_STRIDE)

STATIC_ASSERT(E82557_RFD1_COUNT > 0 && E82557_RFD1_COUNT < E82557_RFD_COUNT, split_valid);
STATIC_ASSERT(E82557_DMA0_END <= E82557_DMA0_CAP, dma0_fits);
STATIC_ASSERT(E82557_DMA1_END <= E82557_DMA1_CAP, dma1_fits);
STATIC_ASSERT((E82557_CB_OFF | E82557_TCB_OFF | E82557_RFD_OFF |
               E82557_RFD_STRIDE | E82557_DMA0_END) % E82557_DMA_ALIGN == 0, dma0_aligned);
STATIC_ASSERT((E82557_RFD1_OFF | E82557_RFD_STRIDE |
               E82557_DMA1_END) % E82557_DMA_ALIGN == 0, dma1_aligned);
~~~

両要求成功時に ring.va/pa[0] を第 0 handle の VA/PA＋RFD_OFF、ring.va/pa[1] を第 1 handle の VA/PA＋RFD1_OFF とする。次の計算を VA と PA で共有する。

~~~c
u32 part = i >= E82557_RFD0_COUNT;
u32 off = (part ? i - E82557_RFD0_COUNT : i) * E82557_RFD_STRIDE;
/* RFD の VA = ring->va[part] + off（バイト単位）、PA = ring->pa[part] + off */
~~~

各 RFD の link は次の論理添字（末尾なら 0）の PA、受信フレームは当該 RFD の直後。e82557_probe_reset_base.inc の probe_reset_base が RU_BASE に 0 を設定するため、RU base 相対の link と RU_START の SCB_POINTER は絶対 PA になる。開始・再開には現在の dev の PA を渡す。

##### 変更表

基点で rg により e82557_rfd、e82557_rx_*、rx_ring、rx_pa、RFD 配置定数、RU_START を照合した。製品ファイルは sys/dev/net/e82557/、fixture は tests/support/fixtures/ 配下。

|ファイル|対象と変更|
|---|---|
|e82557_regs.h、e82557_desc.h/.c|配置型を宣言し、rfd、rx_init（link 設定と reown）、rx_reown、rx_scan_one、rx_scan、rfd_recycle（回収枠・旧末尾）の全操作に同じ配置を渡す。|
|e82557.c|rx_ring・rx_scan・rx_pa、ru_restart と e82557_fg_service の scan_one、ru_restart と probe_ru の RU_START、e82557_tick と e82557_probe の reown、recv_frame の受信・回収を追従。probe・巻戻し・解放・隔離は両 handle を扱う。|
|e82557_probe_loopback.inc|初期化を新 API にし、完了待ち・OK・長さ・アクセス記録・データ比較の直接参照をすべて RFD 0 の VA にする。CB/TCB は第 0 領域。|
|e82557_irq/model.c|complete_frame・exercise のフレーム投入・全件完了、exercise の初期化、模擬 SCB ポインタを分割配置に合わせる。寿命ケースでは有効な PCI I/O 窓を与え、reset 後 CU/RU idle、ACK と CU_BASE/RU_BASE の command clear、EEPROM 幅検出・有効な単一宛先 MAC 3 語・compat 読みを返し、実 e82557_probe の DMA 段に到達させる。|
|e82557_irq/model.c、sfs_stale_peer/facade.c、tests/system/e82557_irq.py|既存 facade.o（実 lan_module.c）を再利用。driver 側の alloc/free を lan_module_dma_alloc/free に結び、wrapper 側の dma_alloc/free と driver の mark_leaked は実 dma_pool_math.c の dma_pool_state_alloc_buf/free/mark_leaked に接続。模擬 module_ref_acquire/release は種別ごとに同じ module_record を更新し、既存 IRQ 検査を維持する。|
|sfs_stale_peer/exchange.c|exercise の初期化で両 VA/PA を設定し、inject の模擬 peer 応答を dev が指す実領域に投入。既存 exchange の期待値も通す。|
|tests/system/e82557_irq.py、tests/system/sfs_stale_peer.py、tests/registry.toml|両 fixture を既存入口でビルド・実行し、既存変異の置換元を新しい呼出しに追従させる。下記の境界・寿命変異を登録する。|
|nic_e82557.c、lan_body.c、lan_module.c|既存 rx_free/ready の経路で実空き数を伝える。DMA の参照は lan_module_dma_alloc/free が所有し、driver で二重計上しない。|
|R4 dma_pool.inc|DMAP_NIC_BYTES を共有ヘッダの両 PAGES × MEM_PAGE_SIZE に置き換え、各 pre で非重複と返却後の空き 16 ページを検査する。|

##### 確保・停止と受入条件

IRQ 登録・BM 有効化前に DMA0_END、DMA1_END の順に要求する。第 2 要求が失敗したら第 0 handle を返し、alloc 理由で decline。両方確保済みの巻戻しと通常 release は既存の停止確認・解除手順の後に両方を返す。
lan_module.c の lan_module_dma_alloc/free では要求前に参照を取り、要求失敗または free 成功で 1 本戻す。実 wrapper を通して MODULE_REF_DMA の本数と各 handle の状態を別々に検査する。

|e82557_irq 寿命ケース（初期 pool 16 ページ）|実 wrapper の参照数・実 pool の受入条件|
|---|---|
|上記 SCB/EEPROM 応答で probe。wrapper より下で第 2 alloc のみ失敗させる|失敗分を wrapper が戻し、第 0 handle の free 後は参照 0、空きは開始時と一致。注入解除後の再 probe で両要求が成功する。|
|probe の IRQ 登録失敗＋reset idle で巻戻す。通常解放は同じ実 wrapper で両 handle を確保した RUNNING 状態から実 lan_module_quiet→IRQ/tick 解除→実 lan_module_release を通す（PHY・loopback の模擬を省く）|異なる両 handle を各 1 回返し、参照 0。再 probe で両 VA/PA を再設定する。|
|IRQ 登録失敗後の reset のみ busy にして probe 巻戻しを隔離。稼働中の停止経路と quiet でも同じ停止失敗を与える|既存の mark_leaked の各経路（e82557.c の failed_dma・e82557_probe・lan_module_quiet）で両 handle を各 1 回マークし、再利用させず参照 2 を保持する。|

##### 試験と変異

- 模擬 VA・PA を各々非隣接に置く。fixture は二つの backing から独立に期待アドレスを計算し、後半の実メモリへ識別できるフレームを投入する。製品経路で payload を受信し、同じ枠の完了・長さが回収時に消えることを検査。VA だけ／PA だけを先頭からの通算に戻す変異を別々に落とす。
- 18→19 と 22→0 で旧末尾の link がそれぞれ第 1／第 0 領域の先頭 PA を指すことを読む。各境界で満杯時は旧 EL 解除→新 EL 設定、非満杯時は新 EL 設定→旧 EL 解除を実書込で記録し、最後の EL が新末尾だけにあることを検査。移動先を旧領域に固定する変異と順序逆転を落とす。
- 両境界で dev が 19／0 の状態から RNR 再開させる。RU_START を模擬 SCB が受けた瞬間の SCB_POINTER が第 1／第 0 の RFD 先頭 PA と一致することを確認。開始先を他方にする変異を各境界で落とす。
- 第 2 要求失敗を注入する。巻戻し漏れ、通常解放で第 1 free を落とす変異、隔離で片側の mark_leaked だけを落とす両向きの変異を上表の条件で検出する。
- 23 件使用→1 件回収→RNR 再開→周回を通し、制御枠控除後の C16・C22 を確認する。空池では LAN 10＋PCM 4＋USB 1＋1、R4 の pre=2 では空き 2＋8 に大→小の順で収まる。空き 5＋5 は decline。
- 訂正 (2026-12-22)　上の同居計算は OHCI 1 台だけを数えた。LAN 10＋PCM 4＋USB 2×台数＋GeForce 1 で Ra266 は 19、最大 21 ページ。[DMA の池の設計](../mm/DMA_POOL_DESIGN.md) に従い 32 ページに拡大。

##### ハードウェア根拠と確認範囲

Intel 8255x Open Source Software Developer Manual は指定の docs/hw ディレクトリが存在せず、/home/hight/os32-tmp/ref 下でも発見できなかった。資料未照合。FreeBSD if_fxp.c:2631–2646、2684–2685 の個別受信バッファ、旧末尾への物理 link 設定と EL 解除に従う。PM は実機 Ra266 で simplified RFD の直後への受信、両境界の EL 移動後の継続、後半および先頭からの RU_START、PCM・USB 同居時の実 C を確かめる。
本稿は読取り設計。r2 での preflight は vmkernel.lz4・kernel.map 欠落。作業木読取り指定のためビルド・試験は未実施。実装後は対象登録検査・変更検査の --mutate、PC-98 make all、層検査を行い、PM は NP21/W の起動回帰を確認する。前景 1 本・協調切替を前提とし、並行 probe・悪意入力・装置故障の新規回復は扱わない。

##### 比較の結論

B で C22 と空き 2＋8 の両立を確定する。A は連続 10 ページと共通上限変更を要し、採用時のみ dma_pool_math.c の 33 KB 拒否コメントも更新対象となる。
C は単一領域に 20 件まで入り、DATA 上限は 19（19 件なら 18）で C22 に届かない。

反論なし。

##### H2 の実装で設計者が決めたこと

- 寿命ケースは facade.o の dma_alloc/free を objcopy で pool_dma_alloc/free に改名して実 pool に結び、IRQ 専用ケースと参照の検査を分ける。
- E82557_DMA0_PAGES と E82557_DMA1_PAGES は sys/include/e82557_dma_layout.h に置き、R4 とドライバが共有する。

#### H2n の実装で設計者が決めたこと (2026-12-20、設計者 astra)

- TX 6 ページと BNRY の 1 ページを引くと、空の ring は 16/32 KiB で 57/121 ページ。制御 6 ページを残した BULK_DATA の上限は 10/23 枚。
- RXQ を制御込み 23 枠とし、他予約のない NIC の上限は C10/C22。現行のページ・枠の観測口を使い、共有 allocator への引渡しは E-cap に送る。

#### H3 の設計 (2026-12-20、設計者 astra、sol・Opus レビュー済み)

**r1→r2 の変更**

- 原因判断に実験 D の成績と直接観測の限界を併記し、最終像での判定を明記。
- NE2K・82557 の回収済み 1 枚の引取りと装置側 take を受入・変異に追加。
- G1 の observe_poll の呼出条件を共有入口の各出口に明記。
- 既着分と途中残数を持つ GEM の装置なし・READY 喪失・解放を独立に判定。

基点 9371f0255。GEM を共有 FG に結線し、装置が回収済みの先頭フレームを demux が引き取る機会を戻す。

|PM の観測（CI 像、link-sh）|結果|
|---|---|
|G1 の GEM（b16f226a8）|7450 は通過。7455 early・late は計 12/12 失敗。new agent READY、OUT 00000008、初回 cui READY の待ちで停止。|
|7455 early 最終標本|G1 の units/time/demux は 12697/3375/25906、device は [0,25102,0]（すべて IO_MORE）。E0c は 41/991/12155。累積回数であり、個々の停止時刻ではない。|
|切り分け|A（RX 無進捗で WAIT）は 3/3 失敗、B（共有入口から旧 poll 1 回）は 2/2 失敗、C（ticking 中の poll_due 復元）は 2/2 失敗。|
|実験 D|GEM は G1 のまま、共有 demux の strict を 0 にすると 3/3 通過。|

有力な原因 (実験 D で 3/3 通過、停止時の直接観測は無い) は、共有 slice の期限が最初の demux より先に来ると引取りが 0 件になり、GEM の FG 受信が止まり得ること。修正の妥当性は最終像の受入で判定する。旧 IRQ poll と条件付き救済は残っているが、FG の受信全般を代行しない。装置の返り値や IRQ 繰越の変更だけでは復旧しなかった。

**改め（確定本文 2 箇所）**

1. §5「共有予算」行。共有 FG でも demux の最初の 1 単位に既存の例外を使う。実験 D と同じく take の失敗理由を増やさず、単位上限に達した場合も含める。slice が無い時、局所上限が 0、link queue 満杯の時は進めない。IRQ0 の時間枠判定も維持する。保証するのは受取を試す機会で、到着や配送の成功ではない。
2. §5「poll の入口」行。GEM の状態・watchdog・TX は旧 gem_poll の有界処理（最大 8 完了）を 1 take で行い、RX は descriptor ごとに 1 take。送信時に回収しない ring の満杯時間を延ばさず、D で通った回収粒度を保つ。

- rx_work_from_shared の製品の呼出元は nic.c の rx_service だけで、この budget を消費するのは nic_rx.c の demux。既存の rx_work_from_slice に揃え、strict フィールドと専用初期化を削る。b->max_units=1、同じ周回の再呼出で b->used を保持すること、link_more・rx_first の順序を保つ。失敗した take は slice.units を増やさず、b->used だけ 1 になる。
- NE2K は回収済み RXQ、82557 は確認済み RFD を同じ条件で最大 1 枚引き取れる。装置 BH・RFD 確認・RU 再開・link の take は必須のまま。CPU 別・NIC 別の分岐は要らない。

**GEM の共有入口（擬似 C、b16f226a8 の処理順）**

```c
g = acquired ? pm_lan_running_gem(0) : NULL;
if (!g) goto lost;
if (!fg_rx_left) {
    if (!io_slice_take(slice)) return IO_MORE;   // observe_poll を呼ばずに戻る
    now = g->io.tb(g->io.ctx);
    if (gem_poll(g, now, 8) < 0 || !pm_lan_running_gem(0)) goto lost;
    fg_rx_left = GEM_RX_SCAN_BUDGET;             // 8 descriptor
}
while (fg_rx_left && packet_count < GEM_RX_SLOTS) {
    if (!io_slice_take(slice)) return IO_MORE;   // 残数・head・既着分を保存し、observe_poll を呼ばずに戻る
    tail = (packet_head + packet_count) % GEM_RX_SLOTS;
    head = g->rx_head;
    budget = 1;
    rc = gem_rx_some(g, packet[tail], GEM_FRAME_BYTES, &packet_len[tail], &budget);
    fg_rx_left--;
    if (rc == GEM_OK) packet_count++;
    else if (rc != GEM_AGAIN || g->rx_head == head) break;
}
fg_rx_left = 0;
#ifdef KBOOT_GEM_RX_DIAG
observe_poll(g);
#endif
return IO_MORE;                                 // G1・実験 D の契約
lost:
packet_head = packet_count = fg_rx_left = 0;
#ifdef KBOOT_GEM_RX_DIAG
observe_poll(NULL);
#endif
return IO_MORE;
```

- IO_MORE は poll 型 NIC の次の確認機会を求める。RX 無進捗を IO_WAIT に変える A は採らない。静止中は既存の poll_now が同一 ms 内の後続周回で装置を飛ばし、demux・HELLO の期限判定と送信に予算を渡す。受信直後は毎周装置を進める。
- gem_poll は同じ now で状態・RX watchdog・TX を見る。RESETTING で呼ばれれば reset_step を一段だけ行い、途中で reset に入っても TX 回収へ進まない。adapter は READY の装置だけを借り、bind 外の reset/PHY を機種サービスに残す。TX 完了ごとに pending を減らし tx_started を更新、残件が 5 秒経過すれば reset。送信時の pending == ring 長−1 は AGAIN。
- IRQ poll は 1 回あたり最大 8 枚をコピーする (G1 は 4)。IRQ poll は入口で fg_rx_left を 0 にし、現在の rx_head から旧予算で回収する。FG 中の IRQ は次周を要求し、旧 2 jiffy 救済の所有を維持。acquire/release で FIFO と途中残数を初期化。RX 打切りでは FIFO を保持し、装置なし・poll 失敗・READY 喪失時だけ全破棄（解放時も破棄）。
- G1 からの容量変更は FIFO 4→23（packet と長さの増分 28,842 B）。公開 credit は空き枠×1514 B。既存 link queue 23 と合わせ制御 1 枠を引いた容量上限は C22。DMA RX128・公開124 は維持。allocator への容量の口は E-cap。診断は既存の observe_poll を残し、§5 指定の serial/count/head/done/kick の shift 0/16/21/28/35、幅 16/5/7/7/7 に読み書きを揃える。

**受入（実装後に実施）**

|入口|判定と変異|
|---|---|
|nic_dispatch の dispatch.c、実 GEM adapter|番号付きフレームで空の credit=23×1514、23 枚で 0、24 枚目は装置に残る。1 枚読むと 1514、再充填で 0、残りを順に読み 2..24 と空の credit を確認。変異は 4 枠へ戻す、tail の周回先を 1 枠ずらす。§8 の gem-adapter-host（旧 _start）の観点をこの模型で継承し、23 枠の容量判定と順序・解放の判定を独立にする。|
|同模型、実 dispatch と rx_work_take|模型 demux も rx の前に take。時計期限だけを切らし、単位に余裕がある slice と既着 2 枚で、同一周の再入を含め配送は 1 枚、装置走査は 0。単位切れでも同じ。厳格な先頭 take に戻す変異で 0 枚、used 判定を外す変異で 2 枚を検出。旧 observation 34 と逆向きの変異を登録し、旧 budget 用変異の置換文字列も更新。|
|lgy_irq/device.c（31–34）＋ nic_dispatch/dispatch.c の demux|NE2K の RXQ に番号付き 2 枚と装置側 backlog を用意。単位に余裕を残して時計期限を超えた同一周で、先頭だけを引き取り 2 枚目は RXQ に残る。BH の take 拒否で rx_next は進まない。変異は demux の先頭 take を厳格化、BH の take を迂回し、それぞれ配送数・rx_next で検出。|
|e82557_irq/model.c（39–43）＋同 dispatch|確認済み RFD 2 枚、後続の未確認完了 RFD、RU 再開待ちを用い、期限超過時に同一周で先頭だけを引き取る。後続 RFD の確認位置と RU 再開コマンド数は進まない（再開待ちは独立ケース可）。変異は先頭 take の厳格化、RFD 確認・RU 再開の take の個別迂回。配送数・確認位置・コマンド数で検出。|
|nic_dispatch、実 GEM adapter の全破棄|各ケースで番号付きフレームを FIFO に残し、RX 途中で take を拒否して残数を作る。①装置なしで FG、②READY を失って FG、③release の各出口直後に packet_head・packet_count・fg_rx_left が全て 0（head は事前に読出しで非 0 にする）。復帰・再取得後に旧フレームが出ず、次 FG は状態・TX から開始。FIFO または残数のクリアを外す変異を各出口で検出。|
|同模型、所有と予算|RX 走査途中で予算切れ→次 FG 再開、および間に IRQ poll→新しい head から FG を確認。bad descriptor も 1 単位。TX は満杯で AGAIN→最大 8 回収→回収した件数だけ再送可能を実 GEM TX の試験で照合。静止同一 ms の装置呼出数が増えず HELLO 再送・再接続後の応答が進むこと。|
|PM の ppc_link_session --gate weekly|計測なし・23 枠の製品構成で、最終の同じ link-sh 像で 7450/7455 × early/late 各 3 回（計 12 回）をすべて通す。初回 cui READY、new agent READY、OUT 00000008 まで既存判定を完走し各ログを保存し、IRQ の所要を 1 行記録する。欠落・再試行による置換は不合格。|

**実装差分の見積もり（変更行の概数）**

|ファイル|行数・対象|
|---|---|
|sys/net/{nic.c,rx_work.c,rx_work.h}|計 15、共有 demux の初期化統合・strict 削除|
|sys/platform/powermac/nic_gem.c、tools/ppc/link_sh_run.py|約 65＋4、共有入口・容量・診断の符号化と復号|
|tests/support/fixtures/nic_dispatch/dispatch.c、tests/registry.toml|約 110＋15、模型時計・FIFO・IRQ・再開の観測と変異。lan_nic_fg の local でも同じ模型と変異を実行し、週次 nic_dispatch は PM が照合|
|tests/support/fixtures/{lgy_irq/device,e82557_irq/model}.c、対応する模型の変異登録|両装置の期限超過時の引取り・take 判定を追加|
|docs/decisions/network/LAN_BULK_DESIGN.md|約 75、本節と上記 2 行の参照|

未決 0 件。U71 の前提で同時の FG 呼出、到達しない番号の一周、故障専用の再試行は扱わない。今回は設計のみ。実験 D の成績は PM の観測で、23 枠に拡大した最終像の受入は未実施。

##### H3 の実装で設計者が決めたこと

- 共有 demux は rx_service 入口で初期化した budget をそのまま使い、同一周の再入にも used を引き継ぐ。
- 全破棄の出口直後の判定には模型の翻訳単位に GEM adapter を取り込み、製品側に観測用の口を足さない。
- ppc_link_session の 12 回は PM が検査を 3 回回して取る。検査の形・週次の所要・CI の証跡の扱い (tests/infra/ci.py) は変えない (PM 決定、CI を重くしない)。

#### E-cap の設計 (2026-12-20、設計者 astra、sol・Opus レビュー済み)

##### r1→r2 の変更

- P1 排他：E の容量観測から予約判断・反映までを呼出側の IF=0 区間に定めた。
- P2 helper：既存 4 本を E-cap の試験で使い、製品経路への接続を E に割り当てた。
- P2 NE2K：部分占有・周回・空き 0 の期待値と固定値変異を追加した。
- P2 L=1・B=2：P=16・R=3 で C7 を確認する。
- P2 GEM：取得済み・非稼働時の容量と旧 byte credit を確認する。
- P2 collection_contract_regress：段 11 を削除し、登録 3 組の直接選択を実装報告で確認する。

基点 c54e0c7ce。E-cap は現在の空きを測る。窓の所有者、予約の寿命、wire 上の広告は E が実装する。

##### 1　実物の確認

初期設計と基点の食い違いは次の 4 件。後段で採用済みの値を右欄に示す。

|初期設計の記述|実装で使う値と根拠|
|---|---|
|§6 の共通 SW は現状一律 4 枠|H1 後は link 23、SFS 4。sys/net/nic_rx.c の link_frames と sfs_frames に別配列を持つ。|
|§6 の 82557 は単一領域を拡大|案 B の 19＋4 RFD。sys/dev/net/e82557/e82557_desc.c の E82557_RFD0_COUNT の分割条件と同ファイルの e82557_rfd が二領域を扱う。|
|H2n 前の NE2K RXQ は 8 枠|sys/dev/net/ne2000/ne2000.c の NE2K_RXQ_SLOTS は 23 枠。RAM サイズだけでは DATA 上限を決められない。|
|§6 の GEM 経路は 4 枠、DMA は 32／28 公開|H3 後の経路は FIFO 23。sys/platform/powermac/nic_gem.c の credit の credit は FIFO 空き×1514。H3 の DMA 128／124 公開とは別の量。|

**統合の判断（POLICY_DEV §1）**

1. PC-98・PowerMac とも LAN_BULK §6 の同じ受信許可を実装する。AC-NET-1 の受入単位は DATA 1 枚。
2. 装置差は既存 NetNicOps に閉じ、予約・換算は共通 link に一つ置く。両構成の共通式と host の実 adapter で照合する。
3. AC-NET-2 の受信所有と AC-NET-3 の制御予約に沿う。EtherType、再送時計、peer が読む窓の形式は既存計画に従う。

BSD の手本（設計上の対応）。

- FreeBSD sys/dev/fxp/if_fxp.c の fxp_add_rfabuf は RFA を末尾へつなぎ、旧末尾を開放する。OS32 は固定 RFD の完了確認・回収を空きに反映する。[FreeBSD fxp](https://github.com/freebsd/freebsd-src/blob/main/sys/dev/fxp/if_fxp.c)
- FreeBSD sys/dev/ed/if_ed.c の ed_rint は次の受信ページと CURR を照合し、回収後に境界を進める。OS32 は観測時の追加 PIO を避け、回収時の CURR を使う。[FreeBSD ed](https://github.com/freebsd/freebsd-src/blob/stable/12/sys/dev/ed/if_ed.c)
- OpenBSD sys/dev/ic/gem.c の gem_fill_rx_ring は if_rxr_get で補充可能数を取り、未使用分を返す。OS32 の link が受け取れる枚数は adapter FIFO が制限するため、FIFO の空きを渡す。[OpenBSD gem](https://github.com/openbsd/src/blob/master/sys/dev/ic/gem.c)

##### 2　口の形

sys/net/nic.h の内部 API。ページ制約の有無を型で区別し、空き 0 ページを「制約なし」と取り違えない。

```c
enum NetRxCapacityKind { NET_CAP_LEGACY, NET_CAP_SLOTS, NET_CAP_PAGES_SLOTS };
struct NetRxCapacity {
    u32 free_pages;   /* NE2K の 256 B ページ */
    u32 free_slots;   /* NIC があとで受け取れるフレーム数 */
};
/* struct NetNicOps の fg_service の後に追加 */
enum NetRxCapacityKind (*rx_capacity)(struct NetRxCapacity *out);

enum NetRxCapacityKind net_rx_capacity(struct NetRxCapacity *out);
u32 net_link_free_slots(void); /* 共通 SW queue の生の空き */
```

- out は呼出側の有効な一時領域。net_rx_capacity は既存の link_platform_lock 内で両欄を 0 にし、bound と op があれば一度呼んで種別を返す。内側の unlock は呼出時の割込み状態を復元する。
- net_link_free_slots() は sys/net/nic_rx.c:net_rx_queued() と同じく呼出側が IF=0 を保持する（契約は sys/net/nic.h:net_rx_queued）。E は NIC・SW・保存枠と未着予約を読む前から、追加許可を決めて予約に反映するまで、同じ IF=0 区間を保つ。
- 未 bind／末尾 op が NULL なら LEGACY。従来必須の rx_credit_bytes と bind_caps の条件は維持する。未 bind の byte credit は 0。
- LEGACY では旧広告だけが従来の link_credit_pages を使い、bulk の追加許可は 0。bytes だけから短フレームを収容できる枠数は復元できない。
- 対応済み NIC の停止時は自身の種別で容量 0 を返す。E 導入前の旧呼出しは従来どおり net_rx_credit_bytes を使用する。
- NIC と SW は占有済みを除いた値を返す。制御・他窓・広告済み未着を差し引く所有者は E だけ。新口は poll、配送、予約を行わない。82557 の完了確認は §4。

**E が使う計算**（sys/net/nic.h の既存容量計算 helper 4 本は変更しない。E-cap では試験でのみ使用し、製品経路への接続は E が行う）。

- 各段の未着を L＝旧枚数、B＝bulk 枚数とすると、枠予約 R=L+B、NE2K ページ予約 P=6L+5B。段を渡った占有とその段の未着を重ねて数えない。
- bulk の NIC 上限は SLOTS なら net_bulk_slot_capacity(free_slots,R)、PAGES_SLOTS なら net_bulk_ne2k_capacity(free_pages,P,free_slots,R)。
- 共通 SW には同段の R で net_bulk_slot_capacity を適用。net_bulk_capacity(NIC,SW,未予約保存枠) が追加許可（最大 32）。
- 旧 DATA を 1 枚増やすにも NIC・SW で各 1 枠、NE2K で 6 ページが要る。旧のページ側上限は max(0,free_pages−P−6)/6 の整数商。
- 新口では上記に制御分を含む。旧窓の wire 換算は link_stream_free() の byte 上限にも従い、従来の MARGIN=12 ページを上式の後で引かない。
- 例として空の 16 KiB 機で L=1、B=2 が全段で未着なら ring 側は (57−6−16)/5=7、RXQ 側は 23−1−3=19。保存・SW に余裕があれば追加 7 枚。

##### 3　各 NIC の値

|対象|ファイル・実装口|制御控除前の戻り値|他予約なしの空時上限|
|---|---|---|---|
|NE2K|sys/dev/net/ne2000/nic_lgy98.c の新 lgy_capacity。ne2000.c の ne2k_rx_ring_free_pages／ne2k_rx_queue_free を各 1 回読む|PAGES_SLOTS、(BNRY−last_curr+ring長)%ring長 と 23−rxq_count。停止時ページ 0 で grant 0|16 KiB は min((57−6)/5,22)=10、32 KiB は min((121−6)/5,22)=22|
|82557|sys/dev/net/e82557/nic_e82557.c の新 nic_capacity → e82557_rx_free|SLOTS、pages=0、slots=23−確認済 RFD 数。停止時 0|22|
|GEM|sys/platform/powermac/nic_gem.c の新 fifo_free_slots を credit と新 capacity が共有|SLOTS、pages=0、取得済かつ稼働中なら 23−packet_count、それ以外 0|22|
|共通 SW（x86・PPC）|sys/net/nic_rx.c の新 net_link_free_slots|LINK_SLOTS−link_queue.count。SFS の count は独立|22|

- NE2K の空ページは RAM 64/128 ページから TX 6 と BNRY 1 を除いた値。実配置は ne2000_control.inc の configure_ring_bounds と program_ring。BNRY の 1 と制御 6 は別用途。
- nic_lgy98.c の lgy_credit は min(ring, RXQ空き×最大フレームページ) を byte に戻す。新口は min の前の二量を渡すので E が 5/6 ページを選べる。
- link.c の link_stream_free と link_credit_pages の現行値は min(NIC bytes/256, stream空き/256) を先に取り margin を引く。SW 枠数も保存枠数もこの値には含まれない。

##### 4　82557 の credit

- 既存の e82557.c の e82557_rx_free を使う。RUNNING／RX_WAIT 時に rx_scan で先頭から未確認の連続完了を ready へ反映し、最大 23 件で止まる。
- 装置は次の FG より前にも完了を書ける。既存の ready と走査だけで正しい枠数を得られるので、別カウンタや途中結果での広告は導入しない。
- e82557_desc.c の rx_scan_one／recycle と分割配置、RU の再開所有は現行どおり。E は同じ広告判断で新旧両 credit を呼ばない。

##### 5　最終制御枠

- E-cap の受入は RFD 残り 1 → 生値 1 → 追加 DATA 0 まで。NIC の受信枠は ACK 専用に設定できず、広告の制限だけが相手からの DATA 枚数を抑える。
- E の受入は空から旧 DATA と BULK_DATA を混在させ、両窓の未着＋占有の上限 22 を維持。最後の枠へ ACK／HELLO を各ケースで入れ、FG で配送する。
- 既に 23 枚占有の開始状態では生値 0、追加許可 0。既着を引取り、後続制御の処理を確認する。満杯で失われた制御は既存再送を含めて検査する。
- 予約なし DATA を最後の SW 枠に入れない admission と制御優先は D/E の試験対象。枠を報告するだけではこれらは完了しない。
- Ra266 の計算中 STALE → RELEASE → RELACK 未回収 → resync は別の送り項目。救済中の再同期の要否は D/E の失効設計で決める。

##### 6　大きさ

- 32 bit ABI で NetNicOps は 24→28 B。製品の ops 定数は PC-98 の 2 表で計 +8 B、PowerMac の 1 表で +4 B（各表を含む構成）。
- 観測結果は呼出側の一時 8 B。フレーム配列、DMA 確保、常駐カウンタの増分は各 0 B。関数本体の .text と整列分は実装後に両機種の map 差分で記録。
- 起動 FD の配置・内容指定、KAPI、kdebug は変更不要。実装後の像サイズは make all の生成物で確認する。

##### 7　ファイルと段

全行「変更」。新規ファイルなし。行数は追加・置換の概算。上から順に適用し、同じファイルの変更を一段に集める。

|段|ファイル|約行|変更内容|
|---|---|---:|---|
|1|sys/net/nic.h|14|型、末尾 op、共通 2 関数の宣言|
|2|sys/net/nic.c|12|新 op の dispatch と未対応分岐|
|3|sys/net/nic_rx.c|5|LINK_SLOTS と実 count を使う観測|
|4|sys/dev/net/ne2000/nic_lgy98.c|8|ページと枠を個別に返し ops に接続|
|5|sys/dev/net/e82557/nic_e82557.c|7|既存 free の単位を保持して接続|
|6|sys/platform/powermac/nic_gem.c|12|稼働条件と FIFO 空きの式を共有|
|7|tests/support/fixtures/nic_dispatch/dispatch.c|20|bind と GEM の実 op|
|8|tests/support/fixtures/lgy_irq/device.c|12|ring 制限と RXQ 制限|
|9|tests/support/fixtures/e82557_irq/model.c|12|未確認完了と残り 1|
|10|tests/support/fixtures/lan_bulk_queue_host.c|8|実 SW queue の満空と SFS 分離|
|11|tests/registry.toml|約 20|入力、受入変異、下記の PPC 3 行|

##### 8　試験と変異・登録の直し

|受入|既存入口・期待値|落とす変異|
|---|---|---|
|旧 op 救済|nic_dispatch の model ops と未 bind で LEGACY、従来 byte 値と未 bind の 0 を確認|NULL op を SLOTS と報告|
|NE2K の単位|lgy_irq の実 adapter で空の 16/32 KiB の組 (57,23)/(121,23)、C10/C22|free_pages に旧 byte credit/256 を転記（32 KiB の ring を RXQ で隠すケースも投入）|
|NE2K の ring 占有|lgy_irq で両 RAM サイズとも RXQ 空き 23、未着 0。部分占有で BNRY が last_curr の 16 ページ先なら (16,23)・C2。ring 末尾から先頭をまたぐ距離 11 なら (11,23)・C1。同位置なら (0,23)・C0|free_pages を RAM サイズ別に空時の 57/121 に固定|
|未着 L=1・B=2|空の 16 KiB の実測値に既存 net_bulk_ne2k_capacity(57,16,23,3) を適用し、SW と保存枠に余裕があるとき C7|ページ予約 P を無視|
|NE2K の二段|32 KiB、RXQ 使用 20 で (121,3)、追加 2。16 KiB で ring 側だけを使う境界も確認|slots を常時 23 に固定|
|RFD 未確認完了|e82557_irq で後半領域を含む 22 件を HW 完了にし、先に FG を呼ばず生値 1、全完了で 0、1 回収で 1|credit 読出し時の rx_scan を外す|
|制御の一重控除|同模型で空時 23、既存 helper 適用後 22、残り 1 で 0|adapter が先に 1 を引く|
|FIFO|nic_dispatch 実 GEM の満杯→読出し→再充填で生値 0→1→0、release 後 0。既存 byte 判定も維持|packet_count を無視|
|FIFO 非稼働|nic_dispatch で取得したまま GEM を停止し、FIFO に空きがある状態で SLOTS、(0,0)、旧 rx_credit_bytes() も 0|取得済みだけを条件にして稼働判定を外す|
|共通 queue|lan_bulk_queue で link 満杯 0、1 枚引取りで 1、SFS だけ満杯では 23|link_queue.count を sfs_queue.count に置換|

- lgy_irq/device.c の仮 net_lgy98_adapter 定義を実 nic_lgy98.c の include に置換し、既存の RAM・rxq_count 模型で lgy_ops.rx_capacity を呼ぶ。fixture 自前の換算だけでは adapter の変異を検出できない。
- 固定の期待値は lgy_irq/device.c の 57/121、e82557_irq/model.c の C22/C16、nic_dispatch/dispatch.c の 23×1514 と解放順を残し、新口を独立に検査する。
- lgy の小さい方が ring になる旧値と新値が同じでも、RXQ 使用 20 なら旧 min は 18 ページ、生値は 121。これで min を先に取る変異を検出する。
- nic_dispatch と lan_nic_fg(local) の共用 fixture・対応変異を両登録で追従。perf_select の固定 adapter コンパイル一覧は同じ 3 ファイル。新規翻訳単位はない。
- 登録の sources には各模型が実際に読む adapter、nic.h、queue 実装、変更した fixture を対応づける。既存変異の old 文字列に掛かる式は更新後も同じ故障を注入する。
- tests/registry.toml の次の各 sources 配列に文字列を 1 個ずつ追加する。

|check|追加する要素|直接選択で必要な config|
|---|---|---|
|ppc_link_session|`"sys/platform/powermac/nic_gem.c"`|link-sh|
|ppc_product_rshell|`"sys/platform/powermac/nic_gem.c"`|powermac|
|ppc_dma_pool|`"sys/platform/powermac/nic_gem.c"`|link-sh|

- 登録後に python3 -B -m tests.infra.ci run --check test_registration。実装報告に tests/support/impact.py の direct_checks(rows, "sys/platform/powermac/nic_gem.c", "ppc") の戻り集合を示し、上の 3 組の包含を確認する。tests/infra/collection_contract_regress.py は変更しない。
- weekly は全選択になるため週次 plan の包含だけでは登録の証明にならない。週次限定の実行は PM。通常 CI に新しい guest 起動を追加しない。
- 実装後は変更した模型の local／通常登録を --mutate、関連の perf_select、層 4 検査、両機種 make all を完走する。PM は週次 3 行と実機の制御配送を確認する。

##### 9　未決

ユーザー判断は 0 件。既予約の引継ぎ・再広告と救済中の再同期は既定の後続段に引き渡す。

設計のみ。基点照合済み。読み取り指定に従いフォントのコピー・ビルド・試験は未実施。
preflight はフォント関連 6 件と vmkernel.lz4、kernel.map の欠落を報告。ログは /home/hight/os32-tmp/run/lanbulk-ecap-design/preflight.log。

##### 確定 (2026-12-20、sol 第 2 回・Opus 第 1 回、PM が反映)

- R1 (Opus P3): §8「未着 L=1・B=2」の変異「ページ予約 P を無視」は外す。helper は E-cap で変えず、lan_bulk_capacity_host で既に検査されている。試験の行 (C7) は残す。
- R2 (Opus P3): §8「NE2K の二段」の 16 KiB の境界は、RXQ 使用 12 → (57,11)・C10 (ring と RXQ が等しい)、使用 13 → (57,10)・C9 (RXQ 側が効く) で確かめる。
- R3 (Opus P3): lgy_irq が実物の nic_lgy98.c を include するので、tests/registry.toml の lgy_irq の sources に "sys/net/nic.h" と "sys/net/link.h" を足す。
- R4 (Opus P3、E への送り項目): 口は段ごとの占有を返さないので、E が「その段の未着」を分けられない時は link 未着として数えてよい (許可が減る側で安全)。

##### E-cap の実装で設計者が決めたこと

- GEM の非稼働は実 adapter を取得したまま模型の offline を立てて観測する。
- 旧 op の byte credit と bind 済みの dispatch を区別して観測できるよう、dispatch 模型の 82557 の空きを 19 に固定する。

#### Cw の実装で設計者が決めたこと (2026-12-20、設計者 astra)

- リンク所有者が secure な HostFS を渡し、台帳を排出した後に worker を終了して HostFS を閉じる。単一 worker が投入順に fd を扱う (tools/host_bulk_io.py の BulkIO.shutdown)。
- READ は flags の書込みビットを使わず、開始時の fd の長さから offset を引いて要求長までに限る。EOF 以降は長さ 0、以後の短い pread は IO とする (tools/host_bulk_io.py の BulkIO._open・BulkIO._run)。
- WRITE は HostFS の許可範囲で CREATE と TRUNC を独立に適用する。部分書込みの途中で失敗したブロックは未完了とし、SerialFS の OS32 エラーを Future の値で返す (tools/host_bulk_io.py の BulkIO._run)。 CLOSED の written_bytes は下限で、途中で失敗したブロックの書けた分は数えない。
- 仮想目録の READ は event loop の OPEN で全内容を bytes に固定し、pread はその範囲を返す。OPEN・pread・close は同じスレッドで完了済み Future を返す。

## 縮め (2026-12-20、ユーザー決定)

### 1　実物と削除時の引継ぎ

実物との食い違いは次の4件。未結線の段と、今回変更する方針は別に記す。

|番号|記述と照合結果|設計への反映|
|---|---|---|
|1|依頼の sys/net/rshell_lan.c の実体は userland/shell/rshell_lan.c (操作受付・READY・終了)|シェルとそのリンク規則を対で変更|
|2|旧設計の「前景が途絶えると tick は demux だけ」に対し、nic.c:net_jiffy は link.c の link_irq_rescue_tick の旧 op 救済も起動|二つとも外す|
|3|LAN_OPERATOR §前景進行の rx_finish 内 link_tick に対し、nic.c の rx_finish は poll・reset の後始末、link 処理は rx_service から呼ぶ|固定順の link は guard 解放前の前景から呼ぶ|
|4|設計のコピー3回に対して再点検の見積りは 82557 が5回、GEM が6回。後者も推測で実測値なし|コピー回数を合否に使わず、測定像で保存完了まで採る|

- 新 op が queue に残り得るのは J が VFS 呼出しを所有する転送中。その間は前景待ちが link を進める。旧救済の条件（link.c の link_irq_rescue_due、所有者なし、最後の前景進行から10 jiffy 以上）が成立しないため、旧 op を探して追い越す必要がない。
- nic_e82557.c の NIC ops と nic_lgy98.c の NIC ops の poll は NULL。nic.c の net_jiffy の IRQ0 からの demux は bound->poll が条件で、両 NIC の受信を取り込めなかった。装置自身の IRQ 処理は維持する。
- 受信本文の見積りは 82557 が RFD → rx_frame → link_frames → link_rxbuf → B2 slot → 保存先（5回）、GEM が RX DMA → GEM FIFO → rx_frame → link_frames → link_rxbuf → B2 slot → 保存先（6回）。nic_rx.c の net_rx_demux_budget・take_slot、nic_gem.c の GEM FIFO、bulk_rx.c の DATA 受信。結線後のコピー観測と突き合わせる。
- build/sources/ownership.mk の bulk 所属 の bulk_tx.c / bulk_rx.c は実体試験用。両機種の製品 source set へ入れるのは D。
- sys/net/link_rx.inc:link_paylen_ok・link_dispatch に op 12–20 の製品受信先がない。host_agent.py に host_bulk の参照もない。
- sys/net/nic_rx.c の RxQueue は link 23 / SFS 4 と順序表。net_link_free_slots は link の空きだけを返す。
- sys/net/link.c:link_legacy_op、link_rx.inc:link_rx_pump が IRQ 用に旧 op を選ぶ。FG は先頭から取る。
- build/programs.mk の診断 ELF 規則 は診断 ELF の依存、gshell のリンク規則は製品 gshell に session.o を結合する規則。前者は残す。
- userland/gshell/src/gserial.rs の lanstim が FFI・step・cancel・命令、wm.rs:present_lanbench が表示完了の口。
- userland/shell/lanbench_session.c の session が進行・開始・結果・状態・取消。測定像がこの状態を所有する。

|現在の副作用（入口）|削除後に誰がいつ引き取るか|
|---|---|
|nic.c:net_rx_schedule が pending と io_request を立てる|装置 IRQ の ack・要求を残す。前景開始時だけ pending を消し、処理中の新着要求を残す|
|net_jiffy が link_due を立て、裏 demux のため pending を消す|jiffy は通常の装置 tick と前景要求だけ。裏の pending 消去を削る|
|net_tick の poll_due と rx_finish の持越し|非共有 poll が所有中なら1回に畳む。終了時に poll→schedule、reset_due を回収、最後に保留 unbind|
|link_dispatch_fg の last_fg_jiffy 更新、IRQ 救済の busy 判定|救済時刻と救済専用所有印を削る。既存の NIC 所有中は再入せず要求を戻す|
|link_tick_round が RX→host deadlines→timer→TX→notify を進める|全て前景で進める。時間は jiffy の経過を読み直し、失効した要求を成功にしない|
|IRQ 内旧 DATA/通知・再送 ACK|前景の旧 op ハンドラが同じ seq/ack・重複抑止を実行。IRQ から wire ACK は送らない|
|nic_rx.c:take_slot の順序詰め、net_rx_take の空時 poll・容量不足|環状 FIFO で先頭だけ取り出す。空時の既存 poll、AGAIN、NOSPC 時の長さと先頭保持を保存|
|net_rx_reset が保留または順序を再初期化|所有中の reset は既存 reset_due、終了時に対象 FIFO の head/count をゼロ|
|rx_service の最初の順の交替、二巡目、link_more|一巡の全段を固定順で実行。どこかに残件なら IO_MORE／再要求。新着がなくても期限を調べる|
|link_fg_find の期限・通知の探査と TX 失敗時の持越し|毎巡に期限・通知・TX の機会を設け、NIC 未受理で送信済みにしない|
|LAN 待ちの idle と host deadline|FG1 の既存待ちで IRQ を許し、所有解除後のみ休止。進行可能なら次の巡へ直行|
|lanbench_cancel が fd と測定状態を解放|測定像の終了・mode 変更で同じ cancel。製品には開く入口も状態も置かない|

### 2　転送の寿命と境目

- D は op の向き・長さ・世代・peer・rid を検証し、現転送へ配る。HELLO の世代変更、終了、切断で保存先と再送枠を解放する。
- OPENED/INLINE と失敗結果、重複 DATA、ACK、CLOSED、META/RESULT の既存 wire を用いる。旧 DATA の credit は別の単位のまま。
|方向|OPEN.rx_slots（ゲストの提示上限）|成功 OPENED.rx_slots（ホストの決定）|確定時点|
|---|---|---|---|
|READ|OPEN 前に progress_fg(NULL) で既着 FIFO を排出し、少なくとも1枠を確認してから送信する。空き待ちでも handle の終了を検査する。送信直前の min(32, link FIFO 空き, 確保した受信 slot 数)|min(提示値, ホストの対応枠数)|ホストは初回 OPEN 受付で選び、ゲスト B2 は成功 OPENED の 1..提示値を検証してその値を C に採用|
|WRITE|送信側の対応上限（最大32）|初回 OPEN 受付時の min(提示値, ホストが確保できた受信枠数)|ホストはその値を OPENED に保存し、ゲスト B1 は成功 OPENED の範囲を検証して同じ C で開始|

- 再送 OPEN へは台帳の同じ応答を返す。ゼロ空きなら AGAIN、確保失敗なら既存の資源不足エラー。成功した C は終端まで固定。旧窓の MARGIN=12 を保持。
```c
advertised_grant = grant = min(total_frames, C);  /* 成功 OPENED */
grant = min(total_frames, base_written + C);      /* 連続保存後 */
if (ack_send_succeeded) advertised_grant = grant; /* 未送なら pending を保持 */
if (frame >= advertised_grant) return false;
```
- bulk_rx.c の OPEN・受信・保存 の B2 を引き継ぐ。DATA の ID・長さ・offset・整列・組番号・本文長を検証し、既着分は再保存せず ACK。未広告の範囲は保存済み grant 内でも受理しない。

- OPEN 後に NIC/SW が満杯なら既存の停止・drop を許す。保存していない番号の received は立てない。受理済み本文は written まで保持。
- 送り手は bitmap の穴だけを既存 RTO で再送。最終 ACK 喪失には転送 ID 付き PROBE。C の再計算・別途の窓広告・制御8枚の計数はしない。
- D の TX は既存の制御・通知を先に試し、次に bulk を1枚試す。期限・回数・失敗通知は B1/B2 の状態を利用する。
- J は read_stream/write_stream 一呼出しが最大32768バイトを引き受ける。要求が大きければ短い成功を返し、次の呼出しが続きを扱う。0バイトは既存 VFS 意味を維持。
- 以下は呼ぶ順を示す擬似コード。bulk_work の登録、専用 busy、4段の巡回、440µs/4単位の調整は置かない。

```c
n = min(request_bytes, 32768u);
/* 以下は設計擬似コード。start_request は link_host_open の slot 選択・初期化を共用し、
 * owner/gen/epoch/rid と既存 deadline を一度だけ取得。初送は旧 REQUEST でなく OPEN。 */
h = start_request(direction, offset, n);
if (h < 0) return h;
/* OPEN 初送で無進捗時計を開始。再送では更新しない。
 * 以下の受信処理は epoch/rid と状態を照合してから行う。 */
on_first_success_OPENED: link_host_progress(h);     /* INLINE もここで確定 */
on_each_new_accepted_DATA: link_host_progress(h);   /* B2 の新規受理。重複は除く */
on_ACK_advancing_WRITE: link_host_progress(h);      /* 同一 ACK の再受信は除く */
on_send_CLOSE: /* 再送を含め時計を更新せず CLOSED を待つ */;
on_first_valid_CLOSED: link_host_progress(h); finish(request);
/* CLOSED 待ちまで期限走査の対象に保つ。旧 RESP 全受信／DONE に早く移さない。 */
while (!terminal(request)) {
    result = progress_fg(NULL); /* J は各巡でローカル slice を取得 */
    if (handle_failed(h, owner)) { fail(request, handle_error(h, owner)); break; }
    /* service_link_fg は受信、期限、通知、送出と現転送の保存を進める */
    if (!terminal(request) && result != IO_MORE && needs_external_event(request)) existing_fg1_wait();
}
err = handle_error_if_any(h, owner); /* 同世代の期限切れは HOSTDOWN */
link_host_close(h, owner);           /* 成否とも返却。rel_pending は RELACK/resync まで予約 */
return err ? err : completed_bytes_or_error(request);
```

ne2000.c の batch と ne2000_data.inc の batch は batch 内 demux 専用入口に接続する。IRQ・ticking・unbind_due・!bound を旧 rx_service と同じ順序で拒み、受理時だけ ticking を立てて既存 batch_budget で demux し rx_finish で返す。link は外の前景巡へ残す。nic_rx.c の net_rx_take の net_nic_poll_once は progress_fg(NULL) を呼び、SFS の空読み後も 82557 の RFD を走査する。

既存 NET_RX provider は progress_fg(provider_slice) を呼ぶ。以下は両入口で共用する一巡。lock は IRQ 状態を保存・復元する既存の短い区間を表す。
```c
if (!irq_enabled() || irq_depth()) { net_rx_schedule(); return IO_MORE; }
lock();
if (ticking || batch_depth) { net_rx_schedule(); unlock(); return IO_MORE; }
if (unbind_due || !bound) { unlock(); if (unbind_due) net_unbind(); return IO_DONE; }
ticking = 1; unlock();             /* net_tx → idle_work_run の内側は上の再入出口へ */
s = provider_slice ? provider_slice : &local;
rc = provider_slice ? io_slice_limit(s, NET_RX_WORK_LIMIT_US, net_perf().scan)
                    : io_slice_begin(s, NET_RX_WORK_LIMIT_US, net_perf().scan);
if (rc < 0) more = true;           /* pending/due を消費せず共通出口へ */
else {
    lock(); pending = link_due = 0; unlock();
    more = fixed_round(s, provider_slice == NULL);         /* §3。IRQ を許した前景で実行 */
}
lock(); more |= pending || link_due; if (more) io_request(IO_SVC_NET_RX);
rx_finish(); more |= pending || link_due; unlock(); /* 遅延 poll/reset と ticking の解放 */
if (unbind_due) net_unbind();
if (!bound) return IO_DONE;
return bound->poll || more ? IO_MORE : IO_WAIT;
```

- link FG は通常の既存 NET_RX provider と J の直接待ちで共用。後者は装置・link のロックを持って待たない。IRQ 内から保存先を呼ばない。
- VFS の呼出し元がバッファを所有し、READ の written は順番どおりそこへ渡した時に立てる。WRITE は worker の保存結果まで待つ。
- CLOSE エラー・部分書込み・世代変更は既存の部分完了／エラー契約。結果不明の WRITE を再 OPEN しない。
- F は host_agent が LIST に能力を出し、受信 dispatch→host_bulk、worker 完了→ACK/終端応答を結線。未対応は明示エラー。
- C/Cw/K は送受信の水位と rid=0 PROBE を今回は維持する。現件＋直前の終端本文に制限しても、古い CREATE/TRUNC/META の再実行禁止には世代内で古さの判定が要る。
- 既実装の非周回 rid と短 READ 再提示はこれを満たす。rid=0 は次の要求が来ない時に保持を解ける。削減のため wire・両 peer・vector を改める利益は小さい。

### 3　四つの削除単位

|単位|消すもの|残す境界と利用者への影響|
|---|---|---|
|裏の救済|nic.c:net_jiffy の裏 demux、link.c の link_irq_rescue_due・link_irq_rescue_tick の due/tick、時刻更新、救済専用プローブと宣言|82557 の IRQ ack/RU 再開、LGY の IRQ ack/OVW、GEM の poll/要求は各装置に残す。切断・世代更新を次の前景が処理|
|選択取り出し|link.c の link_legacy_op の判定、link_rx.inc の link_rx_pump の rescue 分岐、nic_rx.c の net_rx_take_match の take_match、両 order 配列|両機種同じ FIFO。旧 op の追い越しが消える。link 23枠、SFS 分離、82557 の分割 DMA 配置を保持|
|予算の巡回|nic.c の rx_service の link_first/rx_first/一巡内 retry、link.c:FG_RX 以下の探索位置 fg_next と巡回|装置→demux→link を一度ずつ。装置固有の有限 scan と一時中断の再要求は維持|
|測定口|製品 rshell/gshell の begin/echo/result/present、step/cancel/FFI、session.o の常時リンク|同じ測定用シェル構成に命令と後始末を閉じる。通常の serial/LAN 入力・通知・表示・mode 変更はそのまま|

- 固定順の各段にはその段の既存有限処理を一回許す。先頭段が共有 slice を使い切るたびに後段を飛ばす実装は不可。新しい段別割当表も不要。
```c
/* fixed_round(s): 一巡に各段を一度。残件は次巡へ渡す。 */
if (poll_now && bound->fg_service) device = direct ? bound->fg_service(s) : fg_service_with_one_unit_cap(s);
else if (poll_now && bound->poll) poll_once_under_guard();
/* direct は装置と別に同じ既存有限 scan/time の demux slice を開始する。 */
rx_work_from_slice(&b, demux_slice); /* provider は s。used=0、max_units=~0u */
count = demux_fifo(&b);                    /* take 失敗でも used==0 の先頭引取りを1回許す */
for (i = 0; i < (direct ? max(1, count) : 1); ++i) if (!link_rx_one()) break;
deadline_one(); timer_one(); notify_one(); tx_one();
return device_more || demux_backlog || link_backlog;
```
- 装置は既存の idle poll 条件を使い、provider 経由だけ slice の残単位を最大1に制限して呼び、復帰時に元の上限を戻す。demux の2枚目以降には take 成功が必要。link RX 以外の各入口は slice の残りに依存せず、該当する仕事を高々1件進める。残件判定は新着・未処理・送信再試行を含む。H3 の 7455 で装置処理直後に期限切れでも回収済み先頭を渡せる。
- 一巡の推測（実測前）。連続受信・空き枠あり・時間切れなしなら scan=8 で GEM は最大8枚、82557 は RX の巡で最大8枚、TX 完了と交互なら平均4枚。部分走査・空振りならさらに減る。8.75×10⁶ B/s に許される平均巡長は「実データ B/枚 × 枚/巡 ÷ 8.75」µs。1024 B の最大 bulk DATA で 82557 は468–936 µs、GEM は936 µs。比較用に最大 link payload 1400 B 全部を本文と仮定すれば同じ4–8枚で640–1280 µs、8枚で1280 µs。後者は現 wire の bulk 本文量には使えない。M0 後に未達なら、①メモリまでのコピー回数・バイト数、②host Python の生成・送出間隔、③実際の枚数と一巡の長さ（装置・demux・link）をこの順に測る。
- link_fg_enter/leave の link_busy と last_fg_jiffy、救済用の last_idle_jiffy 更新を削る。共通入口は ticking が所有する。link_tx_kick の running は独立に TX buffer を守るので送信完了まで保持する。
- 測定像の選択は build/select.mk の測定構成 と同じ x86 の TICK_PROBE_BUILD=1 または ppc の INPUT_MEASURE_DIAG_BUILD=1 かつ FEATURE_KDEBUG=1。build/programs.mk と build/ppc-user.mk の rshell 用 shell/*.c から session を外し、測定構成だけ戻す。gshell.elf の依存・リンクにも同じ条件を使用。C の命令表・Rust の FFI、step/cancel/present を同条件でコンパイルし、build/programs.mk の GSHELL_FEATURES に測定時だけ Cargo.toml に宣言する lanstim feature を加え、Rust 側は cfg(feature = "lanstim") で切り替える。通常／測定で rshell と session の .o、リンク生成物の出力先を分け、像は選択中の生成物に依存させる。通常→測定→通常の両切替で命令とリンク参照を検査する。
- link 内は FIFO 受信→期限と再送→通知・制御→通常送出を一巡。bulk 送出失敗で次巡の RX や通知を止めない。
- 23枠を共有する間に制御が落ちても通知・要求の既存再送を使用。通知と旧窓の番号／ack を bulk bitmap に混ぜない。
- 82557 は19+4の RFD 配置、LGY は既存 RXQ/ring と PIO の続行、GEM は FIFO 満杯時の保持と次の FG 再開を残す。
- GEM は有効な装置での slice 中断なら既着 FIFO と残走査数を保持する。満杯時は既着 FIFO を保持し demux 後に走査再開。通常 poll への切替では途中走査を終了。装置なし・READY 喪失・poll 失敗・release は FIFO と途中走査をともに全破棄。
- transport は前景再開時に link_host_api.inc の link_deadline_step の無進捗期限を評価。全受信済みのローカル読出しを除き、失効した handle を STALE にして同世代では HOSTDOWN を返す。RELEASE が要求再送を引き継ぎ、元の予算で RELACK を待つ。RELACK なら解放し、再送・probe の上限なら link.c の link_timer_step 以下から link_resync へ進み、旧状態を落として HELLO で再確立する。世代変更後の旧 FD は STALE。
- 操作受付側は既存の2秒間隔で READY を再提示し、新規操作を受ける。結果不明の WRITE は再実行しない。
- AC-NET-1 に旧 page credit と新 OPEN の枠単位・再送を併記。前景停止と復帰は LAN_OPERATOR に手順を置いて AC から参照。

### 4　順序と規模

各行は半日〜1日を目安にした実装単位。行数は製品・ホストの削除/追加の概算で、試験・文書は別。先に削ってから D の受信先を一つにする。

|順|段・差分見込み（削除/追加）|取り込み条件|
|---|---|---|
|M0 前|段1前、Ra266 の現行 /host → メモリを1回採取|本線 PM から実機ノートへ依頼。入力・時計・像 SHA を記録|
|1a|IRQ 救済 65/10|旧 op を前景だけで処理、既存 tick の装置要求を確認。ppc_link_session weekly の 7450/7455 × early/late 各3回、計12回を PM が取り込み前に確認|
|1b|測定像 55/35|1a と製品ソースが分離。測定像で実際に begin→present/echo→result|
|2|FIFO 50/18|1a 後、選択呼出しゼロ、両 queue の wrap と reset|
|3|固定順 135/45|1a,2 後、待ち内の装置・link 両方が進む。ppc_link_session weekly の 7450/7455 × early/late 各3回、全12回が既存起動判定を通過|
|4a|E の容量契約整理 80/20|段別容量専用の helper・driver callback と試験を除去、旧 credit と DMA は保持|
|4b|F の host 結線 5/90|host だけなら2–4a と並行可能。実際の広告有効化は対向 D 完了後|
|5|D の RX と失効 10/100|3,4a 後。source set に B1/B2 を含め、両機種で同じ wire 判定|
|6|D の TX と OPEN 固定窓 10/65|ACK、通知と EOF/失敗、両方向の終端まで|
|7|J の直接待ちと VFS 5/85|5,6,F 後。実メモリへの読出しと部分完了|
|8|L の両機種接続と回帰 15/65|既存 serial・CD・常駐 mount を各入口で確認後に旧経路整理 M|
|M0 後|全実装後、同一条件で Ra266 のメモリ読出しを1回採取|本線 PM が実機ノートへ依頼して前値と比較。os32powerpc は直接操作しない|

- registry.toml・ownership.mk と設計本文は共有。並行段は自分の登録差分を同梱し、PM が行単位で順に取り込む。
- I は実装も登録も0行。E12、C16/C22 比較、予約帳簿、公平性カウンタ、救済中再同期に後続段を割り当てない。

### 5　検査と受入

- 登録の入力と変異の固定一覧を下表に示す。対象登録に covers キーはなく、何を守るかをここに記す。行番号は基点の registry.toml。
- lan_link_rescue の fixture から前景期限・旧 DATA・通知再送のケースを通常の前景試験へ移し、救済登録とその固有変異を外す。
- lan_link_contract は救済時刻・引数の型固定を外し、存続する FG/tick 宣言だけを検査する。
- lan_bulk_queue は sfs_count と FIFO の満杯・空き・wrap・NOSPC/reset を残す。選択位置・空き順序表の変異は消す。
- lan_bulk_capacity の既存5変異と段別容量 fixture は削除。固定 C の検査は既存 RX／結線試験に加え、単独の全機種容量行列を作らない。
- nic_dispatch と lan_nic_fg は 旧 retry・救済時刻の目印を削る。shared_first_strict と strict_legacy_take の旧 fixture は固定順で先頭 demux を飛ばす変異に置換。残件再要求・装置 poll 条件は新入口で検査する。
- 旧容量専用の offline_slots/fifo_empty/legacy_slots、empty_rxq/empty_pages/merged_pages、reserve_twice/stale_rfd と local 対応は容量 API と同時に除去。旧 byte credit の境界を残す。
- perf_select は現存する scan、PIO、DMA の設定反映を保持。rx_service 旧分岐を指す変異は固定順の同じ設定取得へ移す。
- e82557_irq/lgy_irq は DMA 後半、IRQ ack、再開要求、OVW、PIO の有限進行を維持。lan_nic_fg の同じ装置 fixture にも同じ期待値を反映。
- lan_bulk_bench は製品の測定命令を前提とする起動先だけ測定像に変更。lan_bulk_probe は測定像の時計とコピー観測に限定。
- B1/B2/wire/host_ledger/host_io/fs_meta の vector、欠落・重複、保存順序、INLINE と close 失敗、300回短 read を維持。
- E の反証は OPEN 後に queue の空きを変えても C 一定、grant は base とともに進むこと。満杯で1枚落として転送終了・バイト一致まで確認。
- J の境界は 32767/32768/32769、EOF、途中失敗。最後は短い成功後の次呼出しで残り1バイト。通常像では lanstim のリンク参照なし。
- host 模型では偽時計で同世代 HOSTDOWN、RELACK と再送上限の両分岐、resync→HELLO 後の旧 FD の STALE、操作側の再 READY→新規 read 成功を確認。長い無 syscall 計算中の生存保証と10 jiffy 境界試験は廃止。
- 実像は LGY/NE2K を NP21/W（本線→pc98emu）、82557 を Ra266（本線→実機ノート）、GEM を QEMU で確認する。各機で READ の OPENED を返した直後、DATA 前に host_agent を停止。J の呼出しが既存の無進捗期限で HOSTDOWN を返すことを記録する。別走行では未完了 handle を保持して syscall なしで1秒超計算し、復帰で要求が続く場合と HOSTDOWN または STALE の後に再 READY する場合の双方を受け入れる。固まらず、新規 read の内容が一致することを確認する。HOSTDOWN の走行では計算前に host_agent を停止する。PC-98 は faulttest.c の do_loop（faulttest loop 2）の較正と spin を使用し、較正後に handle を開き、同一 owner のまま計算する測定入口に結線。PPC は faulttest が pc98 専用なので、この有限 spin と前後の時計採取だけを測定像に入れる。実測の前後差が1秒超の走行を採用する。
- R の C16/C22 比較を削除。実機受入は Ra266/82557・100Mbps の通常 /host → メモリ、4MiB を ≤32KiB ずつ読み、本文を照合。
- 同じ測定像・時計で最初の read から最終 read 復帰までを計り、4194304 B ÷ 経過秒の5試行中央値 ≥8,750,000 B/s。各値・最悪値・実 C・drop/再送・SHA も保存。
- ディスク書込みや memcpy 単体の値は別記。NP21/W・GEM は内容・復帰を確認。非転送時と通常転送中の入力/表示も従前の p95≤50ms、最大≤100ms で測る。
- 実機性能を通常 CI へ追加しない。変更した検査だけ --mutate、各機種 all と層4検査。weekly は PM の既存枠。今回は設計のみでビルド・実測なし。

#### 基点の登録別目印

|検査・登録行|sources の主要入力（全件は当該行）|消す|残す|置き換える|
|---|---|---|---|---|
|lgy_irq|sys/net/link.h、sys/net/nic.h、sys/net/rx_work.c、sys/kern/kstring_c.c、tools/ops/kernel_includes.py|empty_rxq、empty_pages、merged_pages|lgy_irq_strict_demux、ne2k_expired_backlog、restore_eight_rx_slots、count_boundary_page、ignore_ovw_during_drain、restore_nic_tick、poll_curr_on_leave、early_ovw_ack、busy_tx_poll、poll_after_refusal|—|
|e82557_irq|sys/net/nic.h、sys/include/e82557_dma_layout.h、sys/dev/pci/pci_decode.c、sys/kern/kstring_c.c、tools/prototypes/lan_imports.def|reserve_twice、stale_rfd|e82557_irq_strict_demux、ru_without_take、rfd_without_take、linear_va、linear_pa、link_stays_in_part、reverse_full_el、reverse_nonfull_el、wrong_restart_19、wrong_restart_0、second_alloc_loses_first、release_omits_second、quarantine_omits_first、quarantine_omits_second、rollback_omits_second、unbounded_fg_scan、full_ring_loses_request、restart_eats_rnr、restart_loses_request、drop_loses_request、two_ack_passes、tick_proxy_ack、skip_empty_restart、no_irq_schedule|—|
|nic_dispatch|sys/dev/net/gem/gem_tx.c、sys/include/e82557_dma_layout.h、sys/kern/machcfg.c、sys/kern/io_work.h、sys/dev/net/ne2000/ne2000.h|offline_slots、fifo_empty、legacy_slots、forget_used_at_retry、restore_irq_rx_rescue|four_gem_slots、wrong_fg_tail、wrong_irq_tail、lost_fifo_retained、lost_scan_retained、released_scan_retained、released_fifo_retained、irq_keeps_scan、small_tx_batch、gem_reuses_lgy_slot、lost_rx_state|repeat_idle_scan（共通出口の bound->poll を落とす）、shared_first_strict|
|perf_select|sys/include/e82557_dma_layout.h、sys/net/nic.c、sys/net/nic.h、sys/dev/net/gem/gem.h、sys/kern/io_work.h|—|batch_fixed、demux_fixed、open_fixed、request_fixed、wdata_fixed、pio_standard、retain_caps、early_freeze、pc_missing、pm_query_missing、pm_missing、pc_dma、gem_dma|local_fixed、idle_fixed|
|lan_bulk_bench|userland/diag/lanbench.c、userland/diag/lanbench_core.h、lib/crc32_core.inc、userland/shell/lanbench_session.h、tests/support/fixtures/lan_bulk_bench|—|unsent_period、early_stop、rank、missing、crc_seed|stim_missing|
|lan_bulk_probe|sys/kern/kdebug/bulk_probe.c、sys/include/kdebug_measure.h、sdk/include/os32/os32_kapi_shared.h、tests/support/fixtures/lan_bulk_bench/probe.inc|—|nested_irq_time、read_size|—|
|lan_bulk_wire|sys/net/bulk_wire.h、sys/include/endian_le.h、tests/support/fixtures/lan_bulk_host.c、tests/support/fixtures/lan_bulk_vectors.txt、tests/support/fixtures/input_policy/entry.S|—|bitmap_reverse、short_prefix、short_body、base_u16、grant_u16|—|
|lan_bulk_rx|sys/net/bulk_rx.c、sys/net/bulk_rx.h、sys/net/bulk_wire.h、tests/support/fixtures/lan_bulk_vectors.txt、tests/system/lan_bulk_wire.py|—|advance_bitmap、late_pair、late_timer|—|
|lan_bulk_host_ledger|tools/host_bulk.py、tests/support/fixtures/lan_bulk_vectors.txt|—|close_error、short_write、retry_received、failure_written、probe_missing、opened_rejected|—|
|lan_bulk_tx|sys/net/bulk_tx.c、sys/net/bulk_tx.h、sys/net/bulk_wire.h、tests/support/fixtures/lan_bulk_tx_host.c、tests/support/fixtures/lan_bulk_vectors.txt|—|burst_stop、grant_add、ack_origin、early_timeout、normal_abort、lost_failure、short_grant、peer_failure_no_close、closed_overwrites_status|—|
|lan_bulk_fs_meta|tools/host_fs_meta.py、tools/host_bulk.py、tools/serialfs_host.py、tools/host_tree_manifest.py、tests/support/fixtures/lan_bulk_vectors.txt|—|page_limit、meta_replay、generation|—|
|lan_link_contract|sys/net/link.h、sys/kern/io_work.h、tests/support/fixtures/lan_link_contract.c|short_clock、rescue_arg、rescue_tick_arg|tick_arg|slice_type（共通 progress_fg の provider slice 引数型を変える）|
|lan_bulk_capacity|sys/net/nic.h、tests/support/fixtures/lan_bulk_capacity_host.c|ignore_rxq、page_round、control_slot、reservation、window_cap|—|—|
|lan_bulk_queue|sys/net/nic_rx.c、sys/net/nic.h、tests/support/fixtures/sfs_stale_peer/io.h、tools/ops/kernel_includes.py、tests/support/fixtures/lan_bulk_queue_host.c|lose_order、accept_sfs_match、lose_free_slot、skip_reset_order|sfs_count|—|
|lan_link_rescue|sys/net/nic.h、sys/net/link.c、sys/net/link.h、tools/ops/kernel_includes.py、tests/support/fixtures/lan_link_rescue_host.c|lose_fg_position、skip_rescue_dispatch、rescue_sets_clock、skip_progress_clock、stamp_empty_budget、skip_fg_clock、late_rescue、ignore_owner、skip_data、second_control、skip_fg_retry_timer|—|lan_nic_fg の共通巡で timer_one を飛ばし、期限到来時の再送欠落を検出|
|lan_nic_fg|sys/net/link.h、sys/dev/net/gem/gem_tx.c、sys/include/e82557_dma_layout.h、sys/kern/io_work.h、sys/dev/net/ne2000/ne2000.h|local_offline_slots、local_fifo_empty、local_legacy_slots、local_empty_rxq、local_empty_pages、local_merged_pages、local_forget_used_at_retry、poll_before_retry、stamp_failed_take、ignore_rescue_due|local_ne2k_expired_backlog、local_four_gem_slots、local_wrong_fg_tail、local_wrong_irq_tail、local_lost_fifo_retained、local_lost_scan_retained、local_released_scan_retained、local_released_fifo_retained、local_irq_keeps_scan、local_small_tx_batch、ne2k_repeats_shared_unit、unwired_lgy_fg|local_shared_first_strict、poll_each_offline_pass、shared_fg_loses_request、lose_new_due、strict_legacy_take、lose_fg_more|
|lan_bulk_host_io|tools/host_bulk_io.py、tools/host_bulk.py、tools/serialfs_host.py、tools/host_tree_manifest.py|—|cw_no_virtual、cw_no_trunc、cw_no_need_write、cw_short_write、cw_partial_error、cw_skip_close、cw_read_range、cw_new_offset、cw_short_read|—|
|tests/sound/midi_link.py|fixtures/midi/link.c の step|net_rx_take_match の stub|MIDI 通知順と再送|link_tick 駆動を新しい前景巡と FIFO stub に変更し同じ通知を検査|

### 6　正本の差し替え

|文書|編集位置と残す記述|
|---|---|
|LAN_BULK_DESIGN.md|§2 の wire と C/Cw/K、§3 の bitmap と保存後 grant を残す。§3 の予約・公平性と §5/6 の Tier・段別計算を本案 §2 に置換|
|同 §7–9・追記|実測入口、依存表、受入表を本案 §4/5 に統合。古い E0b/c 救済・E-cap の実装修正手順を削り、旧見出しには「2026-12-20 取り下げ」と新節参照だけを残す。H2 の DMA 根拠は保存|
|LAN_OPERATOR_DESIGN.md の前景進行・READY 節|救済・排他・待ちの旧契約を削り、通常 tick の装置 poll と前景要求、前景所有の固定順、所有解除後の待ちに差替え。無 syscall 計算中の失効・前景復帰と操作側の2秒再 READY を両機種共通とし、結果不明 write の扱いを明記|
|ARCH_COMPAT_CONTRACT.md の AC-NET-1|AC-NET-1 の旧 page credit/MARGIN と frame admission を保持し、bulk の段別予約式を OPEN 固定 C に差し替える。両機種の前景停止・復帰を同じ契約にする|
|ARCH_COMPAT_CONTRACT.md の AC-NET-2・3|AC-NET-2 は link の受信・再送を前景巡に移す。AC-NET-3 は USER 復帰時の DEC による link_tick を削り、通常 tick は装置要求、link は前景再開時に進行とする。|
|LAN_OPERATOR_DESIGN.md の AC-NET-2・USER 復帰|両箇所の tick による link 進行・裏の救済を、通常 tick の装置要求と前景での期限評価・再送に更新。|
|link_wire|op 12–20 の方向、OPEN/OPENED の受信枠が寿命中固定であること、grant の絶対右端、PROBE の2形式を同じ表へ。lanstim は測定像の運用文書へ|

### 7　未決

ユーザー判断は0件。PM には M0 前の採取後に削除段から取り込むことを推奨する。コピー回数の確認と Ra266 受入は測定像と製品経路の結線後に行う。

### 確定 (2026-12-20、Opus の r3 の再確認、PM が反映。往復はここで終わり)

- Opus r3-1 (P1、§2 の J): 転送の link_h は取得の時に req_acked=1・req_due=w_due=wlen=0 とし、新しい状態 LINK_H_BULK を置く。link_timer_step の要求・本文の再送と probe、link_tx_normal は LINK_H_BULK を飛ばす。OPEN・CLOSE・PROBE の再送は B1/B2 の RTO が持つ。link_deadline_step の無進捗の期限と RELEASE の経路だけは共用する。(理由: そのままでは link_timer_step (link.c の req_due) が旧 REQUEST を req_copy ごと送り、STATUS の probe が上限で link_resync して全セッションが落ちる。)
- Opus r3-2 (P2、§2 の F): F (tools/host_bulk.py) は bulk の rid の RELEASE を受けて台帳の転送を閉じ、RELACK を返す。未知の rid にも RELACK を返す。(期限が切れると link_deadline_step が rel_pending を立てて bulk の rid で RELEASE を送るが、host_bulk.py に release の扱いが無いため。)
- 指摘 2〜9 は r3 で直ったことを Opus が確認した。

### 段 1a の実装で見つかった欠けの補い (2026-12-20、PM 起草、sol 第 1 回を反映)

欠け (astra の段 1a の報告、基点 b6f1c6e1c の host の模型で再現、resume_ack.c・resume_ack.log):
- 未 ACK の要求を持ったまま、前景が止まった状態で無進捗の期限 (100 jiffy) を過ぎる。
- その間に、同じ世代・同じ要求番号の正規の ACK が届いている。
- 前景が再開し、link_dispatch_fg の巡回の位置 fg_next が FG_RX にあると、ACK が先に処理されて req_acked と progress_tick が更新される。期限の判定は未到来に戻り、STALE・HOSTDOWN を通らない。
- fg_next が期限の位置にあれば、逆に先に失効する (sol: link.c の link_dispatch_fg の巡回)。
- 確定設計 §3 の「transport は前景再開時に無進捗期限を評価」の順が、書かれていなかった。

PM 決定 (補い):
1. どちらの結果も正しい。
   - 届いている ACK を処理して要求が続くのも、先に失効して HOSTDOWN になり再 READY で張り直すのも正しい。
   - どちらでも固まらず、ユーザー決定「長い計算の間に切れて戻るのを正とする」の範囲に入る。
   - 段 1a では、前景の巡回の順に新しい規則・印を足さない (fg_next の今の巡回のまま)。
2. 段 3 の後の規則。
   - 段 3 (固定の順) で link の一巡は「FIFO 受信 → 期限と再送 → 通知・制御 → 通常送出」(確定設計 §3) になり、届いている物が先に処理される。
   - 「再開の後、届いている ACK を処理して要求が続き、HOSTDOWN にならない」の試験は段 3 で足す。
   - 段 1a の試験は、この二つのどちらかに順を固定しない。
3. 進捗の条件は今のコードのまま。
   - 古い世代・別の peer・別の rid の ACK と、req_acked・wseq の条件を満たさない重複の ACK は、進捗にならない (link.c・link_host_api.inc の今の ACK の受理の条件、sol が確認)。
   - 段 1a はこの条件を変えない。重複の業務の RESPONSE が progress を進める今の振る舞い (link_rx.inc) も変えない。届いた物は host が動いている証拠なので、縮めの範囲で直す物ではない。
4. host が止まった・切った時の経路 (sol の訂正)。
   - host は自分から HELLO を出さない (tools/host_agent.py)。
   - 経路は「guest の無進捗の期限切れ → STALE・同世代は HOSTDOWN → RELEASE の再送 → 上限で link_resync → guest の HELLO → 旧 FD は STALE」(確定設計 §3 の transport の行のとおり)。
5. 受入 (§5) の読み替え。
   - 「前景の再開で同世代 HOSTDOWN」の試験は、前景が止まっている間に host から何も届かない場合で取る。
   - あわせて、届いているのが「古い世代の ACK だけ」「別の rid の ACK だけ」「同じ要求の重複の ACK だけ」の 3 つの場合も、HOSTDOWN になることを host の模型で 1 行ずつ確かめる。どれも host の再起動・遅れ・再送で実際に起きる。

確定 (2026-12-20、Opus のレビュー、PM が反映):
- Opus P2-1 (5 項に足す): 実像の受入の 2 本目 (未完了の handle を持ったまま、1 秒を超えて計算する) では host が動いているので、計算の間に ACK・RESPONSE・DATA が FIFO に溜まる。このため、同じ順の揺れが実像でも起きる。この走行は「続く」と「HOSTDOWN (または STALE) の後に再 READY」のどちらも合格とし、固まらないことと新しい read の内容で判定する。HOSTDOWN を確かめたい走行は、計算の前に host_agent を止めて取る。
- Opus P3-1 (1 項に足す): 再開の結果には 3 つ目もある。止まる前に retries==LINK_TRIES で、再開の時に fg_next が FG_TIMER にあると、link_resync → link_drop_all で STALE になる。その後 HELLO で戻るので、これも正しい結果とする。host の模型の HOSTDOWN の試験は retries<LINK_TRIES を前提に置く。
- Opus P3-2 (5 項の 3 つの場合): fg_next=FG_RX (link_init の初期値) を前提にして、ACK を期限の判定より先に処理させる。重複の ACK の場合は、前もって req_acked=1・wlen=0 にしておく。こうしないと、進捗の条件が崩れていても試験が通ってしまう。
- 補いはこれで確定する (sol 1 回・Opus 1 回)。実装の取り込みで LAN_BULK_DESIGN.md の縮めの節の末尾に「段 1a の実装で見つかった欠けの補い」として写す。

### 段 1a の取り込みで見つかった欠けの補い 2: link の残件がある間は眠らない (2026-12-21)

確定の経緯: 段 1a の実装の後、CI の像の中で PowerMac の link-sh の構成が 7455 でだけ落ちた (ppc_link_session の READY 欠落、ppc_usb_lan の RELEASE の遅れ。基点 b6f1c6e1c と 7450 は通る)。ユーザー指示 (2026-12-20「fable だけで調査解決」) で Fable が計測して原因を固めた。ユーザー決定 (2026-12-21「手本の実装にその手当があるならそれは採用で。」) により、手本にある形 (b) を採った。レビューの道はユーザーが「Fable だけ」を選んだ (sol・Opus の往復なし、PM が写す)。

1. 原因 (計測で確認)。
   - 7455 は NAP から戻った直後の一巡で、NET_RX の slice (120us) が始めから時間切れになる (io_dispatch の入口から net_rx_idle まで 7450 は 4〜37us、7455 は 150us〜2.5ms)。
   - link_dispatch_fg (sys/net/link.c) は全部の仕事に take が要るので、何も進めずに IO_MORE を返す。
   - idle_wait_step (sys/kern/idle_work.c) は残件を見ずに NAP するので、次の一巡もまた復帰の直後になり、HELLO の再送と RELEASE の送信が進まない。段 1a の前は IRQ0 の救済がこれを隠していた。NIC の送信拒否ではない。
2. 規則 (2026-12-21 に PR #17 の本線のレビューを受けて書き直し): 前景の待ちは、**すぐ進められる** link の残件がある間は休まずにもう一巡する。残件が無いか、残りが**送信完了待ち**だけなら今までどおり休む。
   - すぐ進められる残件: 直前の前景の一巡で link_dispatch_fg が IO_MORE を返した (予算切れで take できなかった場合を含む)。予算切れの再巡はこれで保つ。
   - 送信完了待ち: 一巡の中で NIC が送信を断り (GEM の ring 満杯、82557 の TX_ISSUED、NE2K の TXQ 満杯)、残りがその送信だけの時。link_dispatch_fg は IO_WAIT を返す (link.h の契約「入口から処理できる作業がなければ IO_WAIT」のとおり)。再び試すのは装置の要求か次の tick の前景 (net_jiffy が link_due と io_request を立てる)。空回りしない。
   - 当てる待ち: idle_wait_step (sys/kern/idle_work.c) と、ring3 の待ちの `_halt` の 3 か所 (sys/kern/exec/exec_schedule.inc)。どちらも `!net_rx_recent(5ms) && !net_link_backlog()` の時だけ休む (機種の間で揃える、POLICY_DEV §10、本線 PM 決定)。
   - §2 の J の待ち (`result != IO_MORE` の時だけ待つ) と同じ規則を共通の待ちに当てたもの。
   - 口: `int net_link_backlog(void)` (sys/net/nic.c・nic.h)。既存の link_more を返す (bound の時だけ)。
   - 一巡の中の段の順・slice・take の規則は変えない (段 3 は前に出さない)。IRQ0 には何も戻さない。
3. 手本 (残件がある間は眠らない):
   - OpenBSD sys/kern/kern_sched.c `sched_idle` 142-209 (190-206)、版 b907757ada4d。macppc/locore.S `cpu_idle_enter`・`cpu_idle_cycle` 139-194。
   - NetBSD sys/kern/kern_idle.c `idle_loop` 82-91、版 36eddebcc36c。
   - FreeBSD powerpc/cpu.c `cpu_idle` 725-753、版 6eae951cd51b。
   - 送信完了待ちは空回りせずに待つ: FreeBSD sys/dev/gem/if_gem.c `gem_start_locked` 1314-1369 (1322 で OACTIVE なら戻る、1340 で ring が埋まれば IFF_DRV_OACTIVE を立てる)、`gem_tint` 1372-1483 (1469-1472 で枠が空いたら OACTIVE を下ろして送信を再開)。OpenBSD sys/dev/ic/gem.c `gem_start` 1710- (1737 ifq_set_oactive)、`gem_tint` 1646-1681 (1679-1680 ifq_restart)。
   - 手本にある別の手当て (a)「受信の枠が取れなくても送信・期限を進める」(FreeBSD if_fxp.c `fxp_intr_body` 1838-1915、gem_intr の NetBSD 2159-2194・OpenBSD 1123-1149・FreeBSD 1686-1735) は、段 3 の規則を前に出す形になるので採らない。(b) だけで 3 検査が通った。
4. 試験と変異 (検査 lan_nic_fg): tests/support/fixtures/lan_idle_backlog.c (実物の idle_work.c で、残件あり → 眠らない・無し → 眠る・直近受信 → 眠らない)、nic_dispatch の観測 63〜65 (IO_MORE・時間切れの後は 1、IO_DONE の後は 0)。変異 sleep_with_backlog・backlog_hidden。送信完了待ちの区別は lan_link_fg_host.c の「TX を一度断る模型」(断られた後は IO_WAIT、予算なしの一巡は IO_MORE)、変異 tx_wait_spins。
5. 同じ取り込みの別の直し: PowerMac の起動の 2 秒の待ちと診断像の輪に idle_work_run を足す (前景を一度も呼ばない輪があり b04_boot_lifetime が期限切れ)。b04 の計器は媒体待ちの 2 周目で観測が消える誤りを直す。
6. 残し: NAP の復帰直後に時計が進む仕組みは QEMU の内側 (GPL のため読まない) で、実機 7455 は未確認。

### 段 1a の取り込みで見つかった欠けの補い 3: close の中で送る (2026-12-21)

確定の経緯: 補い 2 の後、触った検査 47 件を並べた回で ppc_usb_lan が 7455 で 1 回落ちた (RELEASE が 228 tick、幅 80〜200)。Fable が負荷を掛けて再現し、原因を固めた。レビューの道は補い 2 と同じ (Fable だけ、PM が写す)。PM 決定: 既存の注記「close は送信せず」を改める (構造の変更ではない)。

1. 原因: 内訳は WDATA → 期限・close 100 tick、close → RELEASE の送信 128 tick。close の後、前景は RAM の root の読み出し (sys/kern/dev/install_management.c の transfer と memcpy) に入り、協調点に戻らない (同じ区間が 7450 で 0.19 秒、7455 で 1.26 秒)。RELEASE は次の link_host_open の TX の試しで初めて出ていた。段 1a の前は IRQ0 の救済が出していた。
2. 規則: link_host_close (sys/net/link_host_api.inc) は、open・write と同じく link_tx_kick() を呼び、ACK → RELEASE をその場で試す。NIC が断った時は今までどおり専用のスロットに残り、次の前景の巡回で送る。前景だけで、段の順は変えず、IRQ には戻さない。
3. 手本: FreeBSD sys/netinet/tcp_usrreq.c `tcp_disconnect()` 2586-2614 (2609-2612 で tcp_usrclosed の後に close の呼び手の中で tcp_output_nodrop)、版 6eae951cd51b。
4. 試験と変異: lan_link_fg_host.c に「close の直後、前景の一巡なしで RELEASE が出る」、変異 close_without_tx (検査 lan_nic_fg)。TX を一度断る模型で、ACK → RELEASE の順・断られた後の持越し・RELACK までの枠の再利用禁止を確かめる (変異 close_ack_lost・refused_release_dropped・release_slot_reused)。
5. 残る性質: 協調点に戻らない長い前景の間、link のほかの仕事 (期限・再送・受信) は進まない。ユーザー決定「長い計算の間に切れて戻るのを正とする」の範囲。link_host_owner_exit には kick を足さない (今回の経路ではない)。
