# GeForce の EDID・TV の計算と表を核から geforce.mod へ移す（設計票）

> 状態: **2026-12-20 表示状態の移設設計確定**。段 2 (d2108869e) の後続。今回のゲスト・実機受入は未確認。§2・§12 以降は旧段の記録。
> 上位: [TASK_GFX_LIB2](../../../../tasks/gui/TASK_GFX_LIB2.md) §0 (2026-12-11 のユーザー決定)
ソース: `sys/dev/video/geforce/display/service.c`・`sys/dev/video/geforce/edid.c`・`sys/dev/video/geforce/tv_data.c`

PC-98 の圧縮像 `vmkernel.lz4` を空けるために、GeForce の EDID の解析・TV の mode と係数の計算・その表を、核から `geforce.mod` へ移す。
段 2 で計算と表を移し、今回、永続の表示状態も部品の BSS に移す。利用者から見える振る舞いは変えない。

## 0. ユーザー決定と範囲

| 日付 | ユーザーの言葉 | この票での扱い |
|---|---|---|
| 2026-12-11 | 「GeForce の EDID/TV を部品へ (推奨)」(AskUserQuestion「PC-98 の像の空き」への答え) | この票の全部 |

背景。PC-98 の像の規定は物理の上限 638 KiB だけ (`boot/boot_defs.h` の MAX_IMAGE_SIZE)。gfx-lib2 の詳細3 C-3 の候補 e288e7c の像は 517,152 B。

範囲の外。EDID・TV の計算の中身の変更、ほかの空きの候補 (HAL の SW・常時監査・OPNA)。

## 1. 完了の基準

次の値を同じ構成で前後比較する。今回の基点は dece9f82e。

| # | 測る物 | 今 | 終わりの値 | 測り方 | 満たす段 |
|---|---|---:|---:|---|---|
| K1 | PC-98 の vmkernel.lz4 | 536,191 B | 638 KiB 以下 | 同じ構成で前後を測定 | 今回 |
| K2 | 計算・状態の配置 | 核に display_state | 核に計算・状態なし、部品に計算と BSS の gf4_display_state | §6.1 P | 今回 |
| K3 | モードの列挙・TV の計算の出力 | — | 段 1 で足す検査 gf_display_data の計算の観測 (§6.1 の E・T) が、移す前の main と移した後の両方で同じ期待のまま通る | `python3 -B -m tests.infra.ci run --check gf_display_data --mutate` | 1・2 |
| K4 | 停止と再開 | 核の static | 同一 ctx・state・表と mode ID を保持 | §6.1 W・S、§6.3 R4 | 今回 |
| K5 | 通常・受入 3 構成・KDEBUG=1 | §4.3 | 全上限内 | mkmod | 今回 |
| K6 | 起動 FD の空き | 64 KiB 以上 (ビルドが照合) | 64 KiB 以上のまま。前後の free_bytes を報告に残す | `tools/mkfat12.py` の `boot FD reserve` の行 | 2 |
| K7 | 利用者の入口 | — | NP21/W で起動・シェル・GUI が今までどおり (§6.2)。実機の GeForce は §6.3 (挿さっていない間は持越し) | §6.2・§6.3 | 2 |

## 2. 計算と表の移設前の記録

行の番号は文書の検査 (docs_source_refs) が禁じるので、ファイルと関数の名前で指す。基点は main 628b89af3。

### 2.1 貸し出し

- `sys/dev/video/geforce/gf_display_data.c` (核) が 3 つを持つ。
  - `display_data` — `static const struct gf4_data_ops`。version 3・size 24 と、関数 4 本 (edid_modes = gf4_edid_modes、tv_state = gf4_tv_state_calc、tv_modes = gf4_tv_modes、edid_range = gf4_edid_range)。
  - `display_state` — `static struct gf4_state` (25,276 B、.data。0 でないのは version と size だけ)。mode 表 96 件・最後の EDID の像・head ごとの像・TV の state・巻戻しの像を持つ。「一度だけ初期化し、停止と再開・後の貸し出しでも像を保つ」が今の決まり。
  - `gf4_data_bind(data, state)` — 2 つの貸し先が両方 NULL の時だけ貸す。どちらかが残っていれば GF4_EBUSY、版と大きさが合わなければ GF4_ESTATE。
- 貸す時。`sys/platform/pc98/kernel.c` の起動列が、`cirrus_module_load` の後、GFX の選好が GeForce の時だけ `geforce_module_load` を呼ぶ。選好が GeForce になるのは `/etc/system.cfg` が GFX=geforce の起動と、auto で GeForce が見つかった起動 (`sys/platform/pc98/gfx_surfaces.c`)。`geforce_module_load` (`sys/dev/video/geforce/geforce_module.c`) は**ロードの前**に `gf4_data_bind(&context.display_data, &context.display_state)` を呼び、その context を部品の `geforce_module_init` (`sys/dev/video/geforce/geforce_body.c`) に渡す。
- 受け取る所。部品の `gf4_service_init` (`sys/dev/video/geforce/display/service.c`) が `geforce_context->display_data`・`display_state` を、部品の static の `svc_production_ctx` の `.data`・`.state` に写す。どちらかが NULL なら GF4_EINVAL、初期化のやり直しで前と違う番地なら GF4_ESTATE。
- 返す時。`geforce_detach` (geforce_module.c) が 1 を返す直前に `context.display_data`・`context.display_state` を 0 にする。0 を返す道 (資源が残る、tick の解除の失敗) では残す。

### 2.2 計算を呼ぶ所と時

計算の関数を名前で指すのは gf_display_data.c の表だけ。呼び手は全部 `ctx->data->` を通る。

| 呼ぶ所 | 呼ぶ物 | いつ |
|---|---|---|
| `gf4_detect` → `connector_timings` → `detect_block` (`display/modes.c`) | `c->data->edid_modes(block, block_no, e)` | 表示サービスの最初の開始 (`gf4_service_start` の "detect" の段) で、connector ごとに DDC で 128 B を読んだ後。拡張ブロックも同じ |
| `gf4_probe_after_route` → `gf4_retry_edid` (`display/service.c`・`display/modes.c`) | `c->data->edid_modes(block, 0, &e)` | 検出で EDID も申告も無かった表示中のアナログの経路だけ。`geforce_init` が PC-98 のリレーを GeForce へ切り替えた後に読む (モニターの情報の線もリレーを通るので、切り替えの前は応答が無い)。応答が無ければ 20 ms おきに 4 回まで読み直す。成功した時だけ、明示の行を表の末尾に足す。端子の最初の連続した行だけを返す `gf4_modes` (診断用) には出ない |
| `connector_timings` (`display/modes.c`) | `c->data->tv_modes(route->tv_norm, e)` | 同じ検出で、経路が GF4_TV の connector |
| `gf4_tv_load` (`display/tv.c`) | `ctx->data->tv_state(r->tv_norm, &image->mode.t, &tv)` | TV の経路に mode を入れる時 (`display/modeset.c`・`display/transaction.c` の GF4_TV の枝) と、保存した表示を戻す時 (`display/save.c` の "tv_load" の段) |
| 診断 `display_enumerate` → `display_edid_parse`・`display_edid_base` (`diag/gf_display_test.c`、hwdev.mod) | `data->edid_modes` (`data` は `o->ctx->data`) | GF4 の表示試験の列挙。`o` は `hwdev_gf_services->display()` (核の `geforce_display_ops`、登録中だけ非 NULL) を操作ごとに読み直した物 |

再開 (`gf4_service_restart`、`display/recover.c`) は検出し直さない。最初の検出で作った mode 表は核の state に残り、再開はそれを使う。state を核に残す理由はここにある。

state を読む所は、部品の `display/*.c` (`c->state`)、`gf_hook_scan_changed` (`backend_geforce.c`、`geforce_context->display_state` の mode 表から v1 の mode 表を作る)、診断 (`o->ctx->state->edid`)。

### 2.3 import とビルド

- data ops は import でなく context の欄で渡っている。geforce.mod の import 45 本 (`tools/prototypes/geforce_imports.def`) にも hwdev.mod の import 51 本 (`sys/dev/hwdev/hwdev_imports.def`) にも gf4_* は無い。
- `sys/conf/features/geforce.mk` の C_FEATURES が edid.c・tv_data.c・gf_display_data.c を核に入れる。`sys/conf/modules.mk` の MOD_geforce_SRCS には 2 本とも無い。hwdev.mod (`build/hwdev.mk`) も 2 本を組まない (`display/modes.c` は組むが `c->data` を通る)。
- edid.c と tv_data.c は `display/data.h` だけを include する。核の .o の未定義シンボルは世代の印 1 つだけで、MMIO・kprintf・kmem* を使わない。64 bit の割り算は自前 (libgcc を呼ばない)。浮動小数点は無い。
- 核に置いた経緯。GF_FEAT4_DESIGN (アーカイブ: `docs/archive/realhw_v3/GF_FEAT4_DESIGN.md`) の決定「EDID/TV 表・生成と大型 state は初めから kernel 配置」(部品の大きさの予算のため。部品には MMIO の実行・小さい状態・ops だけを置いた)。部品の上限は今は image_max 256 KiB・mem_max 384 KiB (`tools/module_schema.py`、mem は 2026-11-11 の PM 決定) で、核の像の方が先に詰まる。

### 2.4 今の大きさ (候補 e288e7c の map と実物)

| 物 | text | rodata | data |
|---|---:|---:|---:|
| edid.o (核、-O2) | 4,460 | 5,024 | 0 |
| tv_data.o (核、-O2) | 3,841 | 3,792 | 0 |
| gf_display_data.o (核) | 90 | 20 | 25,276 |

2 本の合計は 17,117 B。旧い像で 2 本を抜いた比較は約 9,900 B。

## 3. 移した後の形

以下は sys/dev/video/geforce/ からの相対パス。核の gf_display_data.c と gf4_state_bind を廃止し、sys/conf/features/geforce.mk の入力から外す。部品内の display/service.c が計算表 svc_display_data と永続状態を所有する。初期子のない `struct gf4_state gf4_display_state` は BSS に 1 個だけ置き、display/api.h で extern 宣言する。部品の常駐期間と状態の寿命が一致し、初期値付き 25,276 B を核に格納する必要がなくなる。

| 経路 | 状態と公開範囲 |
|---|---|
| geforce_module.c の geforce_module_load | generation による再ロード拒否を維持。未選択・確保失敗・ヘッダ拒否では状態を公開しない |
| display/service.c の gf4_service_init | 引数・所有者を検査し、初回だけ版とサイズを書いて ctx に番地を保存。再初期化は同じ番地と表を照合して gf4_service_bind へ進む。別所有者は ESTATE。予約・mode・next_mode_id は初期化し直さない |
| display/links.c の links_admission と display/scan.c の gf4_scan_changed | backend_geforce.c の gf_hook_scan_changed は head 0 で v2 所有外のとき、実体から一覧と既定番号を更新。初回の slot 公開前でも読める。通知の引数は変えない |
| display/recover.c の停止・再開・回復、diag/gf_display_test.c の診断 | 同じ ctx 経由で参照。head の個別解放と再検出による表の更新は従来どおり。BSS 全体を消さない |
| geforce_module.c の geforce_detach | probe 解除拒否は早期に戻る。adapter 解除以降は通常 slot を閉じ、資源残り・tick 解除失敗なら restore slot を戻す。成功時は両方閉じる |
| sys/kern/module/module_runtime.c の開始失敗と回収 | 回収拒否なら部品と状態を保持。成功なら両 slot の閉鎖後に一緒に廃棄。geforce_body.c の platform が指す production の寿命は変えない。同一起動中の再ロードはなく、廃棄後は表示の入口から参照できない |

## 4. 契約・容量・ほかの機種

### 4.1 部品のロードの契約

- 像の組。`tools/mkmod.py` は FLAG_PAIR の部品のヘッダに `vmkernel.lz4` の CRC を入れ、核は別の像の部品をロードで拒む。新しい核と古い geforce.mod (核の状態を参照する)、古い核と新しい geforce.mod (context の欄がずれる) は、どちらもロードされない。
- GEFORCE_MODULE_ABI_GEN は契約のヘッダ (`tools/prototypes/geforce_imports.def` の contracts。geforce_module.h を含む) から生成されるので、手を入れずに変わる。
- GEFORCE_MODULE_OPS_VERSION と tools/module_schema.py の GEFORCE の ops_version を 8 → 9 にそろえ、旧配置との混在を拒む。
- import 45 本・export 2 本・ops_slots 2 は変わらない。部品に入る edid.o・tv_data.o は核の関数を呼ばないので import は足さない。KAPI・SDK・`sdk/kapi.json` は触らない。

### 4.2 HWDEV の契約の CRC

- `tools/gen_hwdev_contract.py` は 2 つを作る。HWDEV_CONTRACT_CRC は傘のヘッダ (production.h から geforce_module.h・display/api.h に届く) を前処理した宣言の文の CRC。HWDEV_LAYOUT_CRC は `tools/hwdev_layout.json` の一覧にある型の大きさと欄の位置の CRC。
- tools/hwdev_layout.json の GeforceModuleContext から display_state を削除。52 → 48 B、後続 4 欄は各 −4 B。gf4_state の配置検査は維持する。
- 次の 4 本を再生成する。

| 生成物 | 変わる所 | 古いままの時 |
|---|---|---|
| `sys/dev/hwdev/generated/hwdev_contract.h` | HWDEV_CONTRACT_CRC・HWDEV_LAYOUT_CRC の 2 行と、STATIC_ASSERT の通し番号が 2 つ詰まる事による約 6,000 行の機械的なずれ | 核・kdebug・hwdev.mod の値が合わない |
| `sys/dev/hwdev/generated/hwdev_layout.txt` | GeforceModuleContext の行 | 一覧と実物が合わない |
| `sys/dev/hwdev/generated/hwdev_imports.json` | module_abi_gen (= HWDEV_CONTRACT_CRC)。`tools/mkmod.py` が hwdev.mod のヘッダに入れる値 | 核の依頼の値 (新しい CRC) と部品のヘッダ (古い CRC) が合わず、hwdev.mod が MODULE_ABI_MISMATCH |
| `sys/kern/module/module_schema.h` | GEFORCE の ops_version 8U → 9U | §4.1 のとおり geforce.mod が MODULE_ABI_MISMATCH |

- 照合は今のまま。HWDEV の契約の 2 つの CRC を持つ `hwdev_core_api` は **kdebug.bin の中**に居る (`hwdev_core.o` を kdebug.elf にリンクする、`build/kdebug.mk`)。hwdev.mod のロード (`sys/dev/hwdev/hwdev_module.c` の `hwdev_module_load`) は、kdebug が動いていなければ何もせず、動いていれば kdebug.bin の値と核に組み込んだ HWDEV_CONTRACT_CRC・HWDEV_LAYOUT_CRC を比べ、合わなければ MODULE_ABI_MISMATCH。kdebug.bin 自身も核の像と組になっていて、古い kdebug.bin は像の組の照合で起きない。
- 核・全 14 部品（kdebug.bin を含む）・世代表・配置表を同一ビルド一式で配備・復元する。

### 4.3 部品と FD の容量

通常像の移設前は image 236,448 B、mem 360,448 B、span 368,640 B、再配置 1,332 件。tools/module_schema.py の上限は順に 262,144 B、393,216 B、458,752 B、8,192 件。通常・KDEBUG=1・byte-uc・dword-uc・dword-wc を個別に測り、超過時は停止。受入専用 gf_accept.c の ACCEPT_LINE は 2,048 B。最長の sample 行の語・数値 106 個・改行・NUL が収まることを STATIC_ASSERT で確認する。計時と出力形式は維持。起動 FD は 64 KiB 以上の空きを残す。


### 4.4 PowerMac

GeForce も HWDEV も x86-pc98 だけの機能 (`build/select.mk` が FEATURE_GEFORCE・FEATURE_HWDEV をほかの機種で拒む)。PowerMac の像の大きさと部品は変わらない。
ただし生成物の `sys/kern/module/module_schema.h` は PowerMac の核にも入る共通の表で、GEFORCE の行の版が 8 → 9 に変わる (大きさは同じ、値が 1 つ変わる)。このヘッダを入力に持つ powermac の構成の検査 (gfx2_of_session、gfx2_pixel_ops・gfx_provider_boundary・include_layers・link_layers・build_sources の powermac の構成) は §8 の一覧に入れて回す。検査の期待は変えない。

### 4.5 利用者から見える振る舞い

変わらない。シェルのコマンド・表示とエラーの文言・GUI の操作・`gfxmode`・起動のログの行 (`[geforce] module rc=…`、`[gf4] detect …`) は同じ。モードの列・優先の mode・TV の mode の列と係数は、同じソースを同じ整数演算で組むので同じ値になる。
呼ぶ回数と道も同じ (表を通す間接呼び出しのまま)。計算は検出と mode の設定の時だけで、画素・毎フレームの道には居ない。
核の像の大きさと CRC、部品の常駐量は変わる。

## 5. 段

配置・契約・生成物・試験を 1 段で更新。PC-98 と PowerMac をビルドし、通常と KDEBUG=1 の各組を保存。受入像は通常核に対して別に作り、通常配備に混ぜない。

## 6. 受入

### 6.1 検査 gf_display_data の観測

32 bit のホスト模型 (pc98、ビルドの後)。製品の edid.c・tv_data.c をそのままリンクする。期待は fixture が数値で持ち、製品の表や関数から作らない。E の期待は規格 (VESA DMT・CTA-861) の値、T の期待は §11 の付録 (移す前の main の出力の記録)。登録の欄は registry_v2 に従う。spec はこの節。
E・T の期待は、設計者が移す前の main 628b89af3 のソースを 32 bit で走らせて全部一致する事を確かめた (2026-12-11、-O2 と -Os の両方)。

**E — EDID の解析** (段 1 から)。fixture が次の base ブロックを作って `edid_modes(base, 0, &e)` に渡す。

- 0〜7 = 00 FF FF FF FF FF FF 00、18 = 01、19 = 03 (EDID 1.3)、20 = 00 (アナログ)、24 = 02 (最初の DTD が優先)。
- 35 = 20h (640×480@60)、36 = 08h (1024×768@60)、37 = 00。38〜53 = 01 01 を 8 組 (未使用)。
- 54〜71 = DTD 1280×1024@60 (VESA DMT): 30 2A 00 98 51 00 2A 40 30 70 13 00 00 00 00 00 00 1E。
- 72〜125 = 空の記述子 3 つ (00 00 00 10 00、残り 0)。126 = 01 (拡張 1 つ)、127 = 和が 0 になる値。

続けて CTA の拡張ブロックを `edid_modes(cta, 1, &e)` に渡す。

- 0 = 02、1 = 03、2 = 07 (DTD の始まり)、3 = 00、4 = 42h (映像のデータブロック、2 件)、5 = 04h (VIC 4)、6 = 10h (VIC 16)。7〜126 = 00、127 = 和が 0 になる値。

| 観測 | 期待 |
|---|---|
| base の戻り・版 | 0、version 1、size は sizeof、base_valid 1、digital 0、extensions 1、next_block 1、dtd_seen 1、truncated 0、last_rc 0 |
| base の件数と優先 | ntiming 3、preferred 0 |
| timing[0] (DTD) | 108000 kHz、1280/1328/1440/1688、1024/1025/1028/1066、flags 0 |
| timing[1] (640×480@60) | 25175、640/656/752/800、480/490/492/525、NEG_H\|NEG_V |
| timing[2] (1024×768@60) | 65000、1024/1048/1184/1344、768/771/777/806、NEG_H\|NEG_V |
| 拡張の戻り | 0、ntiming 5、preferred 0、next_block 2、dtd_seen 1、last_rc 0。timing[0]〜[2] は変わらない |
| timing[3] (VIC 4、1280×720p60) | 74250、1280/1390/1430/1650、720/725/730/750、flags 0 |
| timing[4] (VIC 16、1920×1080p60) | 148500、1920/2008/2052/2200、1080/1084/1089/1125、flags 0 |
| 同じ拡張をもう一度 block_no 1 で | 戻り GF4_ESTATE (-408)、ntiming 5 のまま |
| base の 127 を 1 ずらして block_no 0 で | 戻り GF4_EEDID (-406)、ntiming 0、base_valid 0 |

**T — TV** (段 1 から)。norm の番号は PAL = 0、NTSC-M = 4、範囲の外 = 12。

| 観測 | 期待 |
|---|---|
| `tv_modes(0, &e)`・`tv_modes(4, &e)` | 0、version 1、base_valid 1、preferred 0、ntiming 8。**8 件全部**の timing (kHz・水平 4 値・垂直 4 値・flags) が §11 の表のとおり |
| 上の 16 件の timing それぞれで `tv_state(norm, &timing, &s)` | 0、version 1、size は sizeof、s.norm = norm。**hfilter・vfilter の 4×7 の全部の値**が §11 の表のとおり。hfilter2 と ctv は全部 0 |
| 同じ 16 件の ptv の 14 値 (16 進) | PAL: 13111100 0 e140 808010 2d00000 e8e0 1710 1200000 0 0 0 0 1e00000 33。NTSC-M: 508h の欄 (添字 7) が f00000、614h の欄 (添字 13) が 13、ほかは PAL と同じ |
| 同じ 16 件の enc の先頭 | PAL は 2Ah、NTSC-M は 21h |
| CTV の代表 `tv_modes(10, &e)` (HD720P) | 0、version 1、base_valid 1、preferred 0、ntiming 6。**6 件全部**の timing が §11 の CTV の表のとおり (先頭は規格の出力、残りは専用の CVT の生成) |
| 上の 6 件それぞれで `tv_state(10, &timing, &s)` | 0、version 1、size は sizeof、s.norm = 10。**ctv の 38 値の全部**が §11 のとおり。enc・ptv・hfilter・hfilter2・vfilter は全部 0 |
| ほかの norm の `tv_modes` の件数 | 1・2・3・5・6・8 は 8、7 は 3、9 は 4、11 は 9 (どれも戻り 0、base_valid 1) |
| `tv_modes(12, &e)` | GF4_EINVAL (-401)、e は呼ぶ前のまま |
| `tv_state(0, &インターレースの印を立てた PAL の timing[0], &s)` | GF4_ERANGE (-402)、s は呼ぶ前のまま |

段 1 では 3 つの関数を名前で呼ぶ。段 2 で、同じ観測を部品の表を通して呼ぶ形に替える (下の W)。E・T の期待の表は段 1 と段 2 で 1 文字も変えない。

**W — 結線** (段 2 から)。製品の `display/service.c` を fixture に `#include` し (gfx2_gf_detach が geforce_module.c を取り込むのと同じ型、使わない関数は gc-sections で落とす)、fixture の `geforce_context` で `gf4_service_init` を通す。

リンクの入力と fixture が持つ物。設計者が基点 628b89af3 の service.c で同じ形の試作を組み、下の一覧だけでリンクが通り `gf4_service_init` が 0 を返す事を確かめた (32 bit、`-ffunction-sections -fdata-sections -Wl,--gc-sections`)。

- 製品のソース: fixture に取り込む `display/service.c`、リンクする `edid.c`・`tv_data.c`。`display/links.c` はリンクしない。
- include の道: gfx2_gf_detach と同じ `-Ibuild/out/geforce -Isys/platform/pc98/video/geforce` (service.c が geforce_module.h と生成の import のヘッダに届く)。`tests/gfx/gf_display_data.py` の準備は gfx2_gf_detach と同じ `make("build/out/geforce/geforce_imports.h")`。
- fixture は geforce_context と production を用意する。状態は製品の実体を使う。
- fixture が定義する `gf4_links_table` — fixture の `struct gf4_links` を返す。`gf4_service_init` は 4 つのコールバック `i2c_port`・`admission`・`failed`・`scan_changed` が全部非 NULL でないと GF4_EINVAL を返すので、4 つとも fixture の関数を入れる (呼ばれない。`i2c_port` は GF4_ENODEV、ほかは 0 を返す形でよい)。`owner` は `gf4_service_init` が書く。
- fixture が定義する `gf4_exec_table` — 非 NULL の `struct gf4_exec_ops` (中身は 0 でよい) を返す。
- 呼ばれないが、リンクに要る stub 5 つ (どれも `__builtin_trap()`): `gf3_service_get`・`gf4_service_suspend`・`gf4_service_restart`・`gf4_service_recover`・`gf4_display_restore`。`gf4_service_bind` が触る `svc_owner` の初期化子が `svc_owner_start`・`svc_owner_stop`・`svc_owner_recover` を指し、この 3 つが gc-sections で残るため。
- 上のほかに未定義は出ない。出た時 (service.c がこの後の段で変わった時) は、呼ばれない物に限り同じ形の stub を足す。

| 観測 | 期待 |
|---|---|
| `gf4_service_init` の戻りと ctx | 0、`legacy->display4->state` は &gf4_display_state、`->data` は非 NULL で version 2・size は sizeof、関数 3 本が非 NULL。fixture の links の `owner` が ctx |
| E・T の全部を `ctx->data->` 経由で | 上の表と同じ |
| production または legacy が NULL | GF4_EINVAL |
| 同じ引数でもう一度 gf4_service_init | 同じ ctx と表を保持 |

**S — 状態の保持**。初回は版 2、サイズ sizeof、nmodes 0。mode に印を書き、次の ID を 42 として再初期化し、状態の番地、件数、印、ID の保持を照合する。detach は既存の順序・解放数・戻り値を観測する。

**P — 置き場** (段 2 から)。ビルドの後の `build/out/kernel.elf` と `build/out/geforce/geforce.elf` のシンボル表を読む。

| 観測 | 期待 |
|---|---|
| gf4_edid_modes・gf4_tv_modes・gf4_tv_state_calc | kernel.elf に無い。geforce.elf に 3 つとも居る |
| gf4_state_bind・display_state | 両像とも無し |
| gf4_display_state | kernel.elf に無く、geforce.elf に種別 B・25,324 B が 1 件 |
| 表 (ローカルのシンボル) | kernel.elf に `display_data` が無い。geforce.elf に `svc_display_data` が居て大きさ 24 B |

nm -S でローカルも含めて調べる。

限界。ホスト模型は部品の実物の命令列 (-Os の i386) を走らせない。DDC・MMIO・実機の表示は対象の外。

### 6.2 ゲスト (NP21/W)

NP21/W は PCI を再現しないので、GeForce の機能は NP21/W では動かない。確かめるのは「核が小さくなっても今までどおり動く事」と「ロードの契約」まで。pc98emu に頼む (os32-emu-remote)。

| # | 手順 | 期待 |
|---|---|---|
| N1 | 今回の配布物で起動し `ver` | 像の大きさが K1 の値、KAPI の版は変わらない |
| N2 | 今の取り込みの受入と同じ項目 (シェル、GUI の起動と終了、PEGC か Cirrus の表示) | 今までどおり |
| N3 | 下の手順 (0)〜(4) | (0) `ver` が候補の版。(1) 配布物の `boot/geforce.mod` と同じ大きさ。(3) `[geforce] module rc=10 … registered=0` (rc=10 は MODULE_INIT_FAILED。ヘッダの照合 — 像の組・ABI・版 8 — を通り、装置が無いので部品の初期化が失敗した印)。98 の表示で起動し、シェルが使える。(4) 元の `/etc/system.cfg` に戻り、元の表示で起動 |

N3 は採る (PM 決定 2026-12-11)。手順は次のとおりで、(4) の戻しまでを 1 つの項目にする。

0. **HDD の枠で行う。** 起動 FD には geforce.mod が無い (`build/packages.yaml` の fd.exclude) ので、FD の起動では確かめにならない。候補の配布物の同じビルドの一式 (核と `/boot` の部品) を、os32-emu-remote の「配備 (HDD 向け)」の順で枠の HDD に同期する (`hsync` が copied=0 errors=0 になるまで。ブート領域は枠の NP21/W を止めてから、[D1])。再起動して `ver` の Commit・Image CRC が候補の物である事を見る。
1. シェルでゲストの `/boot/geforce.mod` の大きさを見る。
2. 元の `/etc/system.cfg` の写しを取る (ゲストの中の別の名前か、枠の HostDrv へ)。
3. `gfxmode geforce` にし、GUI= が 1 なら 1 でない値にして再起動し、起動のログを採る。
4. **成否に関わらず**、(2) の写しで `/etc/system.cfg` を戻して再起動し、元の表示で起動する事を見る。(3) の起動がシェルに届かず (4) をゲストの中でできない時は、不合格として記録し、枠の NHD を base に戻す (os32-emu-remote の後片付け)。

`[geforce] module` の行が出ない時は合格にしない。
rc=2 (ファイルなし)・rc=4 (像の組の不一致)・rc=6 (ABI・版の不一致) は不合格。移す前の版との rc の比べはしない (両方ともファイルなしでも一致してしまうため)。NP21/W には装置が無いので `geforce_module_init` は platform の確かめで -1 を返し、`module_start` がそれを MODULE_INIT_FAILED にする。

### 6.3 実機 (Ra266)

実機の GeForce 6200 (10de:0221) の受入は、今の構成で書き分ける。2026-11-07・11-08 の受入 (閉鎖台帳 (アーカイブ: `docs/archive/v3/DEFERRED_CLOSED.md`) の GF-L4-Ra266-*) は GeForce を 0:13.0 で見ているが、[RA266](../../../../decisions/realhw/RA266.md) §1-1 の 2026-11-23 の行では 0:13 に USB のカード (OHCI・EHCI) が見えている。今 GeForce が挿さっているかは PM がユーザーに確かめる。カードの差し替えとモニターの結線は物理の操作で、個別の承認が要る。

**挿さっている時。** 同じ日・同じ結線で、移す前の版 → 移した版の順に同じ手順を踏み、行を突き合わせる (GF_FEAT4_DESIGN (アーカイブ: `docs/archive/realhw_v3/GF_FEAT4_DESIGN.md`) §12 の実機の欄の GF-L4-Ra266-* の手順を使う)。

| # | 手順 | 期待 |
|---|---|---|
| R0 配る組 | 実機の更新 (os32-realhw-update)。核・kdebug.bin・geforce.mod・hwdev.mod の 4 つを同じビルドの組で入れる | 4 つの大きさが配布物と同じ |
| R1 ロード | `gfxmode geforce` で起動 → `ver` → 起動のログ | `[geforce] module rc=0 … registered=1`、像の大きさが K1 の値。`[hwdev] rejected:` の行が無く、GF4 の表示試験が 1 つ応える (HWDEV が起きている)。これを見てから R2 へ進む |
| R2 列挙 | enter の検出のログ (`[gf4] detect conn=… parser=… base=… timings=… preferred=…`) と、GF4 の表示試験の列挙 (`GF4 edid-parse …` と mode の行) | 前後で行が一致。モニターを GeForce に直接つながない結線では DDC が -405 で EDID の解析まで届かない (2026-11-07 の記録)。その時は既定の mode の列の一致までを見て、EDID の解析の実機の確かめは直接つなぐ回に残す |
| R3 TV | TV の経路 (c2) の単独の mode の設定 (GF-L4-Ra266-outputs の手順) | READY rc=0、TV の mode の件数が前後で同じ。受像機は要らない |
| R4 停止と再開 | PC-98 → GeForce → PC-98 の往復と enter の繰り返し (GF-L4-Ra266-lifecycle の手順)。利用者の入口でも 1 回: CUI から GeForce に描くアプリ (hello_gfx) を起動 → 終了 → もう一度起動 | -411 が出ない。再開の後の mode の列が最初の検出の列と同じ。画面が写る |

HWDEV は kdebug が動いている時だけ起きる (KDEBUG=1 の構成)。古い kdebug.bin が残っていると像の組の照合で kdebug が起きず、HWDEV の診断 (R2・R3 の表示試験) が動かない。その時は R2 へ進まず、R0 からやり直す。

**挿さっていない時。** R0〜R4 のうち GeForce の物は回せない。§6.1・§6.2 と、Ra266 の今の表示 (Trident か標準) での起動・`ver`・GUI の確かめ (核が小さくなった像が実機で起動する事。この時も R0 の 4 つを同じ組で入れる) までで「受入完了・実機確認待ち」とし、R1〜R4 を持越し台帳に 1 行で残す。次に GeForce を挿す回でまとめて回す。

## 7. 変異

どれもビルドの後、pc98。登録は変異の一覧が空だと通らない (`tests/support/registry.py`) ので、段 1 から 3 本を持つ。

段 1 で検査 gf_display_data に登録する 3 本。製品の計算のソースを置換する (この票は 2 本のソースを変えないが、変異の置換先にはできる)。3 本とも、置換する文字列がファイルに 1 か所だけである事と、置換すると下の観測だけが変わる事を、設計者が基点 628b89af3 で確かめた。

| id | 置換する所 | 変異 | 落ちる観測 |
|---|---|---|---|
| gf_data_cta_vic_skipped | `edid.c` の `cta` | `if(tag==2) for(u32 j=0;j<n;j++) {` の `tag==2` を `tag==3` に | E (拡張の後の ntiming が 3 のまま。VIC 4・16 が入らない) |
| gf_data_tv_clamp_dropped | `tv_data.c` の `gf4_tv_state_calc` | `if (r<TV_FILTER_ONE) r=TV_FILTER_ONE;` の行を `/* mutated */` に替える (登録の new は空にできないので非空の C のコメント) | T (H2・V2 を使う行の係数が変わる) |
| gf_data_ctv_copy_shifted | 同上 | `next.ctv[i]=n->ctv[i];` を `next.ctv[i]=n->ctv[0];` に | T (norm 10 の ctv の 38 値) |

表と初期化の変異 4 本を先の 3 本と合わせて検査する。

| id | 置換する所 | 変異 | 落ちる観測 |
|---|---|---|---|
| gf_data_table_unbound | `display/service.c` の `svc_production_ctx` の初期化 | `.data=&svc_display_data` を `.data=0` に | W (data が NULL) |
| gf_data_tv_state_unwired | `display/service.c` の表 | `.tv_state = gf4_tv_state_calc,` の行を `/* mutated */` に替える | W・T (tv_state が NULL。実機では TV の mode の設定が GF4_ESTATE) |
| gf_data_tv_modes_unwired | 同上 | `.tv_modes = gf4_tv_modes` を `/* mutated */` に替える | W・T (実機では TV の connector の検出が GF4_EINVAL) |
| gf_data_state_overwrite | display/service.c の gf4_service_init | 再初期化の枝で nmodes を 0 にする | S・FAIL service wiring |

P (置き場) には変異を置かない。核へ戻すには 2 つの .mk を同時に直す必要があり、片方だけの置換はビルドが落ちるか何も変えないので、RED を 1 つの置換で作れない。P は正常の観測と K1 の実測で守る。

## 8. 触る既存の検査と固定

gf_display_data は旧ソースを入力から外す。gfx2_gf_detach の旧欄の印と変異 2 本、gfx2_gf_route の旧欄を削除。gfx2_gf_scan と gfx2_handoff_devices は部品の実体を模擬する。scan は v2 非上書き・通常更新に加え、非空の一覧と既定番号を照合し、mode_count を 0 にする変異を exit 3 で検出する。gfx2_gf_display の呼び出しは変わらない。

tools.ci.config_sources で c_dialect・gfx_provider_boundary・include_layers・link_layers の入力を再生成し、最終差分で直接の登録検査を引き直す。週次専用の構成は PM が実施。過去の move_map は変えない。

## 9. 前提としない事

- OS32 はシングルタスク。表の貸し借りに排他・世代・参照の数えを足さない。部品は起動の間 pin されていて、表の寿命は部品の寿命で足りる。
- 構造を足さない。新しい型・新しい import・新しい KAPI・新しい部品は無い。足すのは部品の中の表 1 つ (20 B) と検査 1 本。
- 旧の振る舞いを保つ。計算のソースは変えず、呼ぶ所も変えない。
- 整数だけ。浮動小数点は使わない (2 本は今も整数だけ)。

## 10. 決まった事と未決

2026-12-20 に部品 BSS 所有と受入行の縮小を確定。版・配置と再初期化の条件は §3〜4 に従う。
PM 決定 (2026-12-11、照合 r1 の後)。

- 段 2 を入れる時期は詳細4 の前 (sol の調べの推奨どおり)。
- N3 (`gfxmode geforce` の一時の書き換え) は採る。pc98emu の受入に入れる。

未決。

- **ユーザーへ 1 行** (PM が聞いている): 実機 Ra266 に今 GeForce 6200 が挿さっているか。答えが出るまで、票は §6.3 の分岐のまま — 挿さっていなければ実機の GeForce の確かめ (R1〜R4) は持越し。

## 11. 付録 — TV の期待の表

出所。移す前の main 628b89af3 の `edid.c`・`tv_data.c` を、手を入れずに 32 bit の i386 で組んで走らせた出力 (2026-12-11、設計者がホストで採った。-O2 と -Os で全部の値が一致)。fixture はこの表を数値で持ち、製品の表や関数から作らない。
timing の kHz は norm の周波数と ld の表の ht・vt から手で出せる (例: PAL の先頭は 50.000 Hz × 960 × 597 = 28656、NTSC-M の先頭は 59.940 Hz × 960 × 525 = 30209)。係数は製品の出力の記録で、独立の計算との突き合わせはしていない (この票の目的は「移す前と同じ」の確かめ)。
型は i386 の物で比べる (`u32` は 32 bit)。64 bit のホストで組むと `u32` が 64 bit になり、係数の符号の bit が落ちて違う値になる。

flags は NEG_H = 1、NEG_V = 2、DBLSCAN = 8 の和。水平は hd/hs/he/ht、垂直は vd/vs/ve/vt (DBLSCAN の行は 2 倍にした後の値)。`tv_state` は 16 行とも戻り 0。

| norm | 添字 | kHz | 水平 | 垂直 | flags | hfilter | vfilter |
|---:|---:|---:|---|---|---:|---|---|
| 0 (PAL) | 0 | 28656 | 720/776/856/960 | 576/576/588/597 | 3 | H1 | V1 |
| 0 | 1 | 12320 | 320/344/392/560 | 400/400/404/440 | 11 | H2 | V2 |
| 0 | 2 | 14728 | 320/344/392/560 | 480/480/492/526 | 11 | H2 | V2 |
| 0 | 3 | 20096 | 400/432/496/640 | 600/600/606/628 | 8 | H2 | V2 |
| 0 | 4 | 23100 | 640/672/768/880 | 480/480/492/525 | 3 | H3 | V2 |
| 0 | 5 | 25200 | 720/752/872/960 | 480/480/493/525 | 3 | H1 | V2 |
| 0 | 6 | 32136 | 800/840/920/1040 | 600/600/604/618 | 0 | H4 | V3 |
| 0 | 7 | 54163 | 1024/1064/1200/1344 | 768/768/777/806 | 3 | H5 | V4 |
| 4 (NTSC-M) | 0 | 30209 | 720/752/872/960 | 480/480/493/525 | 3 | H1 | V1 |
| 4 | 1 | 14768 | 320/344/392/560 | 400/400/404/440 | 11 | H2 | V2 |
| 4 | 2 | 17654 | 320/344/392/560 | 480/480/492/526 | 11 | H2 | V2 |
| 4 | 3 | 24090 | 400/432/496/640 | 600/600/606/628 | 8 | H2 | V2 |
| 4 | 4 | 27692 | 640/672/768/880 | 480/480/492/525 | 3 | H3 | V1 |
| 4 | 5 | 34352 | 720/776/856/960 | 576/576/588/597 | 3 | H1 | V5 |
| 4 | 6 | 38524 | 800/840/920/1040 | 600/600/604/618 | 0 | H4 | V6 |
| 4 | 7 | 64930 | 1024/1064/1200/1344 | 768/768/777/806 | 3 | H5 | V7 |

CTV の代表、norm 10 (HD720P)。`tv_modes(10)` の 6 件。flags は NEG_H = 1。`tv_state` は 6 行とも戻り 0 で、ctv の 38 値は 6 行とも同じ (規格の表の転記)。

| 添字 | kHz | 水平 | 垂直 | flags |
|---:|---:|---|---|---:|
| 0 | 74250 | 1280/1349/1357/1650 | 720/725/730/750 | 0 |
| 1 | 20000 | 640/664/720/800 | 400/403/409/417 | 1 |
| 2 | 23750 | 640/664/720/800 | 480/483/487/500 | 1 |
| 3 | 26750 | 720/744/808/896 | 480/483/493/500 | 1 |
| 4 | 32750 | 720/752/816/912 | 576/579/586/599 | 1 |
| 5 | 38250 | 800/832/912/1024 | 600/603/607/624 | 1 |

```
ctv[0..37] (16 進)
1260394 0 0 622 66b0021 6004a 1210626 8170000 70004 70016
70017 40f0018 702e8 81702ed fff fff fff fff fff fff
fff fff fff 0 2e40001 58 2e001e 258012c a0aa04ec 30
810c0039 12c0300 c0002039 600 32060039 0 0 0
```

係数の表 (16 進、行 0〜3 × 列 0〜6)。

```
H1  00008000 00007000 00006600 00006400 00006600 00007000 00008000
    8000ea00 8000e800 00000400 00003000 00006200 00008800 00009800
    8000da00 8000ce00 8000c600 8000c400 8000c600 8000ce00 8000da00
    00000a00 00000400 8000f400 8000e200 8000d200 8000ca00 8000d200
H2  00008000 00006a00 00005e00 00005800 00005e00 00006a00 00008000
    8000e200 8000d800 8000f600 00002c00 00006400 00009200 0000a200
    8000d200 8000cc00 8000ca00 8000c800 8000ca00 8000cc00 8000d200
    00001400 00001200 8000fe00 8000e400 8000cc00 8000bc00 8000be00
H3  00008000 00006a00 00005e00 00005a00 00005e00 00006a00 00008000
    8000e400 8000da00 8000f800 00002c00 00006400 00009200 0000a000
    8000d200 8000cc00 8000ca00 8000c800 8000ca00 8000cc00 8000d200
    00001400 00001000 8000fe00 8000e400 8000cc00 8000be00 8000c000
H4  00008000 00007600 00007000 00006e00 00007000 00007600 00008000
    8000f200 8000f600 00001000 00003600 00005e00 00007e00 00009000
    8000e400 8000d000 8000c400 8000c000 8000c400 8000d000 8000e400
    8000fe00 8000f800 8000ec00 8000e000 8000d600 8000d800 8000e400
H5  00008000 00008600 00008800 00008a00 00008800 00008600 00008000
    00000800 00001e00 00003200 00004400 00005400 00006600 00007800
    8000fa00 8000d200 8000ba00 8000b200 8000ba00 8000d200 8000fa00
    8000e200 8000d600 8000d400 8000da00 8000e600 8000fc00 00001800
V1  00008000 00008000 00008000 00008000 00008000 00008000 00008000
    00002000 00002a00 00003400 00004000 00004c00 00005600 00006000
    00003c00 00002c00 00002200 00002000 00002200 00002c00 00003c00
    8000f800 8000fe00 00000600 00001000 00001e00 00003000 00004400
V2  00008000 00008200 00008200 00008200 00008200 00008200 00008000
    00001e00 00002800 00003400 00004000 00004c00 00005800 00006400
    00003200 00002000 00001600 00001200 00001600 00002000 00003200
    8000f200 8000f800 8000fe00 00000a00 00001800 00002a00 00003e00
V3  00008000 00008000 00008000 00008000 00008000 00008000 00008000
    00002200 00002a00 00003600 00004000 00004a00 00005600 00005e00
    00004000 00003000 00002800 00002400 00002800 00003000 00004000
    8000fa00 00000000 00000800 00001200 00002000 00003000 00004400
V4  00007c00 00007e00 00007e00 00007e00 00007e00 00007e00 00007c00
    00002600 00002e00 00003600 00004000 00004800 00005000 00005600
    00005a00 00004e00 00004600 00004400 00004600 00004e00 00005a00
    00000800 00000e00 00001800 00002200 00003000 00003e00 00005000
V5  00007e00 00007e00 00008000 00008000 00008000 00007e00 00007e00
    00002400 00002c00 00003600 00004000 00004800 00005200 00005a00
    00004e00 00004000 00003800 00003600 00003800 00004000 00004e00
    00000200 00000800 00001000 00001c00 00002800 00003800 00004a00
V6  00007e00 00007e00 00007e00 00007e00 00007e00 00007e00 00007e00
    00002600 00002e00 00003600 00004000 00004800 00005000 00005a00
    00005200 00004600 00003e00 00003c00 00003e00 00004600 00005200
    00000400 00000a00 00001400 00001e00 00002c00 00003a00 00004c00
V7  00007a00 00007c00 00007c00 00007c00 00007c00 00007c00 00007a00
    00002c00 00003200 00003800 00003e00 00004400 00004a00 00005000
    00007200 00006800 00006400 00006200 00006400 00006800 00007200
    00001400 00001c00 00002600 00003200 00003e00 00004a00 00005800
```

## 12. 照合 r1→r2 の変更

sol の照合 r1 は要修正 (P1 2・P2 5)。7 件とも採った。反論は無い。

- P1 生成物の漏れ: 段 2 で作り直してコミットする生成物に `sys/dev/hwdev/generated/hwdev_imports.json` (部品のヘッダに入る HWDEV の ABI の値) と `sys/kern/module/module_schema.h` (GEFORCE の版 7 → 8) を足し、4 本を名指しにした (§4.1・§4.2・§5)。
- P1 配る組の漏れ: HWDEV の契約の 2 つの CRC を持つのは核でなく `kdebug.bin` だった (r1 の誤り)。配る組を核・kdebug.bin・geforce.mod・hwdev.mod にし、実機は R0 で 4 つを入れ、R1 で HWDEV の起動を確かめてから R2 へ進む (§4.2・§6.3)。
- P2 寿命の 3 つの道: 表示の停止と再開は常駐の部品の中で閉じる、起動中のもう一度のロードは `geforce_handle.generation` で拒まれる、ヘッダの拒否は detach を通らない、を §3 に表で書いた。r1 の「返した後の借り直し」は 1 回の起動では起きないので S の行と変異 gf_data_state_reset を外し、既存の gfx2_gf_detach に成功の時の消去と拒否の時の保持の観測 (D) と変異 2 本を足した (§1 K4・§6.1・§7)。
- P2 T と E の薄さ: T を PAL・NTSC-M の 8 件全部の timing と hfilter・vfilter・ptv の全部の値にし (§11 の付録)、ほかの norm は件数を見る。E に有効な CTA の拡張を 1 件 (VIC 4・16) 足した。段 1 と段 2 で同じ期待 (§6.1)。
- P2 N3 の期待: 先にゲストの `/boot/geforce.mod` が配布物と同じ大きさで居る事を確かめ、期待を rc=10 (MODULE_INIT_FAILED)・registered=0 に固定した。ファイルなしの rc=2 では通らない。N3 を採るのは PM 決定 (§6.2)。
- P2 §8 の漏れ: 生成物と検査のファイルを含む段 2 の差分から os32-touched-checks で引き直し、54 件を構成つきで並べた。`module_schema.h` は PowerMac の核にも入るので、§4.4 の「PowerMac は 0 件」を直した (§4.4・§8)。

## 13. 照合 r2→r3 の変更

sol の照合 r2 は要修正 (P1 1・P2 4)。5 件とも採った。反論は無い。r1 の 7 件は r2 で反映を確認済み。

- P1 段 1 の変異が空: 段 1 から変異 3 本 (CTA の VIC の列挙・TV の係数の下限・CTV の転記) を登録する形にし、r2 の「E・T の計算の変異は足さない」を取り下げた。3 本とも置換先が 1 か所で、狙った観測だけが変わる事を基点で確かめた (§5・§7)。
- P2 W のリンク: fixture が定義する物 (`geforce_context`、4 つのコールバックを入れた `gf4_links_table`、`gf4_exec_table`、呼ばれない stub 5 つ) とリンクの入力・include の道を一覧にした。基点の service.c で同じ形の試作がリンクして動く事を確かめた (§6.1 の W)。
- P2 CTV が件数だけ: 代表の norm 10 (HD720P) の 6 件の timing と ctv の 38 値を、移す前の出力の記録として段 1 から固定した (§6.1 の T・§11)。
- P2 P が間接: ローカルのシンボルも読み、`display_state` が核に 1 つ・25,276 B で居て部品に無い事、`display_data` が核から消えて `svc_display_data` が部品に居る事を見る (§6.1 の P)。
- P2 N3 の前提: HDD の枠で、候補の同じビルドの一式を同期して `ver` を見てから始め、元の `/etc/system.cfg` の写しを取り、成否に関わらず戻す手順 (0)〜(4) にした。戻せない時は不合格にして枠の NHD を base に戻す (§6.2)。

## 14. 照合 r3 の後の直し (PM、2026-12-11)

確定 (sol 照合 3 回)。sol の r3 の P1 (登録の変異の new は空にできない、tests/support/registry.py) は、行を消す変異 5 本の new を非空の C のコメント `/* mutated */` にして PM が直した。段 2 の依頼に添える物 (r3 の P2): W の準備で生成するヘッダだけでは P が読む 2 つの ELF が揃わないので、検査の build の相で GeForce 有効の PC-98 `make kernel` を回し、verify で両 ELF を読む。
