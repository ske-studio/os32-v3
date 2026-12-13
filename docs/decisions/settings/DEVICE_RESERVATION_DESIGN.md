# 任意デバイス予約 broker — 改訂の確定設計

> 出所: ~/os32-tmp/run/devres-design/DESIGN.final.md (astra 起草 r1〜r2、Opus レビュー 2 回、確定の直しは PM)。
> 状態: **現行 (2026-11-04)** — 確定設計。段の状態は票が持つ。ユーザー決定 (2026-11-04): §9 の未決 1 は「直接の init を残す」(推奨どおり)。


## r1→r2 の変更
- ID1: CUI 単独 activation を唯一のユーザー未決とし、直接 init 維持を推奨。
- ID2: GF owner 取得 helper を統一し、固定値依存の本体・試験を担当表に追加。
- ID3: 20B region による部品 ABI 変更、16B 案との比較、PM 一括生成・再ビルドを明記。
- ID4: PM 決定として BARLEN 上限を予約幅に採用し、width_basis を追加。
- ID5: RAM のオンライン化抑止・起動停止案を削除し、衝突候補だけ除外。
- ID6: PM 決定として HWDEV consumer 結線・E_OWNER・FAILED 保持を削除。
- ID7: 同じ handle の acquire を冪等化し、正常 CUI 復帰時の release と再入を明記。
- ID8: PM 決定として選択装置だけ BB を確保し、非選択は MMIO 予約のみ。
- ID9: 試験を対応実装の取り込み条件に統合し、C1 も --mutate を必須化。
- ID10: PM 決定として Ra266 の構成別 CUI 起動・GUI 往復を受入と繰延表へ追加。
- ID11: PM 決定として resource 上限32、RAW と検証済みは別 slot。
- ID12: ファイル段ごとの像増分予算を割り当て。

- 作成: 2026-11-04 / GPT-6 ベースの Codex（正確なモデル ID は環境から確認不能）。状態: 実装提案。
- 前提: PC-9821、シングルタスク・協調切替、整数演算、GNU11、kstring、番地定数の三層管理、P2V/V2P。[C1]〜[D3] を維持。
- U6/X4 の承認済み事項を採用。T1/T2 の作り直し、9801 互換、新しい DMA、hot-unplug、exec 再配置は対象外。
- 調査は指定範囲の静的読取りのみ。ビルド・試験・NP21/W・実機操作は未実施。r2 の再確認はレビュー指摘の file:line と該当節のみ。その他の根拠は r1 を継承。

## 1. 実物の確認

| # | 旧票との食い違い / 実物の根拠 | 改訂での扱い |
|---|---|---|
| 1 | 「owner・複数範囲 transaction なし」に対し `sys/kern/mm/pgalloc_resource.inc` に `ledger_reserve_set` が存在 | T1 完了部分を再利用。旧 `pgalloc_device_reserve` / `sys_device_reserve_core` は現行実体にない |
| 2 | 固定配置 snapshot の追加要求に対し `sys/kern/mm/pgalloc_resource.inc` は区間台帳と L2 owner を照合済み | 別 broker 台帳を重複作成しない |
| 3 | GUI で初回予約に対し `sys/platform/pc98/kernel.c` は `gfx_boot_reserve` → `exec_init` | 起動時予約を維持、残りは装置集合と公開の原子性 |
| 4 | 後発 PEGC BB 未解決に対し `sys/hal/gfx/gfx_core_surface.inc` は BOOT owner で上端から取得し freeze | BB を MMIO transaction に混ぜず既存 RAM/SURFACE 経路を使う |
| 5 | GUI=0/希望値のみなら予約0に対し `sys/hal/gfx/gfx_core_surface.inc` は希望候補を起動時予約 | GUI=0 でも実在資源を予約、probe/enable は表示 activation 境界へ（CUI 単独は §9） |
| 6 | PEGC と Xe10 を別 owner で拒否する旧案に対し `sys/hal/gfx/gfx_core_surface.inc` は共有 GFX owner の一括集合 | 固定表示の重なる窓は明示した同一予約グループ、利用権は排他 |
| 7 | PEGC-alt 未使用に対し `sys/hal/gfx/gfx_core_surface.inc` は別名窓も登録 | 現行 identify 条件下の alt を落とさない。無条件な別名推定はしない |
| 8 | 「資源レコード込み失敗不変」に対し `sys/hal/gfx/gfx_core_surface.inc` と `geforce_platform.c` は add が先に可視化 | 新 transaction で資源登録・owner 新設まで同時 commit |
| 9 | 初回は PEGC/Xe10 のみに対し `sys/dev/video/geforce/geforce_platform.c` の `reserve()` に GF の全 BAR 予約・部分写像がある | GF 部品を移植し直さず broker に接続。`gfx_core_surface.inc` の候補排他は実在装置の排他に使わない |
| 10 | 面の隔離が未実装という旧受入に対し `sys/kern/mm/pgalloc.h` に SURFACE・世代・lease_count・release がある | T2 の面/lease を使用し、予約範囲を USER に直接公開しない |

- 表の略記 `geforce_platform.c` は `sys/dev/video/geforce/geforce_platform.c`、`gfx_core_surface.inc` は `gfx/` 配下。
- `sys/dev/pci/pci.c` は BAR を読むだけ。`sys/platform/pc98/pci_resources.c` の RAW は幅未確定で権限ではない。
- `test_device_reservation.py (旧版 6c8990917e0d)` に第二 span、exact retry、部分一致、永久保持等の試験が既存。合格を今回確認した意味ではない。
- 指定 `docs/decisions/realhw/HWDEV_CORE_API.md` は存在せず、同名ファイルも検索で見つからなかった。
- 現行 `docs/decisions/MEMMAP_V3.md` に D33 本文・§6 T1 はない。アーカイブは未参照。U6/X4 は票冒頭のみを根拠とする。
- HWDEV の現行制約は `DEVICE_STATES.md:14,29-32`：表示所有中・未分類は claim 拒否、GF の BM 禁止は維持。

## 2. 部品境界と正典

| 部品 | 持つ状態 / 責務 | 持たないもの |
|---|---|---|
| pgalloc / T1 台帳 | DEVICE owner、資源、正規化区間、L1/L2、会計、原子的予約 | PCI I/O、表示の選択、probe |
| PCI | BDF/ID/revision/BAR の読取りと資源の検証用照合 | 表示 owner、汎用の BAR sizing 書込み |
| pc98 資源 adapter | 固定窓の由来、PCI 資源の検証済み幅との結合 | 生 BAR からの幅推測 |
| kernel broker | boot 世代、予約 handle、表示 gate、準備/有効状態、直列調停 | module 内の関数ポインタの永久保存 |
| gfx | handle 経由の表示 gate、既存 SURFACE/lease、装置別停止 | MMIO 永久 owner の回収 |
| GeForce 部品 | 現行 identify/prepare/stop、必要 map 範囲、描画状態 | GFX 全装置の予約 owner、予約の解除 |

内部ヘッダ `include/device_reservation.h` の契約案（公開 SDK/KAPI には追加しない）:
```c
/* PFN は半開。4GiB end は 0x100000。物理 byte の加算は u64 で検査。 */
typedef u32 devres_handle; /* boot 中に再利用しない slot+1、0 は無効 */
struct devres_request {
    u32 device_key, group_key, count;
    const struct ledger_resource *resources; /* 検証済み・map は全て空 */
    const u8 *width_basis; /* 各資源の EXACT / BARLEN_UPPER。adapter が設定 */
};
struct devres_view {
    u32 owner, count, boot_gen, state;
    u32 rid[DEVRES_MAX_DEVICE_RES];
};
int devres_boot_commit(const struct devres_request *req, devres_handle *out);
int devres_view(devres_handle h, struct devres_view *out);
int devres_acquire(devres_handle h); /* 表示 gate のみ。同一 h は冪等 */
int devres_release(devres_handle h); /* 表示利用権のみ */
int devres_revalidate(devres_handle h); /* 表示 activation 境界の読取り */
int devres_owner_for_resource(u32 rid, u32 *out); /* 唯一の DEVICE owner 取得 helper */
```

- `DEVRES_MAX_DEVICE_RES=6`（PCI type 0 の BAR 数）、固定表示グループは現行4窓。ROM・I/O BAR の権限を足さない。
- `device_key` は bus種別+BDF、固定装置は定数 ID。`group_key` は kernel が決定し caller の任意共有指定を認めない。
- PEGC/Xe10 の既存重複だけを固定表示グループにまとめ、集合を起動時に一度作る。PCI の Trident/Cirrus/GF は各 BDF の DEVICE owner。
- 固定窓と PCI BAR が同じ装置を指す場合は adapter が既知の対応を明示し同一 group に統合。不明な重複は E_CONFLICT。
- owner helper は C1 が commit 済み handle の rid→owner を引き、未登録は E_STATE・出力不変。GF context に rid を保持し、WC/native/platform/kselftest は同 helper で比較する（定数 GFX や単なる DEVICE 型一致で代用しない）。部品からは PM 管理の内部 import を経由。
- 全装置の表示出力/低位固定表示資源は単一の利用 gate。内蔵装置を取り外した扱いにせず、非選択装置の予約も残す。

## 3. 残りの transaction：登録・予約・公開

```c
/* sys/kern/mm/pgalloc.h に追加。戻り値は DEVRES_*、既存 1/0 API の ABI は保つ。 */
int ledger_device_commit(u32 group_key,
    const struct ledger_resource *records, u32 n,
    u32 *owner_out, u32 *rids_out);
/* PCI は保存 g_pci ではなく現在の config を読み直す。0=一致。 */
int pci_resource_match(const struct ledger_resource *saved);
```

1. 起動専用 gate は ONLINE、master CR3、live AS=0、exec 初期化前、通常文脈、非再入を要求。`paging_boot_context()` だけに依存しない。
2. request を private scratch にコピー。kernel adapter 由来の evidence と boot 世代、BDF/ID/revision/BAR種別・raw値・幅を検査。
3. byte 範囲を外向きにページ丸めし overflow を検査。予約は decode 全体、map は確認した必要範囲だけ。RAW/PROBE_UNVERIFIED は拒否。
4. IRQ を保存禁止し、owner 空き・資源空き・区間空き・handle 空きを全て事前確認。**PM 決定（ID11）**: resource 上限32、診断 RAW と検証済み資源は別 slot、置換しない。
5. `ledger_reserve_set` の検証/正規化部分を内部 helper に抽出し、未公開の資源 view に対して実行。固定区間/L2との衝突・完全一致条件は維持。
6. 全資源を常に decode 全域の span に変換。既存核の「decode 内の部分 span も可」を broker の予約要求には許さない。
7. 失敗し得る操作が終わってから owner、資源 slot、区間、eligible、会計を commit。broker は外側でIRQ排他を保持して呼び、事前確保した未公開slotを成功後に失敗なく公開、最後に out を書く。
8. 失敗時は資源・owner・bitmap・会計・handle・出力・IF 不変。既存診断カウンタだけは増加可。I/O/map は0。
9. 同一 boot/device/group・同一資源集合の再要求は既存 rid を返す。並び替えは正規化、部分一致・増設・BAR変更は拒否。
10. `ledger_resource_add` →失敗時に資源を消す疑似 rollback は使わない。既存 add は RAW 診断等に残し本経路から外す。

- `ledger_device_commit` は `sys/kern/mm/pgalloc_resource.inc` 内で既存静的状態を操作し、sys.c に旧 broker を復活させない。
- RAW は現行の起動収集順のまま保持。RAW約8+GF3+固定4+Trident3=18を32枠に収め、超過は E_CAPACITY。診断 RAW を予約権限に数えない。
- 内蔵 PCI GPU は選択に関係なく読取り識別。検証済み decode は全て予約する。未知幅は予約済みと表示せず E_UNVERIFIED。
- **PM 決定（ID4）**: Trident は `BARLEN_DESIGN.md:22-25` の保守的上限を予約幅に使う。1023:9660/rev=d3/endpoint/BAR0〜2/attr=0 と BIOS 非重複配置・再割当てなしの条件を adapter が確認。
- 基準の BAR0/1/2 は各4MiB/64KiB/8MiB。根拠は `sys/dev/video/geforce/diag/gfinit_resources.c`、`gfinit_resources/bars.inc:26-28`。正確な SIZING と呼ばず width_basis=BARLEN_UPPER を handle と再要求照合用 scratch に保持する。
- 実行中の sizing（全1書込み）は追加しない。既存 RAM 割当との重なりは E_CONFLICT で当該候補を外すだけ。RAM オンライン化の巻戻し・起動停止は追加しない。

## 4. owner・寿命・表示利用の解除

| 資源 | owner / 寿命 | 解除の順 |
|---|---|---|
| PCI/固定 decode | DEVICE / boot 全体 | 解放 API なし。map失敗・probe失敗・MODULE回収でも残す |
| PEGC/GF RAM CLIENT | 現行 BOOT→既存移譲先 / SURFACE寿命 | 公開停止→lease終了→surface_release→許可された RAM 回収 |
| MODULE のコード/作業 RAM | MODULE / load〜停止 | callback解除→実行終了確認→既存 reclaim |
| 表示利用権 | broker の active handle / 操作期間 | 新規lease停止→既存lease終了→装置停止→release |

- **PM 決定（ID6）**: HWDEV の acquire/release 結線は外す。既存 `hwdev_claim`（`sys/dev/hwdev/owner.h`）と `hwdev_owner_state=DISPLAY` の拒否を維持。E_OWNER・broker の FAILED 保持は追加しない。
- broker の状態は RESERVED/MAPPED/READY/ACTIVE、表示 gate は空または一つの handle。同じ h の acquire は成功無操作、別 h は E_BUSY。正常 CUI 復帰で release し、次回 GUI で再取得する。
- release は lease 終了・既存停止処理の完了後のみ。未完了なら既存停止経路に従い gate を保持する。MMIO/写像と再利用 BB は保持し、二重 release は E_STATE。
```c
acquire(h): if (active == h) return 0; if (active) return E_BUSY; active = h; return 0;
activate(h): if (state[h] == ACTIVE) return 0; acquire(h); /* 失敗なら戻る */
             revalidate_map_probe_enable(h); /* 失敗時は既存停止後 release、面は非公開 */
             publish_ready(h); state[h] = ACTIVE;
to_cui(h):   end_leases_and_stop(h); /* 完了時だけ */ state[h] = READY; release(h);
```

## 5. 起動・exec/BB・mapping・公開順

```c
/* 新 gfx/device_activation.c の内部入口。boot で用意した handle のみ。 */
int gfx_device_activate(devres_handle h);
/* GF adapter は既存 reserve callback の内側を置換する。 */
/* gf_production_identify -> devres_boot_commit -> view.owner/rid を保存 */
/* identify callback -> devres_revalidate; stop callback -> 既存 stop */
```

- 起動: RAM地図確定→PCI読取り→検証済み資源 commit→必要PT/写像準備→BB/SURFACE記述→arena freeze→exec_init。
- `paging_init/pgalloc_init` は PCI 取込み（`sys/platform/pc98/pci_resources.c`）より先。予約時に使用中 RAM と衝突した候補は E_CONFLICT で外す。
- GUI=0 も識別・予約・選択装置の BB 準備までは同じ。CUI 起動だけでは probe/enable しない。希望値は BB と activation の選択に使い、MMIO 収集から非選択装置を外さない。
- `gfx_prepare_backend` の起動時 PEGC probe（`sys/hal/gfx/gfx_core.c`、`sys/platform/pc98/kernel.c`）は表示 activation gate へ移す。起動は表示同期を変更しない read-only prepare のみ。
- GUI=1 と CUI→GUI は同一 master/live AS=0・exec不在境界。CUI 描画アプリの既存直接 probe/init（`sys/hal/gfx/gfx_core.c`）は §9 の唯一の未決。推奨案では起動済み予約/map/BB を使い既存 gfx_init 境界で同じ表示 gate に入り、exec不在条件は GUI 経路にだけ課す。
- exec arena 全域を禁止しない。実際の FIXED/STAGING/BB/live allocation を T1 で拒否。BB は既存 top-down、未公開失敗時だけ RAM を返す。
- map は supervisor RW/UC を基本とし、GF の既存 WC 条件・同期は `gf_wc.c` に任せる。broker に新 WC 制御を作らない。
- map対象全体の既存PTE属性を事前検査。RAM identity alias は既存 paging の cache/TLB 同期経路でのみ変更し、単なるPTE置換で済ませない。
- 複数 map 後半失敗は成功済み supervisor map を保持し、実際に成功した範囲だけ `ledger_resource_set_map` に記録。候補の面は非公開、完了済み段階までの状態を記録して E_PREPARE を返す。
- 既存PTEを無条件に0へ戻さない。永久予約のため安全な部分写像は boot 終了まで保持可。BAR2 の予約済みPT/非present運用も維持。
- 表示 activation gate（CUI は §9）: acquire→ID/BAR/世代を現在値で再照合→必要map完了確認→probe→enable→READY面の公開→gshell AS作成。
- 再照合で差があれば書込み0、E_CHANGED、予約差替え0。装置を探し直して別BDFへ結び替えない。
- 起動時の SURFACE 記述と USER 貸出可能状態を区別。T2 の unready/generation を用いて準備途中の面を query/lease させない。
- CLIENT のみ既存 USER lease、DISPLAY は通常のアプリに非公開。既存の明示的表示権限経路を無条件な USER 化で置換しない。
- 再initは同じ handle/rid/BB を使用し、lease中の共有PTを supervisor 属性で塗り直さない。AS側map失敗なら既存launch abortへ。

## 6. 誤りコードと大きさ

| 内部戻り値（成功0、負数は以下の順に -1〜-9） | 意味 / 呼出側 |
|---|---|
| E_INVAL / E_CTX | 範囲・型・引数不正 / 起動・GUI境界違反。出力不変 |
| E_UNVERIFIED / E_CHANGED | 幅の証拠不足 / 装置再照合不一致。probe/enable禁止 |
| E_CAPACITY / E_CONFLICT | 台帳・owner・handle満杯 / 固定配置・他owner・RAM使用中衝突 |
| E_BUSY | 別表示 handle が利用中・lease残存。状態を維持 |
| E_STATE / E_PREPARE | 部分一致・順序違反 / map・BB・probe・enable失敗。後者は段名を診断 |

- 下位既存1/0 APIは維持。新helperは失敗分岐でコードを確定し、曖昧な0を事後の再走査で分類しない。
- **PM 決定（ID11）**: owner64維持、resource16→32、region48→64、handle8、1装置6資源。3 GPU×6 BAR+固定4=22資源を収容。
- resource32に合わせ `ledger_region.res_mask` を u16→u32、commitのu16 castも除去、シフトを32bit unsignedに統一。31番を試験、32以上は拒否。
- region は20B案を採用。span_set を他フィールドへビット詰めして16Bを保つ案は追加の符号化・全アクセス修正が必要で、res_mask拡幅による部品契約変更も残るため不採用。20B案の追加RAMは64件で256B。
- 表を無制限に増やさないが上限を物理限界と称しない。超過は原子的 E_CAPACITY、実構成が超える時に予算込みで拡張する。

| 項目 | 増分の設計予算（実測ではない） |
|---|---|
| kernel text/rodata | broker/PCI照合/結線で約8〜16KiB、既存コード移設は二重計上しない。圧縮像への増分は未測定 |
| 台帳 RAM | 資源 +512B。regionを16→20Bに変更して64×20−48×16=512B（現行 `sys/kern/mm/pgalloc.c` は16B、実装時sizeofを固定） |
| broker常駐 | handle8×64B=512B、width_basis は8×6=48Bをhandle予算内に含む。資源/正規化scratch・計画領域は約2〜4KiB。増分総計は約4〜6KiB |
| PT RAM | 実際にmapする異なる4MiB帯の数×4KiB。decode全域をmapしない。新broker自体は常駐PTを増やさない |
| BB RAM | **PM 決定（ID8）**: 選択装置の分だけ（PEGC または GF client 300KiB）、PC98 fallbackは現行サイズ。非選択は MMIO 予約だけ |
| 永久MMIOの番地帯 | GF定数は16+256+16=288MiB（`sys/dev/video/geforce/production.h`）。描画mapはBAR0と300KiB等の既存必要部のみ |
| 固定表示の番地帯 | PEGC512KiB、alt512KiB、Xe10 bank32KiBとlinear4MiB。bankはPEGC内なのでunionは最大5MiB |
| 共存時 | 上記unionにTrident/PCI Cirrusの検証済みdecodeを加算。Trident基準上限の合計は12MiB+64KiB、他窓とのunionで計算する。通信帯域の消費ではなく番地占有 |

## 7. ファイル別変更・実装段の所有

各行を「1ファイル＝1段＝1実装者」の発注単位とする。日数は各0.5〜1日、複数行を同時担当しても他段のファイルは触らない。
各段の持ち主は段IDと同名の実装者。試験ファイルも別担当とし、依存実装と同時に取り込む。予算はtext/rodataの上限KiB（0はhost/文書/配置のみ）。

> 注: 今の main への埋め直し (2026-12-13) が優先する。

| 段/持ち主 | 新規/変更ファイル | 機能・概算行数 | 依存 / 並列 | 像KiB |
|---|---|---|---|---|
| A1 | 新 `include/device_reservation.h` | 契約 95 | 最初 | 0 |
| A2 | 変更 `sys/kern/mm/pgalloc.h` | API・容量・mask 45 | A1後 | 0 |
| A3 | 変更 `sys/kern/mm/pgalloc_resource.inc` | private view・commit 220 | A2後、B1並列、F1と取込 | 3 |
| A4 | 変更 `sys/kern/mm/pgalloc.c` | sizeof 15 | A2後 | 0 |
| B1 | 新 `drivers/pci/pci_resource_match.c` | 現在config照合 100 | A1後、A3並列 | 1.5 |
| B2 | 変更 `sys/dev/pci/pci.h` | 宣言 8 | B1統合前 | 0 |
| B3 | 変更 `sys/platform/pc98/pci_resources.c` | BARLEN・width_basis 120 | A3/B1後 | 1.5 |
| C1 | 新 `kernel/device_reservation.c` | gate・handle・owner helper 260 | A3/B1後、F2のbroker試験と取込 | 3 |
| C2 | 変更 `sys/hal/gfx/gfx_core_surface.inc` | 固定group・選択BB 130 | C1後、D1並列、G1と取込 | 1.5 |
| C3 | 新 `gfx/device_activation.c` | 表示gate・再入 150 | C1後、F2のactivation試験と取込 | 2 |
| C4 | 変更 `sys/hal/gfx/gfx_core.c` | prepare/直接init結線 65 | C2/C3後、ID1決定を反映 | 0.5 |
| D1 | 変更 `sys/dev/video/geforce/geforce_platform.c` | broker・rid/helper 100 | C1後、C2並列 | 0.75 |
| D2 | 変更 `sys/dev/video/geforce/geforce_module.c` | publish/停止 45 | D1/C3後、F2のGF試験と取込 | 0.5 |
| D3 | 変更 `sys/dev/video/geforce/gf_wc.c` | `eligible()` owner helper 15 | D1後、G2と取込 | 0.25 |
| D4 | 変更 `sys/dev/video/geforce/native.c` | `reserved()` owner helperのみ 15 | C1後、G4と取込、claim結線なし | 0.25 |
| D5 | 変更 `sys/platform/pc98/kdebug/kselftest/gfx_ledger.inc` | `gfx_dev_covers()` rid/helper 20 | C1後 | 0.25 |
| E1 | 変更 `sys/platform/pc98/kernel.c` | 起動・gate 35 | 部品完成後、直列 | 0.5 |
| F1 | 変更 `test_device_reservation.py (旧版 6c8990917e0d)` | 原子性・容量・変異 180 | A3と一括 | 0 |
| F2 | 新 `tests/hal/device_activation.py` | C1/C3/D2のtrace・変異 260 | 同一担当が依存段ごと追記 | 0 |
| G1 | 変更 `gfx_boot_host.c (旧版 0247e48edfdd)` | `host_reserve()` owner/選択BB 35 | C2と一括 | 0 |
| G2 | 変更 `gf_wc_host.c (旧版 951dc9c6bd20)` | `setup()` BDF別owner・他owner拒否の変異 25 | D3と一括 | 0 |
| G3 | 変更 `lease_host.c (旧版 1c6d561f328a)` | `_start()` owner fixture 15 | A3と一括 | 0 |
| G4 | 変更 `gf_production_host.c (旧版 9030065fac80)` | `prod_reset()` owner fixture/native経路・誤rid拒否 30 | D1/D4と一括 | 0 |
| G5 | 変更 `access_walk_host.c (旧版 bae3a0bb2923)` | `host_start()` owner fixture 20 | A3と一括 | 0 |
| P1/PM | 変更 `docs/tasks/DEFERRED_TESTS.md` | Ra266受入行 5 | E1統合時 | 0 |

- 上限合計15.5KiB（kernel+部品+kdebugの合計で保守的に計上）、§6の8〜16KiB内。共有登録の増分もこの枠内、圧縮像・常駐RAMは統合時実測。
- 共有登録 `build/*.mk`、module imports/context、試験登録、文書入口は PM 統合ブランチのみが所有。各実装者は追加行案を提出、PM がファイルごとに段を割り当てる（PARALLEL_BRANCHES §2）。
- KAPI/SDK ABI は不変だが **部品 ABI は変更**。`sys/dev/hwdev/generated/hwdev_contract.h` の16B/offset12/2B契約を20B/u32へ更新。`tools/hwdev_layout.json` と `sys/platform/pc98/kdebug/generated/kdebug_imports.json` を含む関連生成物は PM が全変更のmerge後に一回生成する（同§2）。部品とkdebugを同一契約で再ビルドし、旧像と混在させない。

## 8. 受入→試験・変異と検査順

| 受入 | host / ゲスト / 実機の確認 | 変異1件 |
|---|---|---|
| T1 全件原子性 | host: 第二span衝突、owner/resource/region/handle満杯で全state/out/IF比較、map/I/O=0 | 資源slotだけ先commitにして検出 |
| T1 exact retry | host: 同集合並替えで不変、同owner部分一致/追加/他owner一致は拒否 | mine==n条件を除去 |
| T2 範囲と容量 | host: 4GiB端、丸め衝突、管理外、fixed/workspace/BB/live割当、rid31と32 | res_maskをu16へ戻す |
| T2 寿命 | host: map/probe失敗後・module回収後の予約保持、free/markで復活なし | DEVICE回収拒否を除去 |
| T3 順序 | host trace: commit→map→照合→probe→enable→公開→AS、途中失敗の部分map保持 | probeをmap前に移す |
| T3 再照合 | host: BAR/ID/revision/boot世代変更で書込み0、GF callback経由も確認 | 現在configでなく保存g_pciを読む |
| T4 共存 | host: 内蔵2台+GF、非選択も予約、固定重複groupは一回、PCI重複は拒否 | GF選択で内蔵収集をskip |
| T4 GUI境界 | host＋ゲスト: GUI=0の起動だけは予約ありprobe0、GUI往復/単独アプリ（§9決定に追随）/再init、BB/USER/PCD維持 | unready確認を外す |
| T4 表示gate | host: 同一h acquireは冪等、別hは拒否、release→再acquire成功。HWDEV DISPLAY拒否は既存回帰だけ | 正常CUI復帰のreleaseを除去 |
| T5 回帰 | host: `test_physmem.py`・`test_pgalloc_range.py`・`test_pgalloc_model.py`・`test_highram_stage.py`・`test_paging_bounds.py`・`test_boot_splash_native.py`＋T1/T2/SURFACE関連選択検査、ゲスト: CUI/GUI/abort/ネスト/隔離 | 表示面を通常CLIENTとして貸す |
| 実機資源 | host: BARLEN条件・上限とwidth_basis、RAW別slotの18資源構成、GF選択でPEGC BB無し | width_basisをRAWへ変更 |
| 実機表示 | **PM 決定（ID10）**: Ra266+液晶でPEGC/Cirrus/GF各選択のCUI cold boot・GUI往復。カメラで同期/桁ズレ、シリアルでprobe順を確認 | hostでPEGC probeを起動へ戻す |

- 実装各段: 対象像ビルド→`make -k check-changed BASE=<基点> MUTATE=0`→変更試験`--mutate`→旧手順（b6e510adf475 の記録）。A1/A2は利用側hostコンパイルで契約を確認。
- A/B契約確定後に並列段、C/D完了後Eを直列結線。A3+F1、C1+F2初版、C3/D2+F2追記は一括取り込み、各段で対応host試験と --mutate が通るまで取り込まない。PM統合時に全体検査・ABI再ビルド・像予算確認、ゲスト/実機は直列。
- 実機実施は後日。P1で DEFERRED_TESTS に「Ra266+液晶／PEGC・Cirrus・GF選択別／CUI起動・GUI往復／カメラ+シリアル証跡／未実施」を一行登録する。今回リポジトリには書かない。
- 今回は設計書のみ作成し、上記検査は一切実行していない。未実施の実機受入とmissing文書は合格扱いしない。

## 9. ユーザー決定

- **ユーザー決定 (2026-11-04、ID1)**: CUI 単独の描画アプリの activation は、現在の直接 init を残す (推奨どおり)。
- 理由: GUI=0・GFX=cirrus/pegc の既存アプリが PC98 に落ちる退化を防ぐ。CUI 起動だけでは probe/enable せず、描画要求時に既存 gfx_init から表示 gate を呼ぶ。
- 影響: boot 済みの予約/map/選択BB を再利用し、CUI 描画経路でも再照合と公開順を守る。禁止案を選ぶ場合だけ PC98 fallback を受入に明記する。

反論: 0件。

## 確定 (2026-11-04、claude-opus-5-5 の第 2 回、PM が反映)
- N1: §7 の表の C2 の組に `test_gfx_boot.py (旧版 4cd97ce216a6)` の変異の目印 (`ledger_reserve_set(LEDGER_OWNER_GFX, sp, n)` の行を core.index で探す) の追従を足す。C2 がその行を書き換えるなら、同じ段で目印を新しい行に直す。
- N2: PM 決定 — 固定表示 group (PEGC/Xe10) の owner は今の `LEDGER_OWNER_GFX` (固定 7 番、sys/kern/mm/pgalloc.c) のまま。`ledger_device_commit` は新しい owner を作らない。`test_ledger.py (旧版 46df7ecfc53d)` と `device_reservation_stage_host.c` は変えない。BDF ごとの DEVICE owner は GF など PCI の増設装置だけ。
- N3: PM 決定 — Trident の上限の計算 (`sys/dev/video/geforce/gfinit_resources/bounds.inc`、隣の BAR の番地から実行時に縮める) は B3 の中で共有のファイル (`drivers/pci/pci_barlen.c`/`.h`、製品のカーネルに入る) へ移し、kdebug はそれを引く。計算の正典は 1 つ。B3 の触るファイルに bounds.inc と kdebug のビルドの入力を足す。
- N4: `devres_request.width_basis[]` は置かない。`struct ledger_resource` の既存の width_basis の欄を使い、enum に `LEDGER_WB_BARLEN_UPPER` を足して `pgalloc_resource.inc` の照合で受け入れる (A2/A3)。
- N5: CUI 単独アプリが表示 gate を acquire した後の release は、`to_cui` に加えて exec の後始末 (正常終了・abort・longjmp の共通の出口) に 1 行置く。同じ h なら冪等。
- ID11: §6 の「追加 RAM 256B」は「16B のまま 64 件にした場合との差」、表の「64×20−48×16=512B」は「今の 48×16B との差」。

## 今の main への埋め直し (2026-12-13)

> 出所: ~/os32-tmp/run/devres-refit/DESIGN.final.md (astra 起草 r1〜r2・final、sol のレビュー 2 回)

基点は main `b617dc086cc3d1827090037431f954385897e604`。§7 の段 ID を保ち、旧パス・呼出先・試験の指定を以下で読み替える。§9 ID1 と末尾 N1〜N5 を優先する。以下の「詳細」は `docs/decisions/gui/GFX_LIB2_D3_DESIGN.md` 〜 `GFX_LIB2_D8_DESIGN.md`（各末尾の補正を含む）を指す。段の進捗は各票に残す。静的読取りのみ。検査名に「案」と付けた物は未登録で、受入の記述は実施結果ではない。

### 取り込みの分け方

- 執筆は A1 の定数案を共有して A2〜A4 と B1+B2 を並行可。B1 の手元のコンパイルには A2 の幅 6 入りヘッダを使う。
- main へは ① A1 と契約試験 → ② A2+A3+A4 と台帳試験・生成物・組の更新 → ③ B1+B2 と登録・試験。②単独で像を成立させ、③の先行着地はしない。②の生成作業は gfx 側の更新と直列。ここまでで現役の予約経路は切り替えない。
- B3 と C 以降は全て gfx-lib2 の R1 の後に、その時の main で設計し直す。詳細3〜8・M2・R1 が変更中の経路に今回の宣言を合わせ込まない。

### §7 の段別対応

表中の MM は `sys/kern/mm/`、PC は `sys/platform/pc98/`、HAL は `sys/hal/gfx/`、GF は `sys/dev/video/geforce/`。新規としたファイル以外は基点にある。複数ファイルの行は §7 の担当を分割し、共有登録・生成は PM がまとめる。

|段|取り込み順|実体と変更点|
|---|---|---|
|A1|①|新 `sys/include/device_reservation.h`。共通の内部定数だけ。|
|A2|②|MM `pgalloc.h`。既存の struct、番号、上限を下記のとおり変更。|
|A3|②|MM `pgalloc_resource.inc`。既存 `ledger_reserve_set` の検証を共有し `ledger_device_commit` を新設。未公開の資源・owner も含めて検証。旧 API の 1/0 は維持。|
|A4|②|MM `pgalloc.c（ledger_owners・init_core）`。実配列と sizeof の表明。固定 owner 初期化は維持。|
|B1|③|新 `sys/dev/pci/pci_resource_match.c`。下記の現在値照合。既存 `pci_bind_match.c` は driver 選択用。|
|B2|③|`sys/include/pci_contract.h` に前方宣言と原型。`sys/dev/pci/pci.h` は既にこれを include。共通 C1 から私有 pci.h を読まない。|

### A1 の発注案

新ヘッダは include guard と `types.h`、次の内部定数だけ。A2/A3 と B1 が使う範囲に絞る。§2 の handle、request、view、状態、後段専用の戻り値と関数は C で設計する。公開 ABI は変えない。

```c
#define DEVRES_MAX_DEVICE_RES 6U
#define DEVRES_DEVICE_PCI(bdf) (0x10000U | (u32)(u16)(bdf))
#define DEVRES_GROUP_FIXED 1U
#define DEVRES_GROUP_PCI(bdf) (0x20000U | (u32)(u16)(bdf))
enum devres_result {
    DEVRES_OK = 0, DEVRES_E_INVAL = -1, DEVRES_E_CTX = -2,
    DEVRES_E_UNVERIFIED = -3, DEVRES_E_CHANGED = -4,
    DEVRES_E_CAPACITY = -5, DEVRES_E_CONFLICT = -6,
    DEVRES_E_STATE = -8
};
```

- PCI の device_key は u16 BDF 全体（0:0.0 を含む）から作る。通常の group は同 BDF の PCI group。固定群は FIXED。group は kernel が決め、外から任意の共有指定を受けない。対応表で同一装置・対象 BAR と固定窓の対応が既知で、現在の識別と範囲・幅の証拠が一致する場合だけ PCI の device_key と記録を保って固定 owner 7 の初回集合にまとめる。別 owner の追加予約は禁止。単に番地が合うだけでは共有不可。未確認 alias は候補外、未知の重複要求は E_CONFLICT。合流後も 6 件を越せば E_CAPACITY、分割しない。
- view は照会時に、予約済み集合と対象の必要 map の被覆を台帳から、BB 等の準備完了を既存 provider から、利用中かを表示 gate から導く。部分 map で必要範囲を満たさなければ RESERVED、必要 map 完了で MAPPED、対象の準備完了で READY、利用中は ACTIVE。共有群の別候補の準備を流用しない。broker に準備フラグ・別の所有表・参照数を足さない。boot_gen は新規確定時の初回値 1 のみを既存 u8 欄に置き、再要求・切替で増やさない。診断 RAW と旧経路は変更しない。N4 の幅は資源欄のみ。

### A2 の発注案と取り込み単位

MM `pgalloc.h` の既存マクロに合わせる。§3 の戻り値は A1 の定数。A1 から pgalloc.h への依存はない。

```c
#define LEDGER_MAX_REGIONS 64
#define LEDGER_MAX_RESOURCES 32
#define LEDGER_WB_BARLEN_UPPER 6
struct ledger_region {
    u32 first, end;
    u8 type, owner, cache, flags;
    u32 res_mask;
    u8 span_set, pad;
};
int ledger_device_commit(u32 group_key,
    const struct ledger_resource *records, u32 n,
    u32 *owner_out, u32 *rids_out);
```

- 既存 1〜5 の番号は不変。32B の `ledger_resource` は u32 の raw_bar、decode_first/end、map_first/end、u16 の bdf/vendor/device、u8 の bus/revision/bar/width_basis/boot_gen/pad。width_basis は offset 29。拡張は値のみ。owner64、固定 GFX=7、spans16、surfaces16、動的 maps64 は据置き。region は align 4、20B、mask@12 幅4、span_set@16、pad@17、末尾は自然 padding。配列の差は +512B と +512B。A4 で 16B 表明を 20B に更新する。

#### A3 の登録と A4 の表明

- 新 commit は内部の解決済み group と検証済み記録を受ける。NULL・0件・map 非空・不正 group/不一致 BDF・空/逆順/上限超の PFN 半開区間は E_INVAL。6 件超は E_CAPACITY。固定群は LEDGER_BUS_FIXED/LEDGER_BUS_CBUS と上記で kernel が合流を認めた PCI のみ。旧 API から共有指定はできない。§3 の起動文脈違反は E_CTX。本人・exec 前・非再入の確認と handle 公開は後段の caller 契約。A3 自身は irq_save 後に initialized、online、paging_boot_context() に加え kctx_irq_depth と kctx_exc_depth がともに 0 かを確認し、違反は E_CTX、全出口で IF 復元。pgalloc_owner.inc（ledger_note） の停止を伴う文脈診断は旧 reserve 入口に残し、共有 helper から呼ばない。
- 入力順に private scratch へコピーし、A3 が各 scratch の boot_gen を 1 に揃える。初回も空き選定前に入力内の同一 PCI BDF/BAR の重複は E_STATE。固定窓は decode 範囲と由来（bus・BDF・ID・revision・bar・raw）で識別し、同一窓の重複も E_STATE。全 decode を MMIO span にする。再要求と既存予約の判定を済ませてから未使用 owner（固定は既存 7）、空き rid を先に選び、未公開レコードも引ける内部 helper にpgalloc_resource.inc（ledger_reserve_set）の正規化・衝突判定を切り出す。DEVICE owner の初期化は pgalloc_owner.inc（ledger_owner_new） 以下に合わせる。u8 id を BDF の検索に使わず、既存 DEVICE 区間の mask → 資源の完全な BDF から DEVRES_DEVICE_PCI を作って照合する。RAW や既存 USB の slot は再利用しない。
- 資源の既存 pad を内部の由来印に使い、旧 add の格納時に 0、新 commit の scratch で 1 とする。新規経路の群は owner 7 なら FIXED、それ以外は記録の BDF の PCI group。入力 PCI と同じ BDF が旧予約（owner 7 の GF・USB 等）または別 group にあれば BAR・範囲が異なっても E_STATE。新 commit 済みの同一 group の再要求は空き検査より先に全件突合。bus・BDF・ID・revision・bar・raw・decode・幅・初回世代（入力 0 も scratch の 1 で比較）を順不同で一対一照合し、後付け map は比較外。完全一致なら owner と入力順の既存 rid を返す。同一群の部分・追加・変更・重複は E_STATE。他の固定区間や L2 との衝突は E_CONFLICT。空き owner・資源・正規化後区間の不足は E_CAPACITY。全検証後だけ owner・資源・区間・eligible・会計を反映し、最後に owner_out と n 個の rids_out を書く。失敗時は §3 の全不変、I/O・map なし。旧 add の巻戻し方式を使わない。

|入口|幅の扱い|
|---|---|
|旧 ledger_resource_add|従来の 1〜5。4/5 は診断のみ。6 は拒否。|
|旧 ledger_reserve_set|1/2/3 のみ。既登録の 6 も拒否。部分 span、RAM、1/0 の契約を維持。|
|新 ledger_device_commit|1/2/3 に加え、N3 検証済み PCI Trident 1023:9660 rev d3、BAR0〜2、属性 0 の MMIO だけ 6。4/5・未知値・対象外の 6 は E_UNVERIFIED。N3 の証拠を作る本番 caller は B3 まで置かない。|
|ledger_device_map_prepare|1/2/3 と新 commit 済みの上記 6 のみ。既存の owner・DEVICE・UC・rid bit・区間と当該 decode 内の条件を map/unmap とも維持。6 を登録する口にはしない。|

- A3 は pgalloc_resource.inc（ledger_reserve_set）の res_mask 代入時の u16 cast を除去。rid < 32 を確認してから 1UL << rid。接触・重複の同種区間は OR する。静的 map・動的 map・pgalloc_surface.inc と paging.c の参照で bit31 を保持。D3 再設計の制約として GF gf_wc.c（eligible） の WC は BAR1 の先頭から GEFORCE_WC_BYTES だけ。当該 rid の bit と decode 全被覆を要求し、併合先の余分な長さを数えない。隣接だけなら複数 bit 可、他 decode が WC に重なる場合は拒否。BDF・raw・owner・永久 UC・既存の map 長・surface・arch 条件を維持。今回 WC の実装は触らない。
- **単独取り込み不可**。A2＋A4＋A3＋下記の台帳試験 と PM の ABI 更新を同一候補で扱う。現行 `sys/kern/exec/appslot.c` の `ownership_mapping_management_within_16k` は両配列を合算する。変更後の台帳4表は 1536+1280+1024+768=4608B、AppSlot と addrspace に残るのは 11776B。表明を外さず両像で確認する。
- `tools/hwdev_layout.json` は欄名一覧で、現行のまま全欄がある。数値を手書きしない。`build/kdebug.mk` の `tools/gen_hwdev_contract.py`・`tools/gen_kdebug_imports.py` と `sys/dev/hwdev/hwdev_imports.def`・`sys/kern/module/kdebug_imports.def` を基に、PM が同一候補から `sys/dev/hwdev/generated/hwdev_{contract.h,layout.txt,imports.json}` 等と PC `kdebug/generated/kdebug_imports.json` 等を再生成・照合。現行 contract は 5208 行以下に 16/12/2/14 を固定。GF の既存 `geforce_resource_lookup` import で足りる所は再利用。後段の helper 追加も生成元から。部品・kdebug・kernel の異版混在禁止。

- ②の受入は PC-98・PowerMac とも appslot.c（AppSlot の STATIC_ASSERT） の 16 KiB 表明と A4 の sizeof を通し、像の増分を §7 と照合。HWDEV は layout の 20/12/4/16 と HWDEV_LAYOUT_CRC・HWDEV_CONTRACT_CRC を生成元から再現。kdebug の import hash は構造体内部だけでは変化を保証しない（tools/gen_kdebug_imports.py（abi_hash））。
- PC-98 は同じ kernel から kdebug・GF・HWDEV 等の部品を再ビルドし pair を付け直して一組で配布。GF（geforce_module.c（geforce_module_load））と kdebug（sys/kern/kdebug/kdebug_module.c（kdebug_load））を各々、新同士で受理、新 kernel＋旧部品と旧 kernel＋新部品で登録前に拒否すること。各実ヘッダを相手 kernel の本番 loader policy で判定し、ABI 欄等の差で先に MODULE_ABI_MISMATCH となる例と、他欄一致・有効な pair のみ違う例（module_image.c（module_image_header） の MODULE_PAIR_MISMATCH）を別に採点。block_module_pairs は CD/LAN 用で代用不可。
- HWDEV は通常・R1 各々で build/hwdev.mk（hwdev_pair.h） の vmkernel.lz4 と kdebug.bin から生成した hwdev_pair.h を hwdev_main.c（manifest） の manifest と照合。hwdev_module.c（hwdev_start・hwdev_module_load） で kernel pair・core image CRC、manifest と core API と生成契約の layout/contract CRC の一致を確認し、各単独差は MODULE_ABI_MISMATCH。

### B1・B2 の発注案

B2 は `sys/include/pci_contract.h` に次を置く。宣言の有効範囲は B1 採用構成（build/select.mk の x86-pc98 かつ FEATURE_PC98_DEVICES=1）とその host 試験に限る。選択時だけ定義する HAVE_PCI_RESOURCE_MATCH（新設、host 試験も同じ定義）で B2 と後段の呼出を囲む。B1 は `sys/dev/pci/pci_resource_match.c` で `pci.h`、`device_reservation.h`、`../../kern/mm/pgalloc.h` を読み、同じ型で定義する。A1 後、A2 の値 6 と同じヘッダでコンパイルする。C1 の実体や A3 のリンクは不要。

```c
#ifdef HAVE_PCI_RESOURCE_MATCH
struct ledger_resource;
int pci_resource_match(const struct ledger_resource *saved);
#endif
```

1. 入力は次の順で最初の拒否を返し config 読出し 0。① NULL、bus≠LEDGER_BUS_PCI、bar≧PCI_CFG_BAR_COUNT、vendor==PCI_VENDOR_NONE → E_INVAL。② decode_first≧decode_end または end>0x100000 → E_INVAL。③ raw は MEM32 または BAR0〜4 の MEM64 下位、MEM_ADDR_MASK 部分が非零で先頭 PFN が decode_first と一致すること。それ以外は E_INVAL。④ 幅 1/2/3 または上表の Trident 条件に合う 6 以外は E_UNVERIFIED。N3 の長さ検証は B1 の外。宣言 sys/include/pci_contract.h（pci_cfg_read32）、復号 sys/dev/pci/pci_decode.c（pci_bar_kind・pci_header_layout・pci_extract8）。
2. bdf から bus=bdf>>8、dev=(bdf>>3)&31、fn=bdf&7。同じ BDF だけを `pci_cfg_read32` で読む。`PCI_CFG_VENDOR_ID` の下位16/上位16、`PCI_CFG_REVISION_ID` の下位8、`PCI_CFG_CACHE_LINE` の header byte（`pci_extract8` と `PCI_CFG_HEADER_TYPE`）を照合。`pci_header_layout` で multifunction bit を除き Type 0 に限定。不在・不一致・非 endpoint は E_CHANGED、BAR を読まない。
3. `PCI_CFG_BAR0 + i * PCI_CFG_BAR_STRIDE` を 0 から対象まで読む。`pci_bar_kind` で先行 MEM64 の上位を飛ばし、対象が上位になっていたら E_CHANGED。対象 raw は属性・prefetch 込み全32 bit 一致、MEM64 は次の DWORD も 0 が必要。違えば E_CHANGED、全一致だけ 0。bridge の窓、ROM、BAR5 の次を読まない。保存レコードは変更しない。現在の revision は列挙の RAW が置く 0 を証拠にしない。
4. 長さは config の base 再読だけでは分からない。B1 は同じ装置・同じ BAR の照合まで。C1 は boot_gen と集合全体、B3/装置側は根拠・長さ・隣接窓等を検証し、再照合時にも依存する値を確認する。特に上限を縮めた隣の移動は対象 raw 一致だけで通さない。GF の追加識別条件も残す。失敗時は probe・装置書込み・再割当て・map を行わない。`pci_get`、`pci_bar_get` のキャッシュだけで現在値を代用しない。config 読出しに伴う既存のアドレス選択は許し、config data 書込み・sizing・列挙やり直しは 0。
5. PM 登録案は `sys/conf/features/pc98-devices.mk` の C_FEATURES に B1 を追加し、同じ選択条件で kernel の C コンパイルに -DHAVE_PCI_RESOURCE_MATCH を渡し、`build/sources/order.mk` の PC98 PCI 群へ反映。`build/sources/ownership.mk` の既存 sys/dev/pci（pci）と OWN_COMPILE_SET の C_SELECTED（pc98）で扱う。共通ヘッダは sys/include の区分、既存 pci_contract の OWN_CONTRACT を維持。PowerMac の共通 PCI 走査や userland も引く pci_decode.c に混ぜない。共通 C1 の PCI 呼出を含める構成には必ず B1 も含める。

### A1・A2・B1 の host 受入と変異案

3 件とも ID をファイルの幹とし、`tests/system/<id>.py` → `tests/support/kselftest_host.py` の host_check → `tests/support/fixtures/kselftest/<id>.c` の main。既存 `dma_pool_bounds` 同様に freestanding GNU11、-m32、qemu-i386。`tests/support/fixtures/install_replace/start.S` と `tests/support/fixtures/fm_control/check.h` の観測を使う。A1/A2 の宣言試験は追加のリンク対象なし。未実装関数の型は `__builtin_types_compatible_p(__typeof__(&関数), 期待する関数ポインタ型)` で調べる。値と配置は独立した期待値を main で比較し、変異ごとに固有の失敗文を出す。

|検査 id 案|合格条件|登録変異 id 案 → 検出する差|
|---|---|---|
|`devres_contract` (A1)|単独二重 include、上限6、成功と負7値（-7 は後段用に空ける）、BDF 0・ffff の device と通常 group、固定 group の値と区別。|devres_short_set 6→5、devres_group_alias PCI group を装置タグに、devres_conflict_code 衝突を容量と同値に。|
|`devres_ledger_layout` (A2)|A1 と pgalloc.h を同時 include。新原型と既存型、上限、番号、全 offset と幅を照合。rid 0 と31 の OR が 0x80000001UL。未定義の 32 bit shift を試験に書かない。| `devres_mask16` u16 に戻す、`devres_resource16` 16 枠に戻す、`devres_raw_as_upper` 6 を 4 にする。実際の rid32 拒否・旧 cast 復活・RAW/PROBE 許可の変異は ②の実台帳試験 に置く。|
|`pci_resource_match` (B1+B2)|実 B1 と `sys/dev/pci/pci_decode.c` をリンク。fixture が `pci_cfg_read32` に BDF/offset 別の値と読出し記録を提供。書込み口と保存列挙口は呼出しを数えて失敗にする。下記を照合。| `pci_saved_bar` 現在 raw の代わりに saved を使う、`pci_skip_rev` revision 不問、`pci_attr_mask` 属性を捨てる、`pci_skip_high` 上位不問、`pci_wrong_fn` fn を 0 に固定、`pci_accept_raw` RAW を通す。|

B1 の正例は非零 bus/dev/fn、multifunction の endpoint、MEM32 の BAR0・5、prefetch、MEM64 の BAR4/5、最終 PFN end=0x100000。保存側と偽キャッシュを固定して現在値だけを一項ずつ変更する。不在、vendor、device、revision、header、base、属性だけ、先行 BAR の 64 化、上位非零を E_CHANGED として区別。NULL、固定 bus、BAR6、64 の BAR5、I/O、空 decode、RAW・PROBE も個別に踏む。戻り値、入力不変、読んだ BDF と許可レジスタ、書込み 0 を採点。NP21/W での PCI 実機照合は代替できない。

PM は `tests/registry.toml` に各 [[check]] を system/L2、linux-x86-cross、x86 の pc98、needs=[]、gates=["push","main"] で登録する案。spec は `docs/decisions/settings/DEVICE_RESERVATION_DESIGN.md` の本節、sources は実装・宣言・fixture・補助スクリプト・推移的な入力を含め、expect/limits と x86_seconds は実測を踏まえて記す。mutations は pc98 の after_build で製品側を一件ずつ変え、対応する失敗文で RED を確認。実装時は `python3 -B -m tests.infra.ci run --check <id> --mutate`、変更入力の登録検査、src_owner・build_sources・include_layers・link_layers、共通変更の ppc_common_compile、対象の make all を最終変更後に行う。A2 単独の host 成功を像の合格に数えない。

- PC pci_resources.c（ledger_resource_import_pci） 同形の RAW（有効 MEM32、first=end）は E_INVAL。同じ保存値の end だけ正長にした RAW は E_UNVERIFIED で pci_accept_raw を検出。非空 PROBE も E_UNVERIFIED。全て config 読出し 0。6 は該当 Trident の一致例と他機・BAR3 の拒否を置く。 有効な MEM32 raw の先頭 PFN と decode_first だけが不一致の例、end=0x100001 の例は各 E_INVAL。対象 Trident の幅 6 で raw に prefetch bit だけを足した例は E_UNVERIFIED。3 例とも config 読出し 0。
- ②で devres_ledger_layout とは別 ID の devres_ledger_commit を上記と同じ条件で登録し、tests/system/devres_ledger_commit.py の host_check("devres_ledger_commit", ...) から tests/support/fixtures/kselftest/devres_ledger_commit.c の main を単独起動する。pgalloc_pin.c と同様に実 pgalloc.c を取り込み pgalloc_host_fixture.h を使う。旧 add の 4/5 成功・6 失敗、旧 reserve の 1〜3 成功・4〜6 失敗、新 commit の対象限定・再要求・固定 7・同下位8 bit の別 BDF、rid 0+31 の併合、rid32 拒否、幅 6 の静的 map（ledger_resource_set_map）と動的 map/unmap（ledger_device_map_prepare 経由）それぞれの decode 内成功と隣への越境拒否を採点。初回の同一 BDF/BAR 二重入力、旧 GF・USB または別 group と同じ BDF で非重複の別 BAR は各 E_STATE。世代 0・map 空の初回入力を並べ替え、空き枯渇後・map 後付け後とも同じ owner と入力順の既存 rid を返し世代 1 を保つこと。IRQ・例外深さを個別に非零にして停止せず E_CTX。初回重複を含む各拒否、第二 span 衝突、各表満杯、4GiB 端、IF・出力・台帳・会計不変を確認。旧口で 6 許可、RAW/PROBE 許可、u16 cast、rid 上限比較の誤り、早期公開を各一変異にする。後段の F1/G3/G5 全体の代替にはしない。

### 段別の既存検査と fixture

基点の tests/registry.toml の sources・config_sources に対象ファイルを直接含む ID を構成別に列挙。両機種の行は両方で実施。生成元を変更しない場合の関連回帰も下に補う。実装時にはディレクトリ指定・追加登録を含む変更入力の選択も行う。

|段・入力|構成|既存 ID|
|---|---|---|
|① A1 新ヘッダ|pc98|直接登録なし。新 devres_contract と下記共通検査。|
|② A2|x86 pc98|gfx2_enum_bounds, gfx2_present_retry, gfx2_gf_flip, gfx2_quiesce, gfx2_modeset_failure, gfx2_scan_pool, gfx2_gf_connector, gfx2_gf_modes|
|② A2|x86 pc98|gfx2_gf_home, gfx2_gf_palette, gfx2_lost, pc98_loop_mount, pc98_loop_mount_regress, input_exec_command, pc98_present_measure, appslot_policy|
|② A2|x86 pc98|wm_ime_guard, unicode_lookup, gfx2_video_order, gfx2_planar_reserve, gfx2_planar_parent, gfx2_planar_budget, gfx2_planar_landing, gfx2_endpoint_restore|
|② A2|x86 pc98|gfx2_candidate_window, gfx2_packed_lease, gfx2_candidate_generation, gfx2_packed_prefix, gfx2_layer_completion, gfx2_mpeg_prefix, gfx2_reserved_status, gfx2_layer_revoke|
|② A2|x86 pc98|gfx2_layer_dac, gfx2_layer_deadline, gfx2_layer_issue, gfx2_mpeg_wait, gfx2_layer_park, gfx2_layer_module_inputs, gfx2_session_switch, gfx2_pc98_bind|
|② A2|x86 pc98|gfx2_plan_actual, gfx2_pc98_pixels, gfx2_pc98_window, gfx2_packed_core, gfx2_gf_recover, gfx2_gf_pll, gfx2_gf_detach, gfx2_cirrus_draw|
|② A2|x86 pc98|gfx2_pegc_draw, gfx2_trident_draw, gfx2_gf_transfer, gfx2_gf_display, gfx2_gf_route, gfx2_gf_preflight, gfx2_overlap_save|
|② A2|x86 pc98 + ppc powermac|install_replace, gfx2_video_alloc, gfx2_draw_abi, gfx2_gx_extended, gfx2_gx_band, gfx2_gx_queue, gfx2_draw_backing, gfx2_packed_sw|
|② A2|x86 pc98 + ppc powermac|gfx2_pixel_ops, gfx2_ext2d_entry, gfx2_composite, gfx2_masked_rop, gfx2_transfer_edges|
|② A2|ppc powermac|gfx2_of_pixels, gfx2_of_session|
|② A3/A4|x86 pc98|gfx2_pin, gfx2_pin_limit, gfx2_video_order|
|② A3（pgalloc_resource.inc 等の config_sources）・③ B1/B2|x86 pc98 + ppc link-sh|c_dialect|
|②③ 共通変更|ppc core,link,sh,link-sh,powermac,neg1|ppc_media_build（全登録構成）|
|② 生成関連|x86 pc98|fm_probe, irq12_delivery, pcm_boot_order, pcm_route, gfx2_layer_module_inputs, gfx2_gf_detach|
|③ B2|x86 pc98|gfx2_layer_module_inputs, gfx2_gf_detach, gfx2_trident_draw|
|③ B1 登録|x86 pc98|gfx2_final_i1, gfx2_final_i2, gfx2_final_i3, gf_display_data|
|共通の所有区分|host local|collection_contract_regress, src_owner|
|共通の所有区分|x86 pc98 + ppc core,link,sh,link-sh,powermac,neg1|build_sources|
|共通の所有区分|x86 pc98 + ppc core,powermac|include_layers, link_layers|

- 全段で src_owner・build_sources・include_layers・link_layers は上表の全登録構成、ppc_common_compile は powermac。共通の変更は pc98 と powermac の make all。①は既存 fixture の型変更なし。
- ② tests/support/fixtures/gfx2/ の pgalloc_pin.c（通常と limit）、gfx2_video_order.c・gfx2_backing.c と共用 pgalloc_host_fixture.h は実 pgalloc の配列・初期化と新 include を追従。pgalloc_resource.inc と A1 の推移入力を登録に反映する。gfx2_trident_draw.c（ledger_regions・_start） は配列長マクロ・指定初期化を維持し、新配置で bit 0 を確認。bit31 は新しい台帳試験で扱う。単なるヘッダ利用者に不要な stub を足さない。
- ②③ gfx2_layer_module_inputs は C fixture なし。3部品の生成依存を保ち、gfx2_gf_detach.c と gfx2_trident_draw.c（gfx2_pc98_base.inc、trident_device_fake.c/.h）を再コンパイルする。③は契約ヘッダの宣言追加だけで既存の偽 PCI から B1 を呼ばない。B1 の config 偽実装は新 fixture 専用。②の pair 試験には新旧の実ヘッダを用意し、block_module_pairs の block_modules/header.c は変更しない。

### gfx-lib2 の R1 後にその時の main で再設計する項目

**B3 も R1 後に再設計する。** 現在の sys/dev/video/trident/resources.c（decodes・trident_boot_reserve） は map と公開する decode_bytes/mapped_bytes に固定長を使う。N3 の幅だけを先に縮めると両者が食い違う。下表は現行制約と再設計の判定材料。B1 単独で隣の移動は検出できない。

|Trident|N3 の上限|現行固定 VA と必要 map 長|
|---|---|---|
|BAR0|4 MiB|MEM_TRIDENT_LFB_VA、4 MiB|
|BAR1|64 KiB|MEM_TRIDENT_REGS_VA、TRI_REG_MAPPED_BYTES = 64 KiB|
|BAR2|8 MiB|現行 map なし。N3 では予約のみ。|

N3・ID4 の共有計算を予約・再照合・kdebug で揃える。既存 VA 条件不成立、必要長未満、測定長が上限超、配置不明は候補外とする案。対象 raw 不変で隣だけ動く拒否試験と、公開長・実 map の一致を再設計に含める。USB 先行、RAW 別枠、GF の既存検証を保つ。

以下は論点と観測先だけ。C1〜C4・D1〜D5・E1・F1/F2・G1〜G5・P1 の関数、呼出順、取り込み単位はこの稿では確定しない。

|対象|R1 後に解くこと|
|---|---|
|C1/C2/C3・F2|PC gfx_selector.c（gfx_probe_backend・display_provider_select） の選択中・非選択登録時の probe より前に候補と h をどう対応させるか。未準備、init 失敗後の fallback、旧機停止後の受渡し。|
|C3/C4|HAL gfx_core.c（gfx_kapi_claim・enter_display） の AppSlot claim と物理 gate の確定・取消順。初回失敗で owner を残さず、再入失敗で本人の既存 grant を失わない条件。|
|C3/C4・F2|HAL v2/backend_reg.c（gfx2_adapter_activate） と gfx_core_shutdown.inc（shutdown_display） の旧 stop 失敗・新 ACTIVE の両立。旧停止確認・旧 h 解除・新 h 取得の順と、安全な 98 テキスト復帰と標準4面の描画取得の区別。旧 h 保持中に別 grant を開く変異。|
|C4/F2・N5|sys/kern/exec/exec_finish.inc（exec_exit_dependencies・exec_teardown_app・exec_reclaim_child・exec_notify_owned・exec_finish）。終了本人の旧 h、対象外でも 0 の停止結果、子の回収完了・shell_service_retire 後の判定点。exec_notify_owned だけでは親復元・WM 通知と前後する。未取得終了、親復元、unmap 失敗、held AS、旧 shutdown と最終 release の関係。|
|D2/E1|PC kernel.c（platform_boot_services）、GF geforce_body.c（geforce_module_init）、devinit.c（gf_production_prepare）。ロード・登録と PCI Command/MMIO に触る prepare、初回 gate と BM 解除の境界。冷 GUI=0 の装置書込み 0 と ID1 の CUI 初回直接描画を同じ fixture で観測。|
|C2/C3/E1|PC video/backend_pegc.c（pegc_probe・pegc_prepare）。起動時識別と初回 prepare の境界、起動時同期の記録点・24 kHz 判定。GUI=0 → PEGC 直接描画 → CUI の同期復帰。|
|詳細3〜6・8、M2・F2/D2|SHARED S-O-1〜4 の停止・保有結果を gfx2_session_switch と F2 で照合。詳細5 §2.2 の HW layer 停止失敗時の device_res 残留と詳細8 の終了各例を分ける。gfx2_packed_lease・gfx2_owner_release、GF 正常復帰 gfx2_gf_route、熱停止の安全判定 gfx2_gf_stop、detach 拒否 gfx2_gf_detach を区別。HWDEV_DISPLAY の拒否を維持（sys/dev/hwdev/owner.h（hwdev_owner_state・hwdev_claim））。|
|詳細7 §2.1・SHARED S-R-1|能力照会は slot 360 の ACTIVE adapter のみ。MMIO 予約とは独立。実行 slot 359 は 8 が INVAL、32〜42 の正長は NOSYS。gfx2_reserved_status で回帰。|
|D1/D3〜D5・G1〜G5・P1|固定 7 と PCI の全候補・容量、GF 両構成の範囲・WC、kselftest の所有照合、lease と USER 境界、実機 ID10 の観測を再配分する。|

別途、GFX2-TRI-SELECT-CLOSE は docs/tasks/DEFERRED_TESTS.md（GFX2-TRI-SELECT-CLOSE） の決定どおり Trident 段 E 再開時または R1 前に configure 失敗を fixture で注入する。詳細3 D-d 追記の gfx2_gf_route 停止失敗変異とは別の受入で、R1 後まで延期しない。

### 未決と推奨

現時点でユーザー判断は不要。容量と像増分は未測定。②で既定予算を超えた場合は PM が内訳と配置見直し案を提示する。公開 rc・復帰画面・確定方針・予算の変更が必要になった場合にユーザー判断へ上げる。今回は設計稿のみで、ビルド・検査・起動は未実施。

反論なし。

### 確定 (2026-12-13、sol の第 2 回の条件 8 点を astra が反映)

- P1-1 A3 初回の BAR・固定窓重複を空き選定前に拒否し、台帳・出力不変を試す。
- P1-2 A3 旧予約・別群との同一 BDF を非重複 BAR でも E_STATE とした。
- P2-1 A3 scratch の世代を 1 に揃え、満杯時と map 後の再要求を試す。
- P2-2 A3 IRQ・例外時の E_CTX、旧入口の停止診断、後段 caller の責任を分けた。
- P2-3 ② 実台帳試験を別 ID で起動し、幅 6 の静的・動的経路を別々に採点する。
- P2-4 ② GF/kdebug の ABI・pair 判定と HWDEV の組・CRC 照合を明記した。
- P2-5 ③ B1 の PFN 不一致・上限超・幅 6 の prefetch 拒否と読出し 0 を追加した。
- P2-6 ②③ config_sources と検査構成を補い、B2 宣言を B1 の採用条件に揃えた。

- 確定 (ユーザー決定 2026-12-13、案 B) PowerMac は ledger_resources を ppc_kapi_table を含む COMMON の後、__ledger_fixed_start までの BSS の空きに置く。
  両機種の上限は region 64・resource 32 のままとし、像の物理上限と guard は変更しない。
