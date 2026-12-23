# Ra266 の Trident 9682 表示中だけ 82441FX の BWCE を切る

> 出所: ~/os32-tmp/run/tri-bwce/DESIGN.final.md (基点 c6abee987、astra r2、sol と Opus のレビュー、PM 確定、U82)。
> 状態: **現行 (2026-12-20)** — ユーザー決定の案 1。PC-98 の既存後端と配布設定を一緒に変更する。実機 Ra266 で受入済み (main dceb49193: 0x53 は 0x8F→0x8D→0x8F、欠け 0、11,930 us)。

## 1. 根拠と範囲

Ra266 の HW-BASIC 実測 (pc98-pci-wc の REPORT.md) と Intel 290549-001 §3.2.13 による。
0:0.0 は 8086:1237。CPU の UC 連続書きが PCI burst になり、直結の 0:8.0 (1023:9660) は先頭以外を落とす。
ホストブリッヂの DBC (53h) の bit 1 を落とすと、0x8F → 0x8D となり、8・16・32 bit のいずれも欠けがなくなった。
CR39 の両設定で同じ。PEGC は 0x8F でも欠けがなかった。12 月の 0x8F での境目は 40 ns。
640×480 INDEX8 の全画面は 0x8F・80 ns で 22.3 ms、0x8D・0 ns で 11.9 ms。いずれも設計前の測定値。

BWCE はホスト全体に効き、表示中は他の CPU → PCI 書きにも影響し得る。LAN の設定は変えない。
ユーザー決定「PEGCへの影響は同時に書かないので気にしない」に従う。別後端だけの使用では操作せず、98・PEGC・GeForce に渡す時には復元する。
[全経路の設計](TRIDENT_FULL_DESIGN.md) の直接描画に戻す案 3 は実機受入後の別段とし、
sys/dev/video/trident/resources.c の TRI_RAM_FALLBACK_DEFAULT は 1 のままとする。

## 2. 機種層の責務

以下 P は sys/platform/pc98、T は sys/dev/video/trident、S は sys/hal/gfx/sync、F は tests/support/fixtures/gfx2。
P/ra266_bwce.h の ra266_bwce_enter と ra266_bwce_leave は引数・戻り値なし。P/video/route_ra266.c からだけ呼ぶ。
P/ra266_bwce.c は sys/include/io.h のインライン I/O と sys/dev/pci/pci_decode.h の PCI_CFG_*、PCI_VENDOR_INTEL を使う。
FX_DEVICE_ID、FX_DBC、FX_BWCE を機種内で定義し、FX_ID、FX_ROOT_ADDR、FX_DBC_ADDR、FX_DBC_PORT、FX_DBC_SHIFT を導く。
PCI の外部関数・HW-BASIC 探査・生成 import は不要。共通 HAL、PCI 契約、SDK、アプリ、PowerMac の口は増やさない。

## 3. 書く順と戻す順

| 時点 | 処理 |
|---|---|
| 開始 | T/lifecycle.c の mode_enable は tri_mode_set 前の active で初回を判別。trident_route_enable の probe 1 → route_enable 成功 → ra266_bwce_enter → probe 2 → 初回クリア・転送。失敗時は開始せず既存 rc を返す |
| 識別 | irq_save、CF8 に 0x80000000 を outpd、CFC の inpd と 0x12378086 を全 32 bit 比較。不一致なら DBC を選択せず irq_restore |
| 一致 | CF8 に 0x80000050 を outpd、CFC の inpd の上位バイトを取得。bit 1 が 0 なら書かずに終了 |
| 変更 | bit 1 が 1 の場合だけ全 8 bit を静的な saved_dbc に保存し、bit 1 だけ落として CFF へ outp。いずれの経路も irq_restore |
| 継続 | active 中の trident_enter、モード変更、親子の論理停止と再 bind、present、診断、描画では再操作しない |
| 終了 | trident_route_disable の probe 5 → route_disable → d が非 NULL なら ra266_bwce_leave → probe 6。経路の rc を維持 |
| 復元 | saved_dbc が 0 なら I/O なし。それ以外は irq_save、CF8 に DBC の番地を再指定、CFF へ保存バイトを outp、保存値を 0 にして irq_restore |

保存したバイトは必ず非ゼロ。隣の 50〜52h には書かない。P/pci_config.c の pci_config_read32 と同様に割込み禁止区間内で毎回番地を指定する。
T/backend_trident.c の finish が扱う CLIENT 準備失敗、通常終了、緊急の trident_restore98 は T/lifecycle.c の return98 に集まる。
trident_close は disable → restore_lock、trident_leave は逆順を保つ。CUI から再び入ると新たに保存する。

## 4. 配布と診断

assets/gfx/sync.cfg の [pci:1023:*] だけを旧 GAP 80 ns から変更する。既存ディスクの /etc/gfx/sync.cfg も更新する。

```ini
mode=SHADOW  unit=4  method=PLAIN  gap_ns=0  flush=NONE  read_ns=1500  read=SHADOW
```

T/present.c の trident_sync_bind は実デバイス番号を使う。S/sync_cfg.c の gfxsync_cfg_lookup は完全一致優先。
欠落時は S/sync_bind.c の gfxsync_bind の幅 1 PLAIN。別ブリッヂも配布設定は同じで連続書きは未実測。
S/sync_write.c の gfxsync_row_write は幅 4 PLAIN で GAP 用ループを通らない。行端・非整列・矩形・pitch・読みの待ち・RAM 画像・CR39・加速は維持する。

T/trident.h の TRI_WRITE_GAP_DEFAULT_NS は 0u。T/backend_trident.c の trident_backend_prepare で毎回 ns と loops をゼロにする。
present_method は診断用。T/diag/trident_command_test.c の gap_command で設定した比較値は残し、T/present.c の tri_present_clear で bind 設定に戻す。
present_compare は byte、dword_sync、dword_wait、dword_gap の 4 方式。GAP 0 と配布 PLAIN は区別する。
[診断の設計](TRI_CUI_DESIGN.md) に従い、未描画時の precheck は維持する。CUI の tri mode / modes は起動と終了で 1 組、全モードの途中で DBC を触らない。

## 5. 変更の単位

段 A は機種部品・経路・試験をまとめる。build/trident-module.mk の TRIDENT_PARTS (今は sys/conf/modules.mk の `MOD_trident_SRCS`) に追加し汎用規則から除外する。
専用規則と route_ra266.o のヘッダ依存を置き、build/sources/ownership.mk の OWN_COMPILE は pc98。
段 B で配布値・診断初期値・検査・文書を揃える。候補は A と B の両方を含める。

## 6. 受入

実機票 TASK_TRIDENT_DRIVER の「Ra266 BWCE の受入」を tests/registry.toml の ra266_bwce の根拠とする。
F/ra266_bwce.c と F/bwce/io.h は実際の経路とライフサイクルを使い、PCI 操作と経路出力と probe と転送を同じ時系列で照合する。

| 項目 | 照合 | 変異 |
|---|---|---|
| A1 | 最終経路出力 → 0x8D → probe 2 → 初回転送 | 開始を削除 |
| A2 | probe 5 → 最終経路出力 → 元値 → probe 6 を leave と close で確認 | 復元を削除、経路出力前へ移動 |
| A3 | vendor、device がそれぞれ単独で違う時は DBC 選択も書込もゼロ | ID の片側だけを比較する 2 通り |
| A4 | 0x8D は書込ゼロ。再入も 0x8F → 0x8D → 0x8F、各 1 回。隣接バイトと割込み状態を保持 | マスク、復元値固定、lane を変更 |
| A5 | active 再入で root と DBC の選択・読み書き、probe 1・2 の増分ゼロ。連続転送・再 close・CLIENT 準備失敗も確認 | was_active 条件、保存値解除を削除 |
| B1 | 実ファイルと GUI.PKG の 9660 と 9397 は PLAIN/4/0、読み 1500。欠落・完全一致・PEGC・GF を維持 | GAP、80 ns、優先順位、梱包省略 |
| B2 | 診断 GAP 80 の解除で PLAIN/4/0。再初期化で ns と loops は 0 | 解除削除、初期値 80、loops 初期化削除 |

gfx2_handoff_devices は親の論理停止・子・親の再入で 0x8D と累計 1 回、CUI と別装置への交代で 0x8F と累計 2 回を確認する。
gfx2_sync_defaults、gfx2_sync_package、trident_sync、gfx2_trident_draw で段 B を照合する。gfx2_sync_bind の較正用の偽値は維持する。
gfx2_trident_layer、gfx2_candidate_window、gfx2_layer_dac、kdebug_display、gfx2_trident_route、gfx2_layer_park、gfx2_layer_module_inputs も影響確認に含める。
構成別入力を再生成し、登録検査・変更した変異・所属・層を確認する。週次専用は PM が確認する。

### ビルドと予算

make all で通常像と配布物を確認する。通常・R1 の trident.mod は共通の trident.elf から作る。ELF 各節・mod・圧縮像の増分と容量検査を記録する。
通常モジュールと診断は各 1 KiB 以内が目安。画面追加と動的確保はゼロ。検査とビルドの実時間も残す。

### エミュレータと実機

標準 NP21/W は PCI がなく 0:0.0 が全バイト 0xFF (pc98emu、2026-12-20)。PM は表示装置を記録し既存後端の GUI → CUI 回帰を確認する。
DBC の確認はホスト試験と実機 Ra266 で行う。

1. PM が hsync で同じ候補と新設定を配備する。CUI で元値、tri mode / modes の復帰後に再び元値を確認する。
2. Trident GUI の 640×480 INDEX8 の端末で userland/diag/hw/dbc_bwce_*.hwb と同じ HW-BASIC の config 読みで表示中の 0x8D を確認する。
3. `tri gap sweep 0 80 40` と `tri present` を実行する。方式、間隔、bind 設定、各 8 回の min/max/avg_us、rc=0、mismatches=0 を記録する。掃引の 0 ns 平均は 11.9 ms を参考に旧 22.3 ms 未満を目標とする。
4. GUI の窓・端末・スクロール、hello_gfx、gxfull で欠けがなく、各 CUI 復帰で元値に戻ることを確かめる。98 側の画面・入力、PEGC、利用可能な LAN も確認する。
5. 起動、実機の欠け・復元・時間比較と検査ログを候補 SHA に結び付ける。速度と見た目はユーザーが判定し、未実施項目を残す。

## 経緯

- kdebug の DBC 標本・共通ヘッダ・probe 行末の追記は取り消し、実機では HW-BASIC で読む。
- tri present の bound 追加と tri_cui の RAM CLIENT ケースは取り消し、掃引と目視で確認する。
- CF8 の保存復元とその変異は既存 PCI 操作に合わせて取り消した。
- changed は保存バイトで判別できるため取り消した。
- A3 の全 1 ケースは ID 不一致に含まれるため取り消した。
- A4 の再入の表記を DBC の実値 0x8F → 0x8D → 0x8F に訂正した。
