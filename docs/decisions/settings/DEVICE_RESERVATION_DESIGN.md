# 任意デバイス予約 broker — 確定設計

> 状態: 確定 (2026-12-16、U71・U72 の直し)

進捗は作業票で管理する。§7 の先行整理と gfx-lib2 R1 後の結線を分ける。

## 1. 目的と範囲

起動時に装置が占める物理番地を RAM の割当から外し、表示に使う装置だけに描画面を用意する。装置の占有、仮想アドレスへの写像、アプリへの面の貸出は寿命が違う。表示を切り替えても占有は続く。

前景は一本で協調切替。起動後は PCI の配置を変えず、装置の差替えもない。確保不足、アプリの引数、終了、mode 切替を扱う。並行実行、攻撃、番号の一周、装置故障への対処は対象外。U6/X4、既存の T1 台帳と T2 SURFACE を使う。9801 互換の拡張、新規 DMA、exec 再配置、公開 SDK/KAPI の変更は含めない。

## 2. 部品の境界

|担当|保持する情報と仕事|
|---|---|
|機種の display provider と装置側|起動時の識別、窓の由来と幅、候補と予約の対応、写像、表示開始と停止|
|共通 broker|予約済み集合の handle、rid から owner への照会、現在の表示利用権。部品の関数ポインタを永久保持しない|
|pgalloc|DEVICE owner、資源、区間、L1/L2 と会計。集合の検証と反映を一括して行う|
|gfx HAL|表示候補の選択、AppSlot の使用権、面の公開、lease、終了と復帰|
|PCI|列挙と BAR の復号。装置固有の幅は提供者が決める|

内部契約は `sys/include/device_reservation.h` と `sys/kern/mm/pgalloc.h`。A1 の定数と A3 の原型を使う。以下は C1 で追加する内部案。

```c
typedef u32 devres_handle; /* slot + 1、0 は無効 */
struct devres_view {
    u32 owner, count, acquired;
    u32 rid[DEVRES_MAX_DEVICE_RES];
};
int devres_boot_commit(u32 group, const struct ledger_resource *records,
                       u32 n, devres_handle *out);
int devres_view(devres_handle h, struct devres_view *out);
int devres_owner_for_resource(u32 rid, u32 *out);
int devres_acquire(devres_handle h);
int devres_release(devres_handle h);
```

handle は起動中に解放も再利用もしない。acquired はその予約の表示利用権の有無だけを示す。provider は probe 前に候補と handle を対応付け、候補ごとの対象窓・必要 map と開始状況から READY/ACTIVE を判定する。同じ固定群の PEGC と Xe10 の間でも状態を引き継がない。HAL は稼働中の backend を区別する。owner 照会は公開済みの対応から引き、未登録なら E_STATE で出力を保つ。部品からは既存の `geforce_resource_lookup` を優先し、不足する import だけを追加する。

## 3. 登録と予約

### 3.1 起動時の根拠

USB 等の先行予約を尊重する。PCI の RAW は診断用に別 slot に残す。希望値にかかわらず対応装置を識別し、根拠のある MMIO decode 全体を予約する。ROM と I/O BAR は含めない。物理 byte の終端は u64 で求め、外向きにページ丸めした半開 PFN 区間とする。4 GiB ちょうどの終端は 0x100000。

|候補|起動時の扱い|
|---|---|
|PEGC・Xe10|既存の成立条件で PEGC 512 KiB と別名 512 KiB、Xe10 bank 32 KiB と linear 4 MiB を固定群にまとめる。bank は PEGC 内、linear は先頭 2 MiB を使用。Xe10 の根拠は glue 定数|
|PCI Cirrus 等|型式と幅の根拠がある窓だけを採用。生の BAR から長さを推測しない|
|GF|既存の起動時識別と資料値を使用。BAR0/1/2 は 16/256/16 MiB。描画に使う長さと区別する|
|Trident|下記の BARLEN 上限を採用。正確な sizing 値とは扱わない|

群の選択は提供者の責任。固定窓と同一と特定できる別名は固定群（DEVRES_GROUP_FIXED、既存 LEDGER_OWNER_GFX=7）に含め、独立の PCI 装置は完全な BDF から DEVRES_GROUP_PCI を作る。番地の一致だけで合流させない。既知の別名は初回集合に含め、6 件超を分割して共有しない。未知の重なりは衝突とする。台帳は群と既存 owner を照合する。群の任意指定を禁じる追加検査は置かない。表示開始時には ID・revision・BAR を読み直さず、隣接窓も再走査しない。

Trident は BARLEN_DESIGN の 1023:9660 rev d3、endpoint、BAR0〜2 の属性 0、BIOS の非重複配置を前提に、起動時の配置で上限を絞る。計算元は GF の `gfinit_resources/bounds.inc`。製品と kdebug で共有し、全ビット 1 の書込みを加えない。

|BAR|基準上限|現行の必要範囲|
|---|---|---|
|0|4 MiB|MEM_TRIDENT_LFB_VA に 4 MiB|
|1|64 KiB|MEM_TRIDENT_REGS_VA に 64 KiB|
|2|8 MiB|予約のみ|

固定 VA 条件や必要長を満たせない候補は表示に使わない。予約可能な範囲、実際の map、公開する decode_bytes と mapped_bytes を同時に更新する。幅の根拠は資源自身の width_basis に置く。

### 3.2 反映点

|入口|width_basis の条件|
|---|---|
|旧 ledger_resource_add|1〜5。4/5 は診断専用。6 は拒否|
|旧 ledger_reserve_set|1〜3 のみ。登録済みの 6 も拒否。旧両入口の 1/0 契約を維持|
|ledger_device_commit|1〜3 と、§3.1 の配置・上限を検証した PCI Trident 1023:9660 rev d3 の BAR0〜2、属性 0 の MMIO に限る LEDGER_WB_BARLEN_UPPER（6）。他は E_UNVERIFIED|
|静的 map・動的 map/unmap|1〜3 と新 commit 済みの上記 6。既存の owner・DEVICE・UC・rid bit・区間と当該 decode 内の条件を維持|

1. broker は群に対応する既存 slot または空き slot を確保しておく。入力配列を直接 `ledger_device_commit(group, records, n, owner_out, rids_out)` に渡す。
2. A3 は未公開の pending で範囲・幅・群を検証する。入力 map は空。空き選定・区間併合の前に、初回から同じ PCI BDF/BAR または同一固定窓の重複を E_STATE とする。固定窓は decode と由来（bus・BDF・ID・revision・bar・raw）で識別する。
3. 由来印で旧 add と新 commit を区別し、既存 DEVICE の mask から資源と owner を照合する。旧予約（GF・USB 等）または別群に同じ完全な BDF があれば別 BAR・別範囲でも E_STATE。新 commit の同一群は由来・decode・幅・初回値（pending の boot_gen は 1）を順不同に一対一で全件照合する。後付け map を除き完全一致なら満杯でも既存 handle・owner と入力順の rid を返す。部分一致・追加・変更は E_STATE。
4. 新規なら A3 が固定区間、既存 DEVICE、使用中 RAM と L2 を照合し、同種の接触・重複区間を正規化する。rid の範囲を確認して unsigned の bit を OR する。全件成立後に owner、資源、区間、eligible、会計を反映する。
5. broker は成功後に失敗し得る操作を挟まず対応を公開し、最後に出力する。予約失敗時は台帳、bitmap、会計、handle、出力を保つ。候補だけを外し、RAM のオンライン化は戻さない。

## 4. 寿命と終了

|対象|保持と返却|
|---|---|
|DEVICE の窓|boot 全体。部分写像、表示終了、MODULE 回収後も予約を保つ|
|RAM CLIENT|既存の BOOT からの移譲に従う。公開停止、lease 終了、surface_release の順で返却可能な RAM だけを回収する|
|MODULE|callback を外し、実行終了後に既存 reclaim を通す|
|表示利用権|空きなら取得、同じ handle はそのまま成功、別の利用中 handle は E_BUSY。新規の貸出を止め、既存 lease を閉じて装置を停止してから返す|

正常な CUI 復帰で利用権を返し、次回取得できるようにする。CUI 描画アプリは正常終了・abort・longjmp の共通出口でも本人分を閉じる。既に返した分や親の利用権には触れない。HWDEV の `hwdev_claim` は DISPLAY・未分類を拒否する既存の扱いを保つ。GF の BM 制約も維持する。

## 5. 起動と表示

RAM 地図確定後、PCI 収集、§3 の予約、必要な PT と写像、選択した候補の BB と面の記述、arena freeze、exec_init の順に進む。exec arena のうち FIXED、STAGING、BB、使用中の割当を尊重する。BB は既存の上端から確保し、公開前に確保が続けられなければ未公開 RAM を返す。

PC-98 の写像は原則 supervisor RW/UC。対象 PTE の属性を先に調べ、RAM identity alias は既存の cache/TLB 同期を通す。成功範囲だけを ledger_resource_set_map に記録する。後続の確保に失敗しても既存 PTE と完了済み写像を保ち、面は公開しない。GF の BAR2 と VRAM の動的領域は既存の PT 準備と非 present 運用に従う。

GF の WC は BAR1 の先頭から GEFORCE_WC_BYTES に限定する。当該 rid の bit、実 owner、BDF、raw、decode の被覆、永久 UC、map 長、面、arch の条件を使う。併合区間の余りを長さに数えず、隣接だけなら別 bit を許し、WC に他の decode が重なる場合は使わない。

PowerMac では GUI=0 でも起動中に pm_console_text_start → gfx_boot_reserve → gfx_init → open_target で CUI を開始する。provider が OF の既設 FB（PA・VA・stride・offset）と palette を管理し、復帰時は display_provider_console_return → gfx_init でコンソールを再接続する。CUI の維持はアプリの利用権を占めない。アプリの取得・終了・返却は両機種で共通の broker と HAL が扱う。

GUI=0 ではアプリ用の probe・同期変更・enable を表示要求まで遅らせる。GUI=1 と CUI からの GUI 開始は既存の master、live AS なし、exec 不在の境界を使う。CUI 単独の描画要求は直接 init を残す（2026-11-04 ID1）。

- 表示要求では候補と利用者を決め、利用権の取得後に必要な写像が揃った候補を probe・enable する。使用可能な面を公開してから GUI の AS を作る。AS の map 確保失敗は既存の launch abort へ渡す。
- 予約済み、写像済み、準備済み、表示中を区別する。T2 の unready と面の世代で準備中の query・lease を防ぐ。通常 USER に貸すのは CLIENT。明示的な表示権限は現行どおり扱う。
- 再 init では handle、rid、BB を再利用し、貸出中の共有 PT 属性を上書きしない。mode や装置を切り替えるときは旧表示を閉じてから新表示を開く。能力照会は ACTIVE adapter に限る。

## 6. 内部結果と大きさ

|結果|意味|
|---|---|
|OK 0、E_INVAL -1|成功、引数・範囲の誤り|
|E_UNVERIFIED -3|幅の根拠不足|
|E_CAPACITY -5、E_CONFLICT -6|表の空き不足、既存の占有との衝突|
|E_BUSY -7、E_STATE -8|他の表示が利用中、集合や状態の不一致|
|E_PREPARE -9|map・BB 等の準備資源不足|

既存番号を詰めない。公開 rc は変えない。下位で結果が決まる箇所から返す。

- owner 64、resource 32、region 64、spans 16、surfaces 16、動的 map 64。handle は 8 枠の案、集合は PCI type 0 に合わせ最大 6 資源。例として RAW 8、GF 3、固定 4、Trident 3 で 18 枠を使う。
- resource は 32 B、region は 20 B（res_mask は offset 12 の u32、span_set は 16）。②で両配列は各 512 B 増。台帳 4 表は 4608 B。AppSlot 等を含む 16 KiB 表明を維持する。PowerMac の ledger_resources は ppc_kapi_table を含む COMMON の後、__ledger_fixed_start までの BSS に置く（12-13 案 B）。
- handle 表は 64 B/枠として約 512 B の目安。x86 の追加 PT は新しく必要な 4 MiB 帯ごとに 4 KiB。PEGC または GF の CLIENT は 300 KiB、PC98 fallback は現行サイズ。
- §7 の像は旧案の text/rodata 増分を引き継いだ目安。超えても実装を続け、超過量と削る予定を票に残す。MAX_IMAGE_SIZE、FD・RAM の容量、guard は変更しない。

## 7. 段と取り込み

A1（内部定数）、②（A2〜A4、台帳・配置・部品契約）、③（B1/B2、PCI 照合）は main 済み。旧発注表を再実施しない。以下で MM は `sys/kern/mm/`、PC は `sys/platform/pc98/`、HAL は `sys/hal/gfx/`、GF は `sys/dev/video/geforce/` を表す。

### 既存部分の整理

|単位|対象と同時に更新するもの|着手条件|
|---|---|---|
|A1・A3・F1|MM pgalloc_resource.inc の ledger_device_commit の入口と出口を §3 に合わせる。sys/include/device_reservation.h と devres_contract から DEVRES_E_CTX（-2）だけを削り、同時に devres_ledger_commit の文脈拒否試験を外す。旧 reserve の診断、他の台帳利用者は維持|切り分け可能|
|③の整理|sys/dev/pci/pci_resource_match.c、sys/include/pci_contract.h の専用宣言、sys/conf/features/pc98-devices.mk、build/config.mk・sources/order.mk、tests/registry.toml の関連入力と専用検査、同名の tests/system の Python と tests/support/fixtures/kselftest の C を一括で外す。照合試験と同時に A1 と devres_contract から DEVRES_E_CHANGED（-4）だけを削る。共有 pci_decode は残す|切り分け可能|

この 2 単位は 2026-12-18 に main に入った。B3 の §3.1 の上限計算は、GF の製品と診断が既に同じ実装 (sys/dev/video/geforce/diag/gfinit_resources.c) を使うので変更しない。

### gfx-lib2 R1 後に具体化する段

**この表だけで B3 と C 以降を発注できない。** R1 後の main で呼出元と fixture を確定する。特に下表の「要設計」は通常操作で起こるため、結線前に各段の設計に戻す。依存は取り込み順の案。旧経路の置換は利用側と同じ候補で行う。

|段|対象と変更|依存・要設計|像 KiB 目安|
|---|---|---|---|
|B3|PC pci_resources.c、sys/dev/pci/ の共有計算、GF gfinit_resources/bounds.inc、sys/dev/video/trident/resources.c。§3.1 を実装|C1・C2 と結線。Trident の旧 add/reserve を新 commit に置換し、BAR2 を含む予約、BAR0/1 の固定 VA 写像、公開長を一括切替|1.5|
|C1|sys/kern/device_reservation.c（新案）と §2 の内部宣言。台帳と handle の結合、表示利用権|§3 の群と §2 の利用権を扱い、F2 の予約部分と一括|3|
|C2|PC gfx_surfaces.c の display_provider_boot_reserve、gfx_selector.c と HAL gfx_core_surface.inc。固定群、全候補収集、選択 BB|C1 後、B3・D1 と一括。全候補収集時に旧 GF 選択時予約と PC 固定 owner 7 予約を置換し、二重登録を避ける。要設計は PCI Cirrus の識別根拠、選択前と非選択登録中の probe を分ける位置、BB 不足時の fallback|1.5|
|C3|HAL device_activation.c（新案）、v2/backend_reg.c、gfx_core_shutdown.inc。開始と切替|C1。要設計は旧機停止後の引渡し、同じ固定群内の切替、98 テキスト復帰と標準 4 面取得の区別、固定群取得不可時の標準 4 面 fallback に利用権を通す方法|2|
|C4|HAL gfx_core.c の gfx_kapi_claim・enter_display・start_display、sys/kern/exec/exec_finish.inc。§4 の出口|C2・C3。要設計は初回失敗時の claim 取消と再入時の既存 grant 維持、子回収・held AS・shell_service_retire・親復元・WM 通知に対する本人解放位置|0.5|
|D1|GF geforce_platform.c の reserve と lookup。選択依存の識別を分離し rid と owner を保存|C1。C2・D3〜D5 と同時切替|0.75|
|D2|GF geforce_module.c、geforce_body.c、devinit.c、bus.c、backend_geforce.c。準備・公開・停止を §5 に合わせる|D1・C3。要設計はロードと初回 PCI Command・MMIO 操作の境界。③とは別に prepare・acquire・foundation_start の same_resources と raw I/O の gf_production_identity から開始に伴う再読を外す範囲を定める。通常 I/O・停止との共有箇所を分け、gf_production_mapped の既存 map 確認、PCI Command/BM と実際の decode 制御を残す|0.5|
|D3|GF gf_wc.c の eligible を §5 に合わせる|D1・G2|0.25|
|D4|GF native.c の reserved に実 owner を渡す|D1・G4|0.25|
|D5|PC kdebug/kselftest/gfx_ledger.inc の gfx_dev_covers で固定と PCI を区別|D1・F2|0.25|
|E1|PC kernel.c の platform_boot_services、video/backend_pegc.c の pegc_probe・pegc_prepare。起動と初回表示を分離|C・D 後。要設計は起動同期の保存位置、24 kHz 判定、直接描画後の復帰|0.5|
|PowerMac|sys/platform/powermac/console_text.c・display_provider.c を共通 broker に接続。旧 owner 7 予約を固定群に一括置換。RAM CLIENT と MMIO DISPLAY を維持|C1 は先行可。C3・C4 のうち共通 HAL が PowerMac のアプリに利用権を要求し始める変更と OF provider の接続を同じ候補に入れる。起動・復帰時の内部 gfx_init は §5 のコンソール規則に従う。§5 の開始・再接続と取得・返却の順序、palette 復元点、BB・面不足時の公開境界を要設計|未算定|
|F1・G3・G5|台帳・lease・USER 境界の既存 fixture に §8 を対応付ける|A3 の既存分を使い、利用側の変更と一括|0|
|F2・G1・G2・G4|候補、表示、GF の host 試験。旧版のファイル名は使わず §8 の登録先から割り当てる|各実装と一括。C1 の不足分は新規 host 試験案|0|
|P1|PM が docs/tasks/DEFERRED_TESTS.md に §8 の実機項目を未実施で登録|E1 統合時|0|

新規ソースの所有と構成を build/sources/ownership.mk 等に登録する。共有ビルド、imports、試験登録、文書入口は PM が統合する。部品 ABI に触れるときは生成元を変更し、build/kdebug.mk と対応する生成器から HWDEV 契約・kdebug imports 等を再生成する。kernel と GF・kdebug・HWDEV は同じ候補で再ビルドし、pair を付け直して一組で配布する。GF と kdebug は各 loader で ABI 不一致（MODULE_ABI_MISMATCH）と他欄一致で有効な pair だけが異なる場合（MODULE_PAIR_MISMATCH）を別々に登録前に判定する。HWDEV は通常・R1 それぞれで vmkernel.lz4 と kdebug.bin から生成した hwdev_pair.h を manifest と照合し、kernel pair・core image CRC と、manifest・core API・生成契約間の layout/contract CRC を一致させる。

## 8. 受入と試験

現行 ID は関連先を示す。追加する観測は対応する製品経路で行う。変異欄は主要な性質を確かめる例で、件数は条件にしない。

|対象|確認する結果と関連先|変異例|
|---|---|---|
|台帳・F1|devres_contract、devres_ledger_layout、devres_ledger_commit。4 GiB 端、rid 31 を含む併合、後続 span の衝突と表不足での未公開、§3.2 の初回重複・旧予約との同一 BDF 拒否と出力不変、満杯・map 後の順不同再要求、入口別の幅と登録済み 6 の写像範囲|既存の早期公開と mask 短縮|
|B3・C2・G1|gfx2_trident_draw、gfx2_video_order。起動時の上限と map・公開長、固定窓の重なり、内蔵と GF 共存、非選択の予約、選択 BB、RAW の分離|選択外の収集を抜く|
|C1・F2|台帳の owner と rid からの照会が一致。handle 不足で台帳を増やさず、再取得は同じ予約を参照。probe 前の対応、PEGC・Xe10 切替時の個別準備と固定群不足時の標準 4 面 fallback、部分 map と部品回収後も占有を維持|空き確認より前に commit|
|C3・C4・E1|gfx2_session_switch、gfx2_owner_release。起動準備から表示・面公開・AS の順、GUI 往復、mode 切替、直接描画と終了、abort、親復元、BB 不足時の非公開|正常復帰の利用権返却を抜く|
|D・G2・G4|gfx2_gf_route の正常復帰と GF 両構成。BAR1 の WC 範囲、native と kselftest の owner、初回描画前後の装置操作|固定 owner に戻す|
|G3・G5|gfx2_packed_lease、gfx2_reserved_status と T2。CLIENT のみ通常貸出、AS 作成と再 init で USER・cache 属性維持、能力照会は表示中の装置に対応|DISPLAY を通常 CLIENT として貸す|
|②・部品|両機種の 16 KiB 表明と sizeof、同一候補の GF・kdebug の ABI と pair の各判定、HWDEV 通常・R1 各組の §7 の照合。異版の実ロードは不要|—|
|両機種・PowerMac 段|GUI=0 の cold CUI → 直接描画 → CUI → os32gui → CUI → 再描画。各復帰時の表示と利用権返却、再取得を同じ入口と期待で確認。OF の FB・palette 復帰は gfx2_of_pixels・gfx2_of_session でも確認|—|
|実機 ID10|Ra266＋液晶で PEGC・Cirrus・GF を各選択し CUI cold boot と GUI 往復。カメラで同期・桁ずれ、シリアルで開始順を確認。繰延|—|

実装時は最終変更後の対象機種の make all、変更入力の通常登録検査、変更した検査の --mutate、src_owner・build_sources・include_layers・link_layers、共通変更時の ppc_common_compile を適用する。週次専用とゲスト・実機は PM が扱う。ここに実施結果は含まない。

シェル・GUI に機種分岐を加えず、コマンドの綴り・引数・既定値・キー・メニューを揃える。mode の選択結果と物理的な制約で使えない理由は provider から受け、同じ形式で示す。
