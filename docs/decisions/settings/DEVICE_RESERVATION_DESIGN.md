# 任意デバイス予約 broker — 確定設計

> 状態: **現行 (2026-12-18)** — B3 の残りと C 以降を R1 後の main に合わせて再設計 (astra 起草・sol レビュー 3 回・astra の r4・Opus のレビュー、DECISIONS U82)。管理表と失敗の返しは作らない (ユーザー 2026-12-18「両方要らないで話をすすめて」)

出所: 往復の版 (r1〜r4・レビュー・Opus の R1〜R8) は ~/os32-tmp/run/devres2-d/ (DESIGN.final.md)。対象 main は ba40da2db (94f5aaf9c との差は運用文書だけ)。進捗は票 DEVICE_RESERVATION が持つ。以下で PC は `sys/platform/pc98/`、PMac は `sys/platform/powermac/`、HAL は `sys/hal/gfx/`、GF は `sys/dev/video/geforce/`、TR は `sys/dev/video/trident/`、MM は `sys/kern/mm/`、EX は `sys/kern/exec/` を表す。

## 1. 目的と範囲

起動時に装置が占める物理番地を RAM の割当から外し、表示に使う装置だけに描画面を用意する。装置の占有、仮想アドレスへの写像、アプリへの面の貸出は寿命が違う。表示を切り替えても占有は続く。

前景は一本で協調切替。起動後は PCI の配置を変えず、装置の差替えもない。悪意の入力、番号の一周、装置故障は前提外。U6/X4、既存の T1 台帳と T2 SURFACE を使う。9801 互換の拡張、新規 DMA、exec 再配置、公開 SDK/KAPI の変更は含めない。

- 予約は台帳に直結し、台帳の持ち主番号 (owner) をそのまま使う。broker の handle 表は作らない。
- 表示利用権は HAL の 1 語に集約する。
- 標準 (PC-98 の 98 テキスト・標準 4 面) は成功を前提とする。選択・起動・GUI の失敗の返しを前倒しで作らない。初期化の後の失敗は、既存の出口 (登録失敗でのコンソール復帰) に利用権の返却を 1 行足すだけで扱う。

## 2. 部品の境界

|担当|保持する情報と仕事|
|---|---|
|機種の display provider と装置側|起動時の識別、窓の由来と幅、群ごとの commit、写像、表示開始と停止|
|HAL|表示利用権の 1 語、候補の選択、AppSlot の使用権、面の公開、lease、終了と復帰|
|pgalloc|DEVICE owner、資源、区間、L1/L2 と会計。集合の検証と反映を一括して行う|
|PCI|列挙と BAR の復号。装置固有の幅は提供者が決める|

内部契約は `sys/include/device_reservation.h` (群の番号 DEVRES_GROUP_FIXED・DEVRES_GROUP_PCI(bdf)) と `sys/kern/mm/pgalloc.h` の `ledger_device_commit`。利用権の口は `sys/include/gfx_hal.h` に内部宣言として置き、GF 常駐側も同じ口を使う。

```c
int devres_acquire(u32 key);   /* 空きなら設定、同値なら維持、ともに 0。別占有は OS32_ERR_BUSY */
void devres_release(u32 key);  /* 本人が空きに戻す */
u32 devres_current(void);
u32 display_provider_key(const GfxBackend *be); /* 準備できた候補の番号、対象外は 0 */
```

- 利用権は HAL の gfx_core.c の static u32 1 語。0 は空き、標準は LEDGER_MAX_OWNERS、固定群と OF は LEDGER_OWNER_GFX (7)、PCI は commit が返した owner。CLIENT の RAM owner とは独立。
- 他が持っている時の `devres_acquire` は `OS32_ERR_BUSY` (-17) を直に返す。DEVRES の -7 は使わず、変換も置かない。返却者の不一致は前提外。include_layers・link_layers が成り立たなければ実装を止めて報告する。

## 3. 登録と予約 (候補 ①)

### 3.1 起動時の根拠

USB 等の先行予約を尊重する。PCI の RAW は診断用に別 slot に残す (PC の pci_resources.c の `ledger_resource_import_pci`、独立)。起動予約は表示の希望値から独立させ、対応装置を識別して根拠のある MMIO decode 全体を予約する。ROM と I/O BAR は含めない。物理 byte の終端は u64 で求め、外向きにページ丸めした半開 PFN 区間とする。4 GiB ちょうどの終端は 0x100000。

|候補|起動時の扱い|
|---|---|
|PEGC・Xe10|既存の成立条件で PEGC 512 KiB と別名 512 KiB、Xe10 bank 32 KiB と linear 4 MiB を固定群にまとめる。bank は PEGC 内、linear は先頭 2 MiB を写像。Xe10 は C バスなので PCI の型式の証拠にしない|
|PCI Cirrus|この版の採用表は空。PC の gfx_selector.c の ID 5Bh は表示の probe 用で PCI の vendor/device・長さを証明しない。独立の PCI 装置は RAW だけで表示候補外。明示時も Xe10 が成立しなければ標準へ|
|GF|既存の起動時識別と資料値。BAR0/1/2 は 16/256/16 MiB を完全な BDF の群で commit。2 枚目は従来どおり対象外|
|Trident|下記の BARLEN 上限 (TR の resources.c)|

群の選択は提供者の責任。固定窓と同一と特定できる別名は固定群に含め、独立の PCI 装置は完全な BDF から DEVRES_GROUP_PCI を作る。番地の一致だけで合流させない。未知の重なりは衝突とする。表示開始時には ID・BAR を読み直さず、隣接窓も再走査しない。

Trident の前提は 1023:9660 rev d3、endpoint、3 本とも非零で属性の下位 4 bit が 0。revision は列挙に無いので該当 BDF の PCI_CFG_REVISION_ID を `pci_cfg_read8` で一度だけ読み、他はキャッシュの pci_dev から取る。GF の gfinit_resources の上限関数は呼ばない (拒否記録と PCI キャッシュの長さの検査で、目的が違う)。

- 新設 `static u32 tri_bound(u32 base, u32 cap, unsigned long long next)`。next は列挙した他の有効メモリ BAR (USB・自身の別 BAR を含む。64 bit BAR は上位語を消費し、4 GiB 以上・I/O・ROM・無効番地を除く) の開始のうち base より大きい最小値と 4 GiB の小さい方。
- 幅は `d = min(cap, base & (0U - base), next - base)` を 64 bit で求め、`1U << (31 - clz(d))` の式 1 本。d < 16 なら未検証。半減の分岐は置かない。自然整列した 2 冪幅で BIOS が重ねないなら実幅はこの値以下なので、同じ開始の別検査は置かない。

|BAR|基準上限|写像|
|---|---|---|
|0|4 MiB|MEM_TRIDENT_LFB_VA に 4 MiB|
|1|64 KiB|MEM_TRIDENT_REGS_VA に 64 KiB|
|2|8 MiB|予約のみ|

width_basis は LEDGER_WB_BARLEN_UPPER (6)、byte 幅を保持する。予約の局所配列だけ 3 件で、map・面・sid・解除のループは従来の 2 件のまま。固定 PA 条件と Command のメモリ許可は表示の条件へ移し、BAR0/1 が必要長未満でも成立した予約は残す。decode_bytes は算出した BAR0 幅、mapped_bytes と regs_bytes は成功した 4 MiB と 64 KiB で、両方揃って ready。

### 3.2 反映点

|入口|width_basis の条件|
|---|---|
|旧 ledger_resource_add|1〜5。4/5 は診断専用。6 は拒否 (USB と RAW の入口として存続)|
|旧 ledger_reserve_set|1〜3 のみ。登録済みの 6 も拒否。旧両入口の 1/0 契約を維持|
|ledger_device_commit|1〜3 と、§3.1 の条件を満たす Trident の BAR0〜2 の 6。他は E_UNVERIFIED|
|静的 map・動的 map/unmap|1〜3 と新 commit 済みの 6。既存の owner・DEVICE・UC・rid bit・区間と decode 内の条件を維持|

1. 提供者は群ごとに `ledger_device_commit(group, records, n, &owner, ids)` を直に呼ぶ。入力は map の両端 0、1〜6 件。出力は局所の u32 owner と n 語の rid で、0 の成功時だけ入力順に採用する。非零ならその群の後続だけを省き、他の群は続ける。
2. 台帳は未公開の pending で範囲・幅・群を検証する。初回から同じ PCI BDF/BAR または同一固定窓の重複は E_STATE。旧予約や別群に同じ完全な BDF があれば別 BAR でも E_STATE。
3. 同じ群の再要求は MM の pgalloc_resource.inc の existing_group が同じ owner を返す (由来・decode・幅・初回値の順不同の一対一照合。部分一致・追加・変更は E_STATE)。DEVICE は解放できない。固定群は OF も常に 7 なので番号を保存しない。
4. 新規なら固定区間・既存 DEVICE・使用中 RAM と L2 を照合し、全件成立後に owner、資源、区間、eligible、会計を反映する。失敗時は台帳・bitmap・会計・出力を保ち、その候補だけを外す。RAM のオンライン化は戻さない。

### 3.3 収集と選択 BB の順

PC の gfx_surfaces.c の `display_provider_boot_reserve` を次の順にする。USB 等 → 固定の収集と commit → `geforce_collect` → `trident_collect` → 固定 map → 希望機だけ `geforce_map` または `trident_map` → 標準・固定面 → GF の `geforce_boot_reserve` (面のみ) → arena freeze。新設 4 口は成功 0、非零ならその群の後続だけ省く。weak の不在も同じ。

- 固定: `gfx_identify_candidates(void)` で希望値を見ずに識別し、PEGC 本窓・別名、Xe10 bank・linear の元表 (gfx_res) から map 両端を 0 にした配列で DEVRES_GROUP_FIXED を一括 commit。成功時だけ resource_ids を入力順に保存する。commit 後に元表から identity RW/PCD で map (bank は予約だけ)。`paging_map_phys` は 0、`ledger_resource_set_map` は 1 が成功。失敗した候補の bit だけ落とし、予約と完了した map は維持する。
- GF: GF の geforce_platform.c の `reserve` の選択条件を map 側へ移し、BAR を配列にして完全な BDF で一括 commit。boot_resource_ids と owner を保持し、永久 UC と動的窓 PT・非 present 化まで完了した時だけ boot_resources_valid を立てる。GF の geforce_module.c の reserve 判定は準備済みかを見るだけ。
- Trident: TR の resources.c の `trident_boot_reserve` の先行 owner 確保、span、旧追加を撤去し、collect/map に分ける。commit 後に resources.owner と BAR0/1 の rid を保存する。`trident_resources_rollback` の表示解除と起動時の部分成功を分け、fail 経由で完了済み map を消さない。`configure` は選択時だけ。
- 写像は supervisor RW/UC、対象 PTE の属性を先に調べ、identity alias の cache/TLB 同期は既存の写像口に任せ、成功範囲だけ記帳する。再 init で PT を作り直さない。
- 標準 4 面と既存 planar pool を確保し、TVRAM は別扱い。強制指定は当該機、AUTO は Xe10 → PEGC → 標準。GF と Trident は AUTO に入れない。AUTO の Xe10 は VRAM だけなので PEGC の 300 KiB も probe 前に確保できるようにする。GF 明示時は GF の 300 KiB だけ足す。
- 任意候補の面: PEGC は DISPLAY → 上端 RAM の確保・ゼロ化 → CLIENT、Xe10 は CLIENT → DISPLAY。途中不足ならその試行の作成済み sid を全部 release し、片方だけを残さない (登録済みは `ledger_surface_release`、未登録 RAM は `pgalloc_free_n_owner`)。GF も DISPLAY 後の不足で同様。標準の起動時固定面は像と機械で結果が決まり、起動検査で確かめる (U72)。
- 起動時に持たない BB を要する後発の指定は標準へ。arena の凍結後に新しい固定 BB を割り込ませない。①単独でも selector の先頭で必要面・map の無い候補を除外する (TR は map と ready まで)。非選択 PCI は予約だけ保持する。

## 4. 表示利用権と終了 (候補 ②)

- 選択: 内部の `display_provider_select(int pref, int legacy, GfxBackend *only, int (*try_one)(GfxBackend *, int))`。採用 0、任意候補の辞退だけ次へ、BUSY はそのまま上位へ。候補ごとに HAL の try_one で取得 → (要る機種は prepare) → `gfx_probe_backend` → `gfx_select_mode`。辞退なら試行面だけ取消 → 返却 → 次候補。PC の標準は取得後に従来どおり select_mode で必ず採用、probe なし。親復元の only は保存先だけで、失敗は既存の IO。
- PC の gfx_selector.c の `display_provider_register_selected` は既知の記述だけ inactive で登録し、非選択機を probe しない。
- 公開の順: CLIENT bind → init → gfx2_register_selected → 世代更新 → binding → 公開 (HAL の gfx_core_init.inc の `gfx_init_mode`)。GF の init の直後は backend の `active && !failed` を読む。`geforce_query(NULL)` は常に OS32_ERR_INVAL なので使わず、読む口は NULL 分岐に 1 行足す。再 probe しない。
- init 失敗・登録失敗は既存の出口 (今回開始した装置だけ shutdown し、コンソールへ戻る) に返却を 1 行足す。HAL の v2/backend_reg.c は旧 adapter が返却済みなら shutdown と stop だけを省き、detach と世代更新を保つ。
- `stop_display` は貸出禁止 → bridge 終了 → binding 無効化 → stop → binding 解放・detach → 返却。`start_display(u32 request, GfxBackend *only)` は取得後の中断で、完了地点まで逆順に閉じて返却し、g_backend を外す。
- Trident の試行面を外す部分だけを共用関数にし、TR の trident_display.h から weak で結ぶ (起動文脈の判定を含めず、map と ready は保つ)。

### 4.1 claim・終了・復帰

held は `devres_current()` が非零で g_backend の `display_provider_key` と一致すること。

- HAL の gfx_core.c の `gfx_kapi_claim` は font・入力 lock・既存の拒否を保つ。`enter_display` は claim の前後の `appslot_gfx_owner` から今回初めて得たか (fresh) を求め、開始が失敗したら fresh の時だけ `appslot_gfx_owner_exit` で取り消す。子 session は v2/session の既存 `session_matches` で判定する。
- 本人の再入: held・開始済み・only なし・本人・同じ mode なら公開を省いて成功。mode を変える時だけ lease を閉じ `stop_display` → 再取得。不適合は INVAL で旧 grant と画面を保つ。初回取得の成功時に `appslot_gfx_access(0)`、本人の公開の成功でだけ開く。
- `gfx_exit_stop` は `!held` なら何もせず、未開始なら `shutdown_display`。準備のみなら試行面取消 → 返却 → console 復帰。正常・abort・longjmp の子は EX の exec_finish.inc の `exec_reclaim_child` の冒頭で本人停止・返却 → 資源回収 → AS → slot。shell は本人停止・返却 → 回収と通知 → `shell_service_retire` のまま。終了側に二つ目の owner 表を置かない。
- held AS は既存の lease・AS 依存だけを後処理し、利用権の返却をそこへ遅らせない。親 context 復帰 → `exec_notify_owned` 内で親の表示を再取得して復元 → 子の grant 整理 → WM 通知。
- `restore_parent` は `start_display(image->legacy200, image->backend)` で始め、packed/planar 復元・publish_parent の全失敗を `stop_display` → IO に合流させる。

## 5. GF と起動の順序
### 5.1 GF の予約の根拠と初回操作

- ① GF の geforce_platform.c の起動情報に owner を 1 語足す。`geforce_resource_lookup` は完全包含の一意な BAR の実 owner と rid を返し、終端の加算は 64 bit。`geforce_range_reserved` と組込版 GF の native.c はこの lookup から owner と bit を得て、DEVICE UC 区間を端まで辿る (native.c の独自走査は削る)。
- ① GF の gf_wc.c の `eligible` は BAR1 先頭の GEFORCE_WC_BYTES だけ。lookup の rid で BDF・raw・decode・map・prefetch・整列・面・arch を照合し、他の空でない decode が WC 内に重なる時だけ除外する。永久 UC 区間の owner 一致と `(mask & (1U << rid))` を要求し、隣接の別 bit は許す。
- ② ロード (`geforce_module_load` → `geforce_start`) は読込・登録まで。`geforce_module_init` と GF の devinit.c は起動情報のコピー・関数の結線だけ。prepared を 0/1/2 の u8 にし、`identify` は 1 の時に `gf_first_access` (Command 読出し → BM が立つ時だけ解除 → PMC 保存) を通して 2 にする。`gf_production_mapped` は全 decode の検査を初回に残し、静的 PTE の検査は外す。
- ② 取得 → `geforce_probe` の failed/device/温度判定 → identify_resources → mode 適合 → init。prepare は空、再 probe は削る。`start_wc` は video_start の後・初転送の前の唯一の開始点。開始後の失敗・終了は quiesce 後 wc_stop → 返却。
- ② GF の bus.c の `gf_production_identity` と production.revoked、devinit.c の `same_resources` と全呼出、停止・raw・共有 I/O・温度復帰の再識別を削る。foundation.revoked、Command 制御、温度復帰の map 判定は保つ。
- kdebug の GF 診断は常駐側の `diag_use(bool take)` で利用権を扱う。取るのは空きの時だけで、他が持っていれば `OS32_ERR_BUSY` を返し占有を変えない (同値の維持はしない)。部品は struct geforce_platform の末尾に同型 callback と `diag_held` を置き、組込は直接呼ぶ。HAL の直接 import は足さない。

### 5.2 起動 (E1) と PowerMac

- PC の kernel.c の `platform_boot_services` から起動時の準備呼出を削る。splash は標準専用、モジュール登録は残し、probe に依存する観測だけを初回表示の後へ。PEGC は起動予約時の識別結果を使い、backend_pegc.c の再識別を外す。
- PEGC の同期は `pegc_boot_sync_record` に保存先を集め、`pegc_probe` の自己検査成功の直後・480 移行の前に 09A8h D0 と clock を一度保存する。`pegc_prepare` の 24 kHz 判定は `pegc_probe` の成功確定前へ移し、実機の 24 kHz は辞退 (NP2 の例外は維持)。診断用の BIOS 読出しは製品経路から削る。
- PC の splash.c は希望値保存 → 標準強制 → 取得 → `platform_splash_probe_before` → 初期化 → 希望値復元。終了は `shutdown_display` で停止・返却 (外部結合にして gfx_hal.h で宣言)。
- GUI loading は毎回 `gfx_prepare_backend` → `gfx_client_to_gshell`。準備は取得・probe・mode・面準備までで二重 probe を削り、AS 生成後の shell の初回開始で同じ取得と選択を引き継ぐ。GUI 中止時は保有分だけ `shutdown_display` に渡す。
- `gfx_shutdown` は busy 判定の直後に外部呼出の制限と子 session 判定を置き、内部終了は直接 `shutdown_display`。停止済みでも省くのは装置停止だけで、cui_saved_backend の復元・CLIENT 再結合・console 復帰は通す。

|境界|PC-98|PowerMac|
|---|---|---|
|GUI=0 起動|起動予約、標準テキスト|OF 固定予約 → 内部 init → target → attach|
|直接描画・GUI|取得 → probe → 有効化 → 公開|OF 取得 → text を隠す → frame → 公開|
|親復帰|親を再取得し保存 mode・色を戻す|同じ session で親の palette と面を戻す|
|CUI 復帰|停止 → 98 復元 → 返却|停止 → 返却 → 内部 init → console 色復元 → 再接続|

- PMac の display_provider.c は OF の既設 FB の PA/VA・offset・stride・depth・CLUT の条件を保ち、旧 owner 7 予約を固定 1 件の commit と既設 map の記帳にする。RAM CLIENT と MMIO DISPLAY が両方できた後だけ saved と bind を公開し、後者が不足なら前者だけ release。予約と既設 FB は残す。
- 内部 console 用に HAL の `gfx_init` から `gfx_console_init` を切り出す (shell 資源の取得・app access・利用権の取得なし)。PMac の console_text.c の `pm_console_text_start` と `display_provider_console_return` だけを置き換え、後者は旧 target を閉じる → 内部 init → 色復元 → `open_target` → retarget → ready。
- 色は起動 CLUT を不変の復元元とし、`display_provider_restore_palette` で最初の再描画の前に戻す。親復元時は上書きしない。HAL の内部開始失敗から console_return を再呼出ししない。両機種でコマンド・キー・メニュー・失敗表示を揃え、機種差は provider が返す。

## 6. 内部結果と大きさ

|結果|意味|
|---|---|
|OK 0、E_INVAL -1|成功、引数・範囲の誤り|
|E_UNVERIFIED -3|幅の根拠不足|
|E_CAPACITY -5、E_CONFLICT -6|表の空き不足、既存の占有との衝突|
|E_STATE -8|集合や状態の不一致|

既存番号を詰めない (-2・-4 は欠番、-7 は利用権に使わない)。公開 rc は変えない。

- owner 64、resource 32、region 64、spans 16、surfaces 16、動的 map 64。集合は PCI type 0 に合わせ最大 6 資源。resource は 32 B、region は 20 B、台帳 4 表は 4608 B。AppSlot 等を含む 16 KiB 表明を維持する。PowerMac の ledger_resources は COMMON の後、__ledger_fixed_start までの BSS (12-13 案 B)。
- 像の計画目安 (text/rodata、KiB、①/②): PC +2.8/+1.4、PPC 0/+1.2。PPC は BSS 込みのページ丸め後 +1 頁以内。各候補で同構成の基準と差・残量を採り、超えたら共通処理を削る。MAX_IMAGE_SIZE、FD・RAM の容量、guard は変えない。
- PC の選択別 PT の上限 (固定窓の共通分を除く): AUTO・標準・固定指定 0、TR は 2 枚 8 KiB、GF は 70 枚 280 KiB (従来の選択時と同じで、予約の追加による PT の純増 0)。OF は既設のみ。

## 7. 段と取り込み

### 既存部分の整理 (int-1218n、2026-12-18 に main)

|単位|対象|
|---|---|
|A1・A3・F1|MM の pgalloc_resource.inc の `ledger_device_commit` の入口の確かめを外し、呼ぶ側の条件 (起動時の前景、ONLINE の後) を宣言に書いた。`sys/include/device_reservation.h` と devres_contract から DEVRES_E_CTX (-2) を削り、文脈拒否の試験を外した|
|③の整理|PCI の専用照合 pci_resource_match を実装・宣言・ビルドの条件・専用試験ごと外し、DEVRES_E_CHANGED (-4) を削った。共有 pci_decode は残す|

B3 の上限計算は GF の製品と診断が既に同じ実装 (sys/dev/video/geforce/diag/gfinit_resources.c) を使うので変えない。

### 残りの段 (2 候補、各候補は一括で取り込む)

|候補|同時に取り込む物|単独で成立する条件|
|---|---|---|
|①|B3 (Trident のみ)、C2 の収集、D1 (GF の選択条件を map 側へ・実 owner)、D3 (WC の被覆)、D4 (lookup と区間検査の共有)、G1・G2・G4 の前半|全群を予約し、表示できる候補だけを従来の開始口へ渡す|
|②|C2 の残り (probe 前の取得)、C3 (既存 session と停止口に取得・返却)、C4 (claim の差分と本人停止)、D2 (ロード時の操作の分離)、E1、PowerMac (OF)、F2、残りの試験、P1|両機種の取得・返却と初回操作を一括で有効にする|

D5 (PC の kdebug の `gfx_dev_covers`) は固定専用の呼び手のまま保ち、PCI は GF 自身の被覆試験で見る。F1・G3・G5 は既存検査で足りる。P1 は②で PM が実機 ID10 を docs/tasks/DEFERRED_TESTS.md に未実施で登録する。主な変更先 (候補 ①): PC の gfx_surfaces.c・gfx_selector.c、HAL の gfx_core_surface.inc、TR の resources.c・trident_display.h・trident.h、GF の geforce_platform.c・geforce_module.c・geforce_module.h・gf_wc.c・native.c。(候補 ②): `sys/include/gfx_hal.h`、HAL の gfx_core.c・gfx_core_init.inc・gfx_core_shutdown.inc・v2/backend_reg.c・v2/session.c、PC の gfx_selector.c・kernel.c・splash.c・video/backend_pegc.c・backend_pegc_timing.inc、GF の geforce_body.c・devinit.c・bus.c・backend_geforce.c・production.h、PMac の display_provider.c・console_text.c・shell_loop_ops.c、`sys/include/display_provider.h`。PC の pci_resources.c、GF の gfinit_resources、EX の exec_finish.inc は既存の口を使うだけ。

kernel と GF・kdebug・HWDEV は同じ候補で再ビルドし、一組で配布する。契約が変わる時だけ生成元と build/kdebug.mk から再生成し、ABI 不一致と pair 単独の不一致を登録前に別々に判定する。HWDEV は通常・R1 それぞれで vmkernel.lz4 と kdebug.bin から生成した hwdev_pair.h を manifest と照合する。

## 8. 受入と試験

H は host、G はゲスト。既存変異は再利用する。

|段|入力 → 観測|変異|
|---|---|---|
|F1 (既存)|4 GiB 端、rid 31、複数 span の衝突、重複、同一 BDF、幅 6、map 後・満杯の再要求 → 出力不変・順序|既存の早期公開と mask 短縮|
|① C2|固定 4 窓、bank 内包、別名、部分 map → 初回 map 空、完了分と予約を維持|元表の map を渡す|
|① B3|3 本、近接 BAR、固定条件外 → 上限縮小、BAR2 は予約のみ、公開長一致|BAR2 を省く|
|① C2/G1|固定・GF の共存、非選択 Trident、RAW、BB 不足 → 全群予約、選択面と標準だけ|希望値で収集を絞る|
|① D1/G4|GF 両構成、部分 map・部品終了 → 実 owner、予約維持。G は既存の固定 selftest|owner を 7 に戻す|
|① D3/G2|WC で隣接のみ許可、重なり・短い decode は不可|mask 全体一致に戻す|
|② C3/F2|TR 辞退 → 試行面解除 → 返却 → 標準、PEGC 停止 → 返却 → Xe10、GUI 中止・未開始終了、別占有 BUSY|返却を抜く|
|② C4|初回拒否・本人再入、子の同 mode・変更・公開失敗・abort、held AS → 新規だけ取消、保存先を親通知の前に再取得|公開失敗時の返却を削る、希望値で復元する|
|② D2|ロード → 初回表示 → 停止、Command/BM と MMIO の順、再走査なし|PMC 読出しをロードへ戻す|
|② E1|GUI=0、24 kHz、直接描画、GUI → 同期保存・復帰、面公開後に AS|起動時 prepare を戻す|
|② OF|面不足と console 往復 → RAM 回収、世代・palette 復帰|DISPLAY の前に bind|
|G3/G5 (既存)|CLIENT 限定、再 init と AS の USER/cache 維持、ACTIVE の能力|既存の DISPLAY 貸出変異|
|部品 (既存)|16 KiB 表明・sizeof、GF/kdebug の ABI と pair、HWDEV 通常/R1|既存。実ロード不要|
|P1 (繰延)|Ra266＋液晶で PEGC・Cirrus・GF の各 cold CUI と GUI 往復、カメラで同期・桁ずれ、serial で順|実機のみ|

既存検査の扱い: ① は gfx2_video_order (固定予約の入力と PC の gfx_surfaces.c を sources に足し、`display_provider_boot_reserve` を直接駆動)、gfx2_trident_draw の 2 BAR 前提、gfx2_gf_route の owner/WC を変える。② は gfx2_session_switch・gfx2_owner_release・gfx2_session_exit・gfx2_of_session・gfx_provider_boundary・gfx2_pc98_bind・gfx2_gf_display・gfx2_gf_heat の順序観測と変異を新しい出口へ。devres_contract・devres_ledger_layout・devres_ledger_commit、gfx2_packed_lease・gfx2_reserved_status・T2、gfx2_of_pixels は固定して流用する。装置停止失敗・PCI 再読不一致の注入は足さない。

実装時は最終変更後の対象機種の make all、変更入力の通常登録検査、変更した検査の --mutate、src_owner・build_sources・include_layers・link_layers、共通変更時の ppc_common_compile を適用する。ゲスト受入 (PM、pc98emu) は同じ SHA の像と部品を一組にし、GUI=0 の cold boot から CUI → 直接描画 → CUI → os32gui → CUI → 再描画を一続きで両機種同じ手順で行い、serial で希望値・予約・初回開始・復帰・再開始を照合する。実機は別票。
