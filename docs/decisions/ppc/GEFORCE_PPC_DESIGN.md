# GeForce のドライバを PowerMac でも使う

> 状態: **現行 (2026-12-30)** — 段 gf-build と gf-words は実装済み。残りは gf-attach と gf-g4。PowerMac での動作は未確認。段の状態は票 TASK_PPC_ALIGN_X86 が持つ。
> 出所: fable の起草、sol と Opus のレビュー、PM の決着。

**今は「ビルドだけ、動作は未確認」。** PowerMac で GeForce が動く事は段 gf-g4 まで言えない (QEMU の PowerMac に GeForce は無い)。

## 0. 前提と範囲

- ユーザーの決定: GeForce は PCI のカードなので PowerMac でも実装の対象。「実証は後でいいのでビルドが通るところから」。「実際に繋ぐ部分はスタブとして用意しておいて」。Trident と 82557 は対象外。
- 決まり: ドライバは 1 本で写しを作らない。機種の `#if` と装置ごとの警告の印を入れない。登録検査・変異は増やさない。[HW3]・[L1]。
- 段の名前: **gf-build** (済み) → **gf-words** (済み) → **gf-attach** → **gf-g4** (§8)。

## 1. 今も守る条件

1. 両機種の `make all` が通り、PowerPC の `geforce.mod` ができる。
2. gf-attach までは、PowerMac で geforce.mod を配らない・読み込まない・装置に触らない (§5)。
3. `git grep -n 'STUB(gf-' -- sys` が §3 の表と一致する。
4. geforce.mod (PowerPC) が 524,288 バイト (tools/module_schema.py) を越えたら、上限も旗も触らずに止めて報告する。

## 2. 今の作り

| 物 | 場所 | 中身 |
|---|---|---|
| 部品の定義 | sys/conf/modules.mk の `MOD_geforce_*` | 両機種で組み、`SHIP := pc98` で配るのは PC-98 だけ。PowerMac では PC-98 の資源のソースを外す |
| 常駐 | PC-98 は sys/conf/features/geforce.mk、PowerMac は build/platform/powermac.mk | 同じ本に機種の側 (sys/platform/ の下) を足す。PowerMac の `FEATURE_GEFORCE` は 0 のまま |
| 口のヘッダ | 両機種の platform_gf.h | ドライバは `gfp_*` だけを呼ぶ。PC-98 は経路の 6 口に今の `pc98_route_*` などを名前で当て、写像の 2 口は sys/platform/pc98/geforce/map.c。PowerMac は §3 の STUB |
| import の表 | tools/prototypes/geforce_imports.def | 両機種で 1 本。機種だけの行に `"on"` を付ける。PowerMac だけの行は末尾 |
| 配る部品の一覧 | build/targets/ppc-powermac.mk の `HD_SHIPPED` | `MOD_<名前>_SHIP` が無いか、今の機種を含む部品。tests/infra/ppc_install_media.py も同じ一覧を引く |

## 3. 機種の口 (U163)

作らない口: 割り込み (GeForce は見回り、U172)。レジスタの窓 (ドライバに `gf_io` の表がある)。DMA の掃き (`arch_dma_flush`)、待ち (`sys_time_now`)、config (`pci_cfg_*`) は今ある物。**画面の表の行と `pm_geforce_load` は置かない — gf-attach で行と同時に置く** (利用者に見える gfxmode の名前が増えるため)。

### 置く関数 (PowerMac の側、全部 STUB。成功を返さない)

| 関数 | 置くファイル | 呼び手 | 今の戻り | 書く段 |
|---|---|---|---|---|
| `int gfp_route_to_card(void)` | sys/platform/powermac/geforce_port.c | 今ある: backend_geforce.c | -1 | gf-attach |
| `int gfp_route_to_host(void)` | 同上 | 今ある: backend_geforce.c、geforce_module.c | -1 | gf-attach |
| `int gfp_route_check(void)` | 同上 | 今ある: backend_geforce.c | -1 | gf-attach |
| `int gfp_route_select_host(void)` | 同上 | 今ある: geforce_body.c | -1 | gf-attach |
| `void gfp_console_safe(int on)` | 同上 | 今ある: backend_geforce.c | 何もしない | gf-attach |
| `int gfp_route_safe(void)` (弱い宣言) | 同上 | 今ある: geforce_module.c | 0 (安全でない) | gf-attach |
| `int gf_production_identify(struct gf_production_resources *)` | sys/platform/powermac/geforce/resources.c (核だけ) | 今ある: geforce_platform.c `geforce_collect` | 出力を 0 で埋めて -1 | gf-attach |
| `int gfp_map(u32 phys, u32 bytes, volatile u8 **va)` | geforce_port.c | 今ある: instmem_map.c `production_map`、geforce_platform.c `geforce_map` (戻った仮想番地を devinit.c・backend_geforce.c・gf_direct.c が使う) | -1、何も写さない | gf-attach |
| `int gfp_unmap(volatile u8 *va, u32 bytes)` | 同上 | 今ある: instmem_map.c `production_unmap` | -1 | gf-attach |
| `int pm_geforce_reserve(int pref)` | 同上 | gf-attach: sys/platform/powermac/display_provider.c `display_provider_boot_reserve` (PC-98 の gfx_surfaces.c と同じ役目: collect → select → map) | -1、何も読まない・書かない | gf-attach |

- 各関数のすぐ上に `/* STUB(gf-attach): <する事> */`。`pm_geforce_reserve` の呼び手は gf-attach で付く。
- `gfp_route_safe` は番地を見る使い方 (`!gfp_route_safe || …`) なので PowerMac でも `__attribute__((weak))` で宣言する。

### 語と番地の書き方 (gf-words の結果。gf-attach でも守る)

- カードは LE。レジスタ・面・push の語は LE の口 (`mmio_rd32_le` ほか) で読み書きする。push は「値の語」を LE で書き、IFC は転送元のバイトの列の順を保つ。
- 装置の番地は `gfp_map` が返した仮想番地を控えて使う。物理番地をそのまま指さない。描くたびに写し直さない。
- push は PUT の前に未送出の分を、中継領域 (accel_transfer.c) は DMA の向きに合わせて掃く (`arch_dma_flush`)。
- PC-98 の sys/platform/pc98/geforce/map.c は、起動時にページ表を作り、予約の後は台帳で確かめた範囲だけ開閉する。
- PC-98 でも生成物が変わった。Ra266 の実機は未確認。

## 4. 組み方で残る決まり

- 口のヘッダは 1 行に 1 宣言 (import の生成器は行頭の記号だけ拾う)。contracts の 15 本に口を足さない (部品の値が変わる)。
- import を足す時は、今ある行の順を変えず末尾に足す。写しの def は作らない。
- 警告の旗は両機種で同じ (build/config.mk の `KERNEL_CFLAGS`)。PowerPC は `-Werror`。装置ごとに緩めない。

## 5. 読み込まない・触らない

PowerMac の画面の表に行が無いので `geforce_module_load` を呼ぶ道が無い。`geforce_collect` を呼ぶ者も無く、`gf_production_identify` は config も読まない。gf-attach で、行・`pm_geforce_load`・`pm_geforce_reserve` の呼び手・`MOD_geforce_SHIP` の powermac を同時に足して、この状態を解く。

リンクの証拠が要る時は、別の出力の置き場で `KB_KEEP_RESET` に `-Wl,--undefined=geforce_module_load -Wl,--undefined=geforce_collect -Wl,--undefined=geforce_map -Wl,--undefined=geforce_boot_reserve` を渡して核をリンクし、未解決 0 を見る (製品の旗に入れない)。

## 6. 大きさ

gf-words の時点の geforce.mod: PowerPC 441,364 バイト、PC-98 285,632 バイト。上限はファイル 524,288・メモリ上 786,432・再配置 16,384 件。越えたら止めて報告する (上げる・`--gc-sections`・-Os は PM が決める)。

## 7. 回す検査 (今ある物だけ)

両機種の `make all`。build_sources (`--gate weekly` で PowerMac も)・include_layers・link_layers・c_dialect・ppc_install_media・collection_contract の表。import の生成器を触る時は、kdebug・hwdev・sqlite の生成物が PC-98 で変わらない事。

## 8. 残りの段

| 段 | 何をするか | PC-98 の生成物 | 行 / ファイル |
|---|---|---|---|
| gf-attach | §3 の STUB 10 を埋める。画面の表の行と `pm_geforce_load` を置く。`MOD_geforce_SHIP` に powermac を足す | 変わらない | 約 300 / 約 10 (見積もり) |
| gf-g4 | G4 の実機で受入。カードが決まってから | — | — |

## 9. 未決

- PowerMac の番地の地図 (BAR1 の 256 MiB の置き場)。gf-attach の前に決める。
