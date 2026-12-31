# GeForce のドライバを PowerMac でも使う

> 状態: **現行 (2026-12-30)** — 段 gf-build・gf-words・gf-attach は実装済み。gf-g4 は止めている (§9)。PowerMac での動作は未確認。段の状態は票 TASK_PPC_ALIGN_X86 が持つ。
> 出所: fable の起草、sol と Opus のレビュー、PM の決着。

**今は「つないであるが、動作は未確認」。** QEMU の PowerMac に GeForce は無く、手元の G4 にはこのカードの BAR が入らない (§9)。PowerMac には geforce.mod を配っていない。

## 0. 前提と範囲

- ユーザーの決定: GeForce は PCI のカードなので PowerMac でも実装の対象。「実証は後でいいのでビルドが通るところから」。「実際に繋ぐ部分はスタブとして用意しておいて」。Trident と 82557 は対象外。
- 決まり: ドライバは 1 本で写しを作らない。機種の `#if` と装置ごとの警告の印を入れない。登録検査・変異は増やさない。[HW3]・[L1]。
- 段の名前: **gf-build** (済み) → **gf-words** (済み) → **gf-attach** (済み) → **gf-g4** (§8)。

## 1. 今も守る条件

1. 両機種の `make all` が通り、PowerPC の `geforce.mod` ができる。
2. PowerMac で geforce.mod は配らない。試せる機械が見つかるまで (DECISIONS U187。`MOD_geforce_SHIP := pc98`)。配る時はこの 1 行を変える。HDD とインストール CD が約 430 KB 増える。
3. カードが無い・選ばれていない PowerMac では、config 空間も番地も台帳も触らない。
4. geforce.mod (PowerPC) が 524,288 バイト (tools/module_schema.py) を越えたら、上限も旗も触らずに止めて報告する。

## 2. 今の作り

| 物 | 場所 | 中身 |
|---|---|---|
| 部品の定義 | sys/conf/modules.mk の `MOD_geforce_*` | 両機種で組み、`SHIP := pc98` で配るのは PC-98 だけ。PowerMac では PC-98 の資源のソースを外す |
| 常駐 | PC-98 は sys/conf/features/geforce.mk、PowerMac は build/platform/powermac.mk | 同じ本に機種の側 (sys/platform/ の下) を足す。PowerMac の `FEATURE_GEFORCE` は 0 のまま |
| 口のヘッダ | 両機種の platform_gf.h | ドライバは `gfp_*` だけを呼ぶ。PC-98 は経路の 6 口に今の `pc98_route_*` などを名前で当て、写像の 2 口は sys/platform/pc98/geforce/map.c。PowerMac は全部 sys/platform/powermac/geforce_port.c |
| 画面の表の行 | sys/include/geforce_provider.inc の `GEFORCE_PROVIDER_ROW(load_fn)` | 両機種で 1 つ。load_fn は PC-98 が `geforce_module_load`、PowerMac が `pm_geforce_load` |
| import の表 | tools/prototypes/geforce_imports.def | 両機種で 1 本。機種だけの行に `"on"` を付ける。PowerMac だけの行は末尾 |
| 配る部品の一覧 | build/targets/ppc-powermac.mk の `HD_SHIPPED` | `MOD_<名前>_SHIP` が無いか、今の機種を含む部品。tests/infra/ppc_install_media.py も同じ一覧を引く |

## 3. PowerMac の側

### 番地

恒等では写せない。仮想 0x80000000〜0xFE000000 はアプリごとの帯で、PowerMac の PCI の MMIO はそこに出る。MEM_APP_BAND_BASE の直下に固定の窓を置き、線形に写す (supervisor、cache なし、全部の空間で共有)。

| 窓 | 仮想 | 大きさ |
|---|---|---|
| BAR2 (instmem) | 0x6E800000 | 8 MiB |
| BAR0 (レジスタ) | 0x6F000000 | 16 MiB |
| BAR1 (VRAM) | 0x70000000 | 256 MiB |

- PT は 70 枚。起動の時に `geforce_map` が BAR0 と表示面を写し、BAR2 の窓と BAR1 の残りも順に写してから閉じて作る。予算の余りは 0 で、Rage 128 とは同時に読まない前提。
- RAM の上端が 0x6E800000 を越える機体と、高位 RAM の無い機体では断る。
- `platform_vram_va` は、BAR1 の物理番地をこの窓の番地に直す。メモリの監査は `platform_memory_attributes` の `unaudited` でこの窓を飛ばす (PC-98 は空)。

### 口

| 口 | 中身 |
|---|---|
| 経路の 6 口 | 定数。切替器は無く、GeForce の画面はカードの端子から出る |
| `gf_production_identify` | 起動の時に採った OF の写しから探す。3 つの BAR の OF の割り当て・CPU の物理番地・config の値が同じで、大きさ・属性・subsys が PC-98 と同じ物だけ受ける |
| `gfp_map`・`gfp_unmap` | 上の窓の中だけ |
| `pm_geforce_load` | カードを探す → RAM の配置 → 識別と台帳 → 設定を of_fb に戻す (1 回だけの起動、`pm_gfx_oneshot`) → 写す → 部品を読む。失敗したら希望を of_fb に戻し、理由を 1 行出す |

- **表示は 2 画面**: GeForce を指定した時の文字端末は of_fb (本体のカード) に残り、GUI の間だけ GeForce に絵が出る。GFX が geforce の時は Rage 128 を飛ばす (Rage 128 は auto・指定なし・rage128 の時に試す)。2 枚の表示は未確認。GUI の口の関門は fallback でなく今の `g_backend` を見る。
- **BAR の割り当てが無ければ断る。** OS32 は BAR も command も書かない。
- **PCI の host**: 共通の `pci_cfg_*` は root の host だけに届く。カードの host を `pm_pci_alt` で登録し、bus 0x80 + 実の bus で読み書きする。ドライバは bus を identity から取る (PC-98 は 0)。
- **カードの初期化**はドライバが自分でする。ROM は BAR0 から読み、IO ポートは使わない。作り足した物は無い。
- 作らない口: 割り込み (見回り、U172)。レジスタの窓 (`gf_io` の表)。DMA の掃き (`arch_dma_flush`)、待ち (`sys_time_now`)。

### 語と番地の書き方

- カードは LE。レジスタ・面・push の語は LE の口 (`mmio_rd32_le` ほか) で読み書きする。push は「値の語」を LE で書き、IFC は転送元のバイトの列の順を保つ。push の語は `arch_vram_write32_le` (反転だけ) で書き、順序付けは `push_put` の 1 回。
- 装置の番地は `gfp_map` が返した仮想番地を控えて使う。物理番地をそのまま指さない。描くたびに写し直さない。
- push は PUT の前に未送出の分を、中継領域 (accel_transfer.c) は DMA の向きに合わせて掃く (`arch_dma_flush`)。
- PC-98 の sys/platform/pc98/geforce/map.c は、起動時にページ表を作り、予約の後は台帳で確かめた範囲だけ開閉する。
- PC-98 でも生成物が変わった。gf-words までは、PC-98 は Ra266 の実機で起動・8/16/32 bit の画素・GUI の 4 解像度を確かめた (2026-12-30、777e79d)。DOS の往復と長い再生は未確認。接続後の PC-98 は 952b27a3b で起動・画素・GUI 2 往復・SimpleMPEG を Ra266 で確認。DOS の往復・長い再生・GUI の端末の字は未確認。PowerMac のカードは未確認。

## 4. 組み方で残る決まり

- 口のヘッダは 1 行に 1 宣言 (import の生成器は行頭の記号だけ拾う)。contracts の 15 本に口を足さない (部品の値が変わる)。
- import を足す時は、今ある行の順を変えず末尾に足す。写しの def は作らない。
- 警告の旗は両機種で同じ (build/config.mk の `KERNEL_CFLAGS`)。PowerPC は `-Werror`。装置ごとに緩めない。

## 5. カードが無い時

GFX が geforce でなければ load は呼ばれない。geforce でカードが無ければ「[geforce] no card」の 1 行で戻り、of_fb のまま起動する。設定は書き換えない。

## 6. 大きさ

gf-words の時点の geforce.mod: PowerPC 441,364 バイト、PC-98 285,632 バイト。上限はファイル 524,288・メモリ上 786,432・再配置 16,384 件。越えたら止めて報告する (上げる・`--gc-sections`・-Os は PM が決める)。

## 7. 回す検査 (今ある物だけ)

両機種の `make all`。build_sources (`--gate weekly` で PowerMac も)・include_layers・link_layers・c_dialect・ppc_install_media・collection_contract の表。import の生成器を触る時は、kdebug・hwdev・sqlite の生成物が PC-98 で変わらない事。

## 8. 残りの段

gf-g4 だけ。今の G4 では成り立たない (§9)。再開の条件とする事は票 TASK_PPC_ALIGN_X86 §9。

## 9. 手元の G4 (PowerMac3,3) に入らない

実機の OF の記録から計算した (カードは挿していない)。

- PCI スロットの host (/pci@f2000000) の memory の窓は、0x80000000 から 256 MiB と、0xf3000000 から最大 16 MiB。計 272 MiB 以下。
- カードが要るのは BAR0 16 + BAR1 256 + BAR2 16 = 288 MiB。並べ方に関わらず足りない。同じ窓には mac-io と USB も居る。
- 窓を広げる手順は、手元の BSD の実装 (確かめた範囲) に無い。[HW3] の根拠が無いので採らない。
