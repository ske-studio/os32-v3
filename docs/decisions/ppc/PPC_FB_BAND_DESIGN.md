# PowerMac の表示先頭を製品で開放する設計 r2

> 出所: ~/os32-tmp/run/ppc-fbband/DESIGN.final.md を写した、astra 起草・sol レビュー 2 回
>
> 状態: **現行 (2026-12-15)** — 製品の表示は先頭から。末尾の「確定」を本文に優先する。

## r1→r2 の変更

- P1 §6　7400 の両像で console 第 1 行の物理位置を PPM で照合する。
- P2 §1　fb_va の写像選択、帯への戻しと表示側の兼用先を補った。
- P2 §3・6　通常像の再生成経路と同一出力先での 0→1→0 の確認を明記した。
- P2 §5–6　画素は既存試験に追加し、機種側は三条件で四点をまとめて調べ、OSRI 専用の新変異を削った。
- P2 §6　ppc_product_rshell の powermac を明記し、週次五件と帯の受入を分けた。
- P3 §1–2　呼出し行を訂正し、現有機を PowerMac3,3（7400）に合わせた。

## 対象

対象は ada995e2b。製品は画面の y=0 から表示し、実機観測用の kdebug 像だけ上 64 走査線を予約する。
7450・7455・7400 で同じ規則を使う。PC-98、公開 ABI、描画座標系は変更しない。

## 1. 実物の確認
PACK との照合で補正する点は 2 件。行を飛ばす関数の所在（下表）と PPC-LINK-G4 のカメラ要件（§2）。

### 採取、予約、転送

以下の機種ファイルは sys/platform/powermac/ 配下。役目は変更前。

| ファイル・関数 | 現在の役目 |
|---|---|
| rh_observe.h PM_RH_FB_ROWS | PM_RH_FB_ROWS は FD 観測像で 128U、他は 64U。採取上限と表示予約を兼ねる |
| rh_observe.c pm_rh_capture | 窓の残量と stride、64、実高の最小行数を採取。32 未満は失敗 |
| rh_observe.c pm_rh_capture_full | fb.bytes が無ければ ABSENT。元の高さで全画面を検査する |
| kernel_boot.c ppc_kernel_start | 帯を基本に KBOOT_SH で全画面採取に成功すれば全画面を選び、写像計画の VA を boot_devices.fb_va に設定 |
| kernel_boot.c ppc_boot_load_root | 全画面の alias が安全でないか時計と重なる場合は全画面を破棄し、帯で再計画して fb_va を更新、安全性を再確認して写像 |
| display_provider.c display_provider_boot_reserve | dev->fb_va を検証し saved.display に使用。protected_rows は min(height,PM_RH_TOP)。fb_va 自体は維持し、観測用のアドレスを制限するのは bind の引数と FD 観測用のビルド条件 |
| console_text.c pm_console_text_start | pm_console_attach 第 3 引数に 64 を渡す |
| usb_platform.c usb_mouse_text_cell | y<64 は cy=-1、それ以外は (y-64)/16 |
| sys/dev/video/of_fb/backend_of_fb.h of_fb_desc | of_fb_desc.protected_rows が後端への契約 |
| 同 backend_of_fb.c of_fb_bind | 保護行数が実高を超える記述子を拒否 |
| backend_of_fb.c transfer | of_fb_copy 等の転送時、原点反映後の dest_row が保護内なら飛ばす。OSRI も通常転送に従う |
| gfx_osri_view.c osri_bake | 左上から等倍転送し、帯に重なる部分は隠れる |

- 直接の skip は of_fb_copy から呼ぶ transfer にある。DRAW の上端を切るのは転送先の条件。
- PM_RH_FB_ROWS 自体を 0 にすると採取に失敗する。全画面の取得、色、頁の検証と写像を維持する。

### いつ誰が書くか

| 時期 | 呼び手と観測 |
|---|---|
| OF 使用中 | boot.c、mmu_boot.c、kernel_boot.c の pm_rh_of_mark(0,1,2 または ESCC_PREPARE=14 の各段) は OF 出力。帯の pixels とは別 |
| MMU 専用試験 | mmu_start.c pm_mmu_start が alias を bind し stage(1) |
| kboot | ppc_kernel.c platform_boot_machine が dev->fb_va を bind、stage(1)、ESCC 初期化失敗時は 15 |
| PHY | ppc_kernel.c platform_boot_machine で登録する rh_phy_notify → pm_rh_phy。port、addr、id1、id2 を帯の下側に描く |
| link | 16 は欠番、lan_service.c pm_lan_poll の成立時に 17 |

- rh_observe.c pm_rh_bind が書込先を保持。pm_rh_stage は reached と last_stage を更新する。
- 初段で帯を消し、履歴を glyph → pixel で描く。pm_rh_phy も pixels が無いと描かない。
- platform_boot_services の LAN 起動・poll は pm_console_text_start より早く、platform_boot_run でシェルに入る。
- attach で解除されず、シェル中も HELLO の送信・成立が起きれば書ける。毎回描く保証はなく同じ直前段は抑止される。

### kdebug の選択と統合判断

- build/platform/powermac.mk の FEATURE_KDEBUG は既定で FEATURE_EXEC に従う。
- build/targets/ppc-powermac.mk の KB_FLAGS は PM_KDEBUG を常に定義し、PM_LOAD_KDEBUG に FEATURE_KDEBUG を渡す。
- 同 KB_ROOT_DIAG で機能有効時に kdebug.bin を収録できる。救済像は FEATURE_KDEBUG=0 で機能を切る。
- PPC_SYSTEM_CFG は root に入れる設定の指定。system.cfg の KDEBUG=1 は起動時の要求で、初期 bind より後に効く。
- 現状の帯はどちらにも依存しない。機能の収録だけでは通常起動と診断起動を区別できない。

| POLICY_DEV §1 の判断 | 結論 |
|---|---|
| 同じ役目 | PC-98 は gfx_surfaces.c の KDEBUG_RUNNING、input/kbd.c の KDEBUG_MEASURE 等で観測を限定。指定範囲に共用できる起動帯は見当たらない |
| HAL の実装数 | 通常表示は従来の HAL → of_fb 一つ。機種側で行数を選び、初期観測の直書きは診断に限定 |
| 計画との整合 | §10 の機種間の表示範囲と観測分離に合う。PPC_KAPI_GFX_PRESENT_DESIGN と REST_DESIGN の保護機能は保存。PPC_FBCON_DESIGN の固定値を診断限定にする |

## 2. 方式

| 案 | 得られるもの | 費用・制約 |
|---|---|---|
| A 明示した kdebug 観測像だけビルド時に 64 | 最初の bind から最後の HELLO まで一貫。製品は常に 0 | 観測には別のカーネルを用意 |
| B attach 時に解放 | 製品でも初期段を読める | 製品に直書きが残る。先に作る記述子との同期、消去、attach 不成立時の扱いが必要 |
| C KDEBUG=1 判明後だけ有効化 | 同じ像で選べる | 初期停止を読めず、既に通過した PHY 等を出すには保存と再描画が必要 |

**A を推奨する。** ビルド指定 PPC_RH_BAND=1 と FEATURE_KDEBUG=1 の組だけ通常の kboot に帯を付ける。
診断配布時は KDEBUG=1 を含む PPC_SYSTEM_CFG と、root に kdebug.bin を入れる PPC_ROOT_DIAG=1 も指定する。帯の有無は設定ファイルを差し替えても変わらない。
通常像では kdebug.bin を同梱しても 0。既存の kdebug の既定、ロード条件、root 構成は動かさない。
単独の MMU 試験など製品外の低水準試験は従来の観測を維持する。

### G4 受入への影響

- 統一盤の物理 CD の起動カーネル (physical-install-elfs) と、fd-media に PPC_RH_BAND=1 を指定した像は PM_RH_BAND=2 とし、kdebug を収録せず上 128 行を予約する。1920×1200、stride 2048 では 112 画素高の数字を段番号の位置に残し、下 14 行は PHY 用とする。
- 7400 系で dssall 後に OF の 3 を出して detach。4 は実モード入口、5 は CPU 初期化後、6 は SDR1 設定後、7 は例外有効化後、8 は初回 root 検証後。OF translate で確認した PA に描き、毎段、帯を覆う全キャッシュ行を dcbf して sync。実モードは guarded でもキャッシュ有効で、6 まで ME=0 のため誤った番地では checkstop の恐れがある。
- 9 は変換後に I/G 別名へ切替、1 は機種初期化入口、A は ESCC 登録判定後（登録失敗時は F も残す）、B は MPIC 設定後、C は割込み・tick・時計の検査が通った後、D は root と付属の mount が済んだ文字端末の開始直前。番号の順ではなくこの順で最後の段を読む。

- 製品でカメラから失うのは OF 終了後の段履歴、ESCC 初期化失敗、PHY 値、HELLO 送信・成立の印。
- OF の文字出力は残す。製品の SHA と LAN 側の HELLO/ALIVE、LOG、RSH、SFS を対応付ける。
- 現有の実機受入は PowerMac3,3（7400）。LAN 成立前の停止には配線済みなら ESCC を使う。準備と drain の結果は KB 行で読む。
- その時は観測像で再現して撮影し、別 SHA と明記する。製品の受入証拠には製品の結果を残す。
- DEFERRED_TESTS.md PPC-LINK-G4 は USB、TX0、NAP も要求するがカメラ必須とは書いていない。
- PPC-BOOT-RH、PPC-MMU-RH の配線・機種差の確認は独立に残す。実機の時期はユーザーが決める。

## 3. 境目と値の所有

build/targets/ppc-powermac.mk で KB_FLAGS の定義直後、KB_BODY_KEY 算出前に追加する例。

```make
PPC_RH_BAND ?= 0
ifeq ($(PPC_FD_PROFILE)-$(PPC_RH_BAND),1-1)
KB_FLAGS += -DPM_RH_BAND=2
else
KB_FLAGS += -DPM_RH_BAND=$(if $(filter 1-1,$(FEATURE_KDEBUG)-$(PPC_RH_BAND)),1,0)
endif
```

通常像（KB_EXEC 有効）は KB_FLAGS の変更で $(KB_OUT)/config/source-date.flags が更新され、KAPI の $(KB_GEN)/stamp を経て $(KB_OBJ) が再生成される（同 source-date.flags、stamp）。
KB_BODY_KEY は SQLite キャッシュ用（同 KB_BODY_KEY）。生成済み fixture は mutant.stamp 分岐を通るため、構成切替の確認には通常像を使う。

rh_observe.h が採取上限と表示予約を別に持つ。KB_FLAGS を使わない単独試験の扱いを明記する。

```c
#define PM_RH_FB_ROWS (PM_RH_BAND == 2 ? 128U : 64U)
#ifndef PM_RH_BAND
#define PM_RH_BAND 0
#endif
#define PM_RH_TOP (PM_RH_BAND ? PM_RH_FB_ROWS : 0U)
```

- 単独 mmu_start.c の bind は従来どおり。kboot の bind だけを呼び手で制限し、未定義の host fixture は top=0。
- ppc_kernel.c の platform_boot_machine で下記のように渡す。pm_rh_capture は既に pixels を 0 に初期化する。

```c
pm_rh_bind(PM_RH_BAND ? dev->fb_va : 0);
```

- rh_observe.c の既存の NULL 判定で初回消去、段、PHY を全て止める。到達履歴と OF 出力は維持する。
- display_provider_boot_reserve、pm_console_text_start、usb_mouse_text_cell の順に次の値を使う。

```c
.protected_rows = fb->height < PM_RH_TOP ? fb->height : PM_RH_TOP
rc = pm_console_attach(&target, &kcg_file_api, PM_RH_TOP);
const int top = (int)PM_RH_TOP;
*cy = y < top ? -1 : (y - top) / 16;
```

実装では unsigned と定数 0 の比較警告を避けるため、記述子の初期化前に const u32 top = PM_RH_TOP を置き min を取る。
mode 切替、所有者終了、console 復帰で再選択しない。USB の生座標、cx、描画原点は変えない。

## 4. 大きさ

- 見積りは製品・観測像ともデータ領域増分 0 B。新規の状態、画像、頁、root ファイルなし。
- 製品は定数化で比較・減算が減る程度。別翻訳単位の glyph 等は残るため削減を予算に算入しない。
- 命令差は両像とも 1 KiB 未満の見込み。提示された余り 468〜472 KiB に対し 1 KiB を見込んでも約 467 KiB 以上。
- 未実測。実装時に同一機能・同一 root の前後で ELF の各節と整列後の終端、上限との差を比較する。

## 5. 変更単位

一段で予約、書込み、入力と試験を同時に切り替える。行数は変更箇所の概算。

| ファイル | 区分 | 行 | 内容 |
|---|---|---:|---|
| build/targets/ppc-powermac.mk | 変更 | 3 | 明示指定と KB_FLAGS |
| sys/platform/powermac/rh_observe.h | 変更 | 5 | 予約値と既定 |
| 同 ppc_kernel.c | 変更 | 1 | bind の引数 |
| 同 display_provider.c | 変更 | 2 | 記述子 |
| 同 console_text.c | 変更 | 1 | attach |
| 同 usb_platform.c | 変更 | 2 | セル変換 |
| tests/support/fixtures/gfx2/gfx2_of_pixels.c | 変更 | 12 | 0 行の独立ケース |
| tests/gfx/ppc_fb_band.py | 新規 | 目安 50〜70 | 三条件の機種四点と 7400 両像の PPM 照合。既存の VM 採取を利用 |
| tests/registry.toml | 変更 | 25〜40 | 入力、構成、変異 |
| docs/archive/ppc/PPC_FBCON_DESIGN.md | 追補 | 6 | 寸法、所有、R6 の二条件 |

rh_observe.c、of_fb、既存の非ゼロ fixture の期待値は変更不要。新規の製品ソースなし。

## 6. 受入と試験

新設の ppc_fb_band（powermac）は実ビルドの KB_FLAGS で予約、attach 第 3 引数、USB の cy、bind 引数を一緒に検査する。
PPC_RH_BAND/FEATURE_KDEBUG が 0/1 と 1/0 なら 0、0、製品の cy、NULL、1/1 なら 64、64、観測像の cy、dev->fb_va を期待する（高さ 64 以上）。
bind は引数を記録して実 pm_rh_bind に渡す。実 rh_observe.c で初段と PHY を実行し、製品条件では番兵不変、観測条件では帯内の各描画を確認する。
通常ビルドでは FEATURE_KDEBUG=1 のまま同一 KB_OUT で clean を挟まず PPC_RH_BAND を 0→1→0 とし、各回の四つの機種オブジェクトの再生成と上記四点の実効値を確認する。

ppc_fb_band の QEMU 受入は 7400 の製品（0/1）と観測像（1/1）で行い、入力も比較する。
tests/support/ppc_vm.py の vm.screen(deadline) は QMP 停止中に pmemsave で screen.cells、screendump で screen.ppm を保存して再開する。
起動文字が第 1 行にある時点で採取し、戻り値の先頭行で文字を特定する。次の採取で上書きされる前に両ファイルを像別に保存し、既知の非空白文字の字形を PPM の固定位置で照合する。

| 受入 | 試験 | 落とす変異 |
|---|---|---|
| 製品 DRAW(0,0) が表示に届く | gfx2_of_pixels に保護 0、原点 0 で先頭 1 画素を present し物理先頭と隣接値を比較。ppc_fb_band で provider の 0 も確認 | provider を 64 固定、または transfer が先頭行も飛ばす |
| 実像の上端 | 製品は y=0〜15 に console 第 1 行、観測像は y=0〜63 に段印の帯、y=64〜79 に console 第 1 行を確認 | 製品の予約を 64 に戻す |
| console の第 1 行 | attach 引数 0、PPM で先頭セルの字形、clear、scroll、復帰を確認。640×480 は 80×30、800×600 は 100×37 | 第 3 引数を 64 固定 |
| USB 製品 | y=-1,0,15,16,63,64 → cy=-1,0,0,1,3,4 | 旧 64 減算に戻す |
| 製品で再描画なし | 有効な偽 FB で bind 引数 0、stage と PHY の前後で番兵不変 | dev->fb_va を常に渡す |
| 観測像で帯保持 | bind 有効、段・PHY の描画後、段が変わらない間の console 更新前後で PPM の上 64 行が一致し、第 1 行は更新。80×26、100×33 | PM_RH_TOP を 0 固定 |
| USB 観測像 | y=63,64,79,80 → cy=-1,0,0,1 | top を 0 固定 |
| 機能無効 | 帯要求 1、FEATURE_KDEBUG=0 で四点とも製品と同じ | 機能条件を除く |

### 固定と実行対象

- tests/support/fixtures/gfx2/ の gfx2_of_pixels.c _start、gfx2_of_session.c protected_rows、gfx2_sdk_display.inc protected_rows、gfx2_video_alloc.c protected_rows は 2 を維持。
- tests/registry.toml の gfx2_of_origin は dest_row を row に変え origin protection で落とす。残す。
- PPC_FBCON_DESIGN R1 の任意 top、R4 の帯採取は維持。R6 の「段印64行不変」と top=0 変異は観測像に限定し、製品は逆にする。
- 指定範囲の registry で R6 専用の登録は確認できない。ppc_of_console は OF 通信試験であり画素の証拠には使わない。
- 実装後は PowerMac の make all を両構成で実施。ppc_fb_band（新設）、gfx2_of_pixels は --mutate 付き。
- 表示・HAL 回帰は gfx2_of_session、gfx2_session_switch、gfx2_video_alloc、gfx2_video_sdk、gfx_provider_boundary、hal_contracts。変更入力を持つ ppc_product_rshell（powermac、tests/registry.toml ppc_product_rshell）も weekly_only に登録されているため PM に週次回帰を依頼する（tests/infra/ci.py weekly_configurations）。
- src_owner、build_sources、include_layers、link_layers、ppc_common_compile、c_dialect、collection_contract と変更入力から選ばれる通常検査を実行。
- 週次の ppc_boot、ppc_boot_74xx、ppc_link_session、ppc_usb_lan、ppc_dma_pool は PM が pc98emu に依頼する既定の回帰。帯の受入には使わない。U62 により実装者は週次専用の検査を回さない。
- この版は設計のみ。ビルド、変異、QEMU、実機の結果は含めない。

## 7. 未決

なし。了承済みの製品からの分離を A で実現する。G4 の観測像は早期停止の切り分け用として併備を推奨する。

## 本線へ伝える

userland/diag/gfx2ext.c は今回変更せず、描画位置 (16,80) を戻すかは本線（gfx-lib2）が判断する。

## 反論

なし。

## 確定 (2026-12-15、sol 第 2 回の条件付き承認、PM が反映)

- rv2-P2 §6 (PPM の同期): 製品・観測像とも、シェルの入力待ちを確かめてから `clear` を送り、先頭のセル行に戻ったプロンプトの既知の字形を `screen.cells` と同時に採った PPM で照合する。起動の文字を待って採る手順は使わない。観測像ではプロンプトが y=64〜79、y=0〜63 は帯。
- rv2-P2 §5–6 (bind の証拠): 機種側の小さな検査は、3 構成とも偽の OF 応答で実の `pm_rh_capture` が成功したことを確かめてから bind する。stage と PHY の直後に、それぞれ画素を照合する。製品では番兵が不変、観測像では帯の画素が変わる。偽の FB の番地だけを渡す形にはしない。
- PM 決定 (検査の分け方、U62): ppc_fb_band は 2 つの構成に分ける。(1) host 構成 (PowerPC の VM は起動しない。プローブは qemu-i386 で実行): 3 条件の機種側 4 点、実 pm_rh_capture → bind → stage・PHY の画素、0→1→0 の再生成。通常の検査として登録し、実装者が --mutate 付きで回す。(2) QEMU 構成 (7400 の製品・観測像の PPM): PowerPC の QEMU の検査なので weekly_only に登録し、実装者は回さない。PM が os32pm 経由で pc98emu に週次 (--mutate 付き) を頼む。

## 実装の取り込みで決めたこと (2026-12-15、PM)

- sol の実装レビューの「中」(FEATURE_EXEC=0 の kboot-core・kboot-link で PPC_RH_BAND を切り替えても ppc_kernel.o が作り直されない) は直さない。build/select.mk が PowerMac で FEATURE_KDEBUG=1 と FEATURE_EXEC=0 の組を止める (「FEATURE_KDEBUG requires FEATURE_EXEC」) ので、exec の無い像では PM_RH_BAND はいつも 0 で、切り替わらない (U71)。
- tests/infra/collection_contract.py の表示の期待の集合に ("ppc_fb_band", "host") を足した (実装者の報告の「設計の欠け」)。
