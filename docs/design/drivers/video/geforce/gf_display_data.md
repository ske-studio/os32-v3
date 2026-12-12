# GeForce の EDID・TV の計算と表を核から geforce.mod へ移す（設計票）

> 状態: **段 2 main (d2108869e、2026-12-12)。ゲストの §6.2 N1〜N3 は req255 で合格 (像 507,181 B)、実機の §6.3 は持越し GF-DATA-RA266** — 起草 fable、sol 照合 3 回 (§12〜§14)。§2 は移設前の記録。現行の配置は §3 と [geforce_module](geforce_module.md) を参照。
> 上位: [TASK_GFX_LIB2](../../../../tasks/gui/TASK_GFX_LIB2.md) §0 (2026-12-11 のユーザー決定)・[予算](../../../../decisions/gui/GFX_LIB2_BUDGET.md)
ソース: `sys/dev/video/geforce/gf_display_data.c`・`sys/dev/video/geforce/edid.c`・`sys/dev/video/geforce/tv_data.c`

PC-98 の圧縮像 `vmkernel.lz4` を空けるために、GeForce の EDID の解析・TV の mode と係数の計算・その表を、核から `geforce.mod` へ移す。
移すのは計算と表だけ。永続の state (`struct gf4_state`) は核に残し、寿命も持ち主も変えない。利用者から見える振る舞いは変えない。

## 0. ユーザー決定と範囲

| 日付 | ユーザーの言葉 | この票での扱い |
|---|---|---|
| 2026-12-11 | 「GeForce の EDID/TV を部品へ (推奨)」(AskUserQuestion「PC-98 の像の空き」への答え) | この票の全部 |

背景。PC-98 の像の規定は物理の上限 520,192 B だけ (`boot/boot_defs.h` の MAX_IMAGE_SIZE)。gfx-lib2 の詳細3 C-3 の候補 e288e7c の像は 517,152 B で、残りは 3,040 B。
詳細3 の残り・M2・詳細4・5 で R1 の前に約 5,400〜10,500 B 要る見込みで、約 2,400〜7,500 B 足りない (sol の調べ `~/os32-tmp/run/gfx2-budget-scan/REPORT.md` の案③の 1 行目)。

範囲の外。state を部品へ移す事、state を BSS に寄せる事 (調べでは約 190 B)、EDID・TV の計算の中身の変更、ほかの空きの候補 (HAL の SW・常時監査・OPNA)。

## 1. 完了の基準

次の値が全部測れた時に終わり。「今」は C-3 の候補 e288e7c の `build/out/` の実物から。

| # | 測る物 | 今 | 終わりの値 | 測り方 | 満たす段 |
|---|---|---:|---:|---|---|
| K1 | PC-98 の `vmkernel.lz4` の大きさ | 517,152 B (残り 3,040 B) | 同じ基点・同じ構成の前後で **9,000 B 以上減る** (完了の条件)。総量は 520,192 B 以下 | 段 2 の基点と段 2 の後を同じ構成で組み `stat`。値を [予算](../../../../decisions/gui/GFX_LIB2_BUDGET.md) の「実測と棚卸し」に 1 行 | 2 |
| K2 | 核に EDID・TV の計算が無い | `kernel.elf` に gf4_edid_modes・gf4_tv_modes・gf4_tv_state_calc が居る | 3 つとも `kernel.elf` に無く、`geforce.elf` に居る。`display_state` は核に居る | 検査 gf_display_data の置き場の観測 (§6.1 の P) | 2 |
| K3 | モードの列挙・TV の計算の出力 | — | 段 1 で足す検査 gf_display_data の計算の観測 (§6.1 の E・T) が、移す前の main と移した後の両方で同じ期待のまま通る | `python3 -B -m tests.infra.ci run --check gf_display_data --mutate` | 1・2 |
| K4 | 停止と再開 (state の寿命) | state は核の static、貸し出しは 1 回の起動に 1 回 | §3 の寿命の表のとおり。貸したままの 2 回目は GF4_EBUSY (§6.1 の S)。detach が成功した時だけ context の state の番地が 0 になり、拒んだ時は残る (§6.1 の D)。実機は §6.3 の R4 | gf_display_data と gfx2_gf_detach の `--mutate`、実機 | 2 |
| K5 | 部品の容量 | geforce.mod 218,208 B (上限 262,144)、メモリ 344,064 B (上限 393,216)、再配置 約 1,420 件 (上限 8,192) | `tools/module_schema.py` の GEFORCE の image_max・mem_max・load_span_max・reloc_max を**変えずに** `tools/mkmod.py` が通る。前後の値を報告に残す | `make all` の mkmod の出力行 | 2 |
| K6 | 起動 FD の空き | 64 KiB 以上 (ビルドが照合) | 64 KiB 以上のまま。前後の free_bytes を報告に残す (核が減る分だけ増える) | `tools/mkfat12.py` の `boot FD reserve` の行 | 2 |
| K7 | 利用者の入口 | — | NP21/W で起動・シェル・GUI が今までどおり (§6.2)。実機の GeForce は §6.3 (挿さっていない間は持越し) | §6.2・§6.3 | 2 |

K1 の見込みは約 9,760 B (幅 9,700〜9,900 B)。これは 2 本の非圧縮の大きさ 17,117 B に**全像の圧縮の比 0.570 を掛けた概算**で、この 2 本だけを圧縮した時の比は測っていない (表が多いので全像の比より良くも悪くもなり得る)。
9,000 B は完了の条件 (PM 決定 2026-12-11)。届かない時、この票は完了にならない。実装者は段 2 の差分を作業木に残したまま、前後の map の差を添えて PM に返す。

## 2. 今の形

行の番号は文書の検査 (docs_source_refs) が禁じるので、ファイルと関数の名前で指す。基点は main 628b89af3。

### 2.1 貸し出し

- `sys/dev/video/geforce/gf_display_data.c` (核) が 3 つを持つ。
  - `display_data` — `static const struct gf4_data_ops`。version 2・size 20 と、関数 3 本 (edid_modes = gf4_edid_modes、tv_state = gf4_tv_state_calc、tv_modes = gf4_tv_modes)。
  - `display_state` — `static struct gf4_state` (25,276 B、.data。0 でないのは version と size だけ)。mode 表 96 件・最後の EDID の像・head ごとの像・TV の state・巻戻しの像を持つ。「一度だけ初期化し、停止と再開・後の貸し出しでも像を保つ」が今の決まり。
  - `gf4_data_bind(data, state)` — 2 つの貸し先が両方 NULL の時だけ貸す。どちらかが残っていれば GF4_EBUSY、版と大きさが合わなければ GF4_ESTATE。
- 貸す時。`sys/platform/pc98/kernel.c` の起動列が、`cirrus_module_load` の後、GFX の選好が GeForce の時だけ `geforce_module_load` を呼ぶ。選好が GeForce になるのは `/etc/system.cfg` が GFX=geforce で GUI=1 でない起動 (`sys/platform/pc98/gfx_config.h`。GUI=1 では pc98 を選ぶ)。`geforce_module_load` (`sys/dev/video/geforce/geforce_module.c`) は**ロードの前**に `gf4_data_bind(&context.display_data, &context.display_state)` を呼び、その context を部品の `geforce_module_init` (`sys/dev/video/geforce/geforce_body.c`) に渡す。
- 受け取る所。部品の `gf4_service_init` (`sys/dev/video/geforce/display/service.c`) が `geforce_context->display_data`・`display_state` を、部品の static の `svc_production_ctx` の `.data`・`.state` に写す。どちらかが NULL なら GF4_EINVAL、初期化のやり直しで前と違う番地なら GF4_ESTATE。
- 返す時。`geforce_detach` (geforce_module.c) が 1 を返す直前に `context.display_data`・`context.display_state` を 0 にする。0 を返す道 (資源が残る、tick の解除の失敗) では残す。

### 2.2 計算を呼ぶ所と時

計算の関数を名前で指すのは gf_display_data.c の表だけ。呼び手は全部 `ctx->data->` を通る。

| 呼ぶ所 | 呼ぶ物 | いつ |
|---|---|---|
| `gf4_detect` → `connector_timings` → `detect_block` (`display/modes.c`) | `c->data->edid_modes(block, block_no, e)` | 表示サービスの最初の開始 (`gf4_service_start` の "detect" の段) で、connector ごとに DDC で 128 B を読んだ後。拡張ブロックも同じ |
| `connector_timings` (`display/modes.c`) | `c->data->tv_modes(route->tv_norm, e)` | 同じ検出で、経路が GF4_TV の connector |
| `gf4_tv_load` (`display/tv.c`) | `ctx->data->tv_state(r->tv_norm, &image->mode.t, &tv)` | TV の経路に mode を入れる時 (`display/modeset.c`・`display/transaction.c` の GF4_TV の枝) と、保存した表示を戻す時 (`display/save.c` の "tv_load" の段) |
| 診断 `display_enumerate` → `display_edid_parse`・`display_edid_base` (`diag/gf_display_test.c`、hwdev.mod) | `data->edid_modes` (`data` は `o->ctx->data`) | GF4 の表示試験の列挙。`o` は `hwdev_gf_services->display()` (核の `geforce_display_ops`、登録中だけ非 NULL) を操作ごとに読み直した物 |

再開 (`gf4_service_restart`、`display/recover.c`) は検出し直さない。最初の検出で作った mode 表は核の state に残り、再開はそれを使う。state を核に残す理由はここにある。

state を読む所は、部品の `display/*.c` (`c->state`)、`gf_hook_scan_changed` (`backend_geforce.c`、`geforce_context->display_state` の mode 表から v1 の mode 表を作る)、診断 (`o->ctx->state->edid`)。

### 2.3 import とビルド

- data ops は import でなく context の欄で渡っている。geforce.mod の import 45 本 (`tools/prototypes/geforce_imports.def`) にも hwdev.mod の import 51 本 (`sys/dev/hwdev/hwdev_imports.def`) にも gf4_* は無い。
- `sys/conf/features/geforce.mk` の C_FEATURES が edid.c・tv_data.c・gf_display_data.c を核に入れ、`build/sources/order.mk` の C_ORDER_LEGACY が並びを決める。`build/geforce-module.mk` の GEFORCE_SOURCES には 2 本とも無い。hwdev.mod (`build/hwdev.mk`) も 2 本を組まない (`display/modes.c` は組むが `c->data` を通る)。
- edid.c と tv_data.c は `display/data.h` だけを include する。核の .o の未定義シンボルは世代の印 1 つだけで、MMIO・kprintf・kmem* を使わない。64 bit の割り算は自前 (libgcc を呼ばない)。浮動小数点は無い。
- 核に置いた経緯。[GF_FEAT4_DESIGN](../../../../decisions/realhw/GF_FEAT4_DESIGN.md) の決定「EDID/TV 表・生成と大型 state は初めから kernel 配置」(部品の大きさの予算のため。部品には MMIO の実行・小さい状態・ops だけを置いた)。部品の上限は今は image_max 256 KiB・mem_max 384 KiB (`tools/module_schema.py`、mem は 2026-11-11 の PM 決定) で、核の像の方が先に詰まる。

### 2.4 今の大きさ (候補 e288e7c の map と実物)

| 物 | text | rodata | data |
|---|---:|---:|---:|
| edid.o (核、-O2) | 4,460 | 5,024 | 0 |
| tv_data.o (核、-O2) | 3,841 | 3,792 | 0 |
| gf_display_data.o (核) | 90 | 20 | 25,276 |

2 本の合計は 17,117 B。像の比 0.570 で約 9,760 B (sol の調べ。旧い像で 2 本を抜いた比較は約 9,900 B)。

## 3. 移した後の形

変えるのは「表と関数 3 本の置き場」と「context の欄 1 つ」だけ。`struct gf4_data_ops`・`struct gf4_ctx`・`struct gf4_state`・GF4_DATA_VERSION・GF4_STATE_VERSION、`display/modes.c`・`display/tv.c`・`diag/gf_display_test.c` は 1 行も変えない。edid.c と tv_data.c は 1 バイトも変えない (組む先だけが変わる)。

核 (`gf_display_data.c`)。state だけを貸す。

```c
static struct gf4_state display_state = {
    .version = GF4_STATE_VERSION,
    .size = sizeof(struct gf4_state)
};

i32 gf4_state_bind(struct gf4_state **state)
{
    if (!state) return GF4_EINVAL;
    if (*state) return GF4_EBUSY;          /* 貸したままの上書きをしない (今と同じ) */
    if (display_state.version != GF4_STATE_VERSION ||
        display_state.size != sizeof(struct gf4_state)) return GF4_ESTATE;
    *state = &display_state;
    return GF4_OK;
}
```

核 (`geforce_module.c`・`geforce_module.h`・`display/api.h`)。

```c
/* geforce_module_load: ロードの前に state だけを借りる */
    int rc=gf4_state_bind(&context.display_state);
/* geforce_detach: 1 を返す直前 (display_data の行は消える) */
    context.display_state=0;

/* geforce_module.h */
#define GEFORCE_MODULE_OPS_VERSION 8u          /* 7 → 8 */
typedef struct {
    GfxBackend *backend;
    GfxCounters *counters;
    int *height, *flip, *page;
    struct geforce_platform *platform;
    const struct gf3_test_ops **accel_out;
    const struct gf1_test_ops **foundation_out;
    struct gf4_state *display_state;           /* display_data の欄を抜く */
    const struct gf4_test_ops **display_out;
    const struct gf5_test_ops **feature5_out;
    const struct gf4_restore_ops **display_restore_out;
    struct geforce_heat_bridge *heat;
} GeforceModuleContext;

/* display/api.h: gf4_data_bind の宣言をこれに替える */
i32 gf4_state_bind(struct gf4_state **);
```

部品 (`display/service.c`)。表を部品の .rodata に置き、部品の ctx が指す。

```c
static const struct gf4_data_ops svc_display_data = {
    .version = GF4_DATA_VERSION,
    .size = sizeof(struct gf4_data_ops),
    .edid_modes = gf4_edid_modes,
    .tv_state = gf4_tv_state_calc,
    .tv_modes = gf4_tv_modes
};

/* gf4_service_init */
    if (!p || !legacy || legacy!=&p->display || !geforce_context ||
        !geforce_context->display_state) return GF4_EINVAL;
    /* ... 初期化のやり直しの照合 ... */
            svc_production_ctx.data!=&svc_display_data ||
            svc_production_ctx.state!=geforce_context->display_state) return GF4_ESTATE;
    /* ... */
    svc_production_ctx=(struct gf4_ctx){
        .ch=&p->chan,.accel=&p->accel,
        .state=geforce_context->display_state,.data=&svc_display_data,
        .links=links,.exec=exec
    };
```

ビルド。

- `sys/conf/features/geforce.mk` の C_FEATURES と `build/sources/order.mk` の C_ORDER_LEGACY から edid.c・tv_data.c を外す (gf_display_data.c・geforce_module.c・geforce_platform.c・gf_wc.c は核に残る)。
- `build/geforce-module.mk` の GEFORCE_SOURCES に 2 本を足す。今の規則 (`-Os -DGF_PRODUCTION_MODULE …`) で組まれる。受入版 (`make geforce-accept`) と R1 の組の geforce.mod は同じ GEFORCE_OBJS を使うので、同じ物が入る。
- `build/sources/ownership.mk` の OWN_COMPILE に `sys/dev/video/geforce/edid.c|pc98`・`sys/dev/video/geforce/tv_data.c|pc98` を足す (核の入力は C_SELECTED の組で入り、部品の入力は名指しで宣言する決まり)。

採らなかった形。context の `display_data` の欄を残して核が常に 0 を入れる形は、HWDEV の layout を変えずに済むが、使わない欄が部品との境目に残る。欄を抜く方を採る (生成物の差分が大きくなるだけで、手で書く量は同じ)。

表の寿命。表は部品の .rodata なので、部品が居る間だけ有効。指すのは部品の `svc_production_ctx.data` だけで、核は表の番地を持たない。診断は今も `o` (部品の中の表) を操作ごとに読み直してから `o->ctx->data` に届くので、表の寿命は `o` の寿命と同じになり、新しい決まりは要らない。

state の寿命。state そのものは核の static で、起動の間ずっと在る (今と同じ)。貸し出し (context の `display_state` の番地) に触る道は次の 3 つで、この票はどれも今の動きのまま残す。

| 道 | 何が起きるか | 貸し出し |
|---|---|---|
| 表示の停止と再開 (アプリの終了と次の起動、enter と leave、診断の STOP → START) | 常駐の部品の中で閉じる (`gf4_service_suspend`・`gf4_service_restart`、`display/recover.c`)。ロードも detach も通らない | 触らない。番地は貸したまま、mode 表は state に残り、再開はそれを使う |
| 起動中のもう一度のロード | `geforce_module_load` は最初に `geforce_handle.generation` を見て MODULE_BUSY を返す。`module_load` (`sys/kern/module/module_runtime.c`) は記録の枠を取るとファイルを開く前に handle を書くので、1 回でもロードを試みた後は、成功でも失敗でも拒まれる | bind に届かない。1 回の起動で貸し出しは 1 回だけ。「返した後の借り直し」は起きない |
| ロードの失敗と取り消し | ヘッダの拒否 (ファイルなし・像の組・ABI・版) は `module_load` の中で `module_abort` に入るが、開始の前なので detach を通らず、番地は context に入ったまま残る (上の行のとおり、使い直されない)。開始の後の失敗 (`geforce_start` の失敗、export の確かめ) は `module_abort` が `geforce_detach` を呼び、成功 (1) なら番地を 0 に、拒否 (0) なら残す | 行のとおり |

`geforce_detach` の成功の時の消去と拒否の時の保持は、既存の検査 gfx2_gf_detach に観測を足して守る (§6.1 の D)。

## 4. 契約・容量・ほかの機種

### 4.1 部品のロードの契約

- 像の組。`tools/mkmod.py` は FLAG_PAIR の部品のヘッダに `vmkernel.lz4` の CRC を入れ、核は別の像の部品をロードで拒む。新しい核と古い geforce.mod (表を持たない)、古い核と新しい geforce.mod (context の欄がずれる) は、どちらもロードされない。
- GEFORCE_MODULE_ABI_GEN は契約のヘッダ (`tools/prototypes/geforce_imports.def` の contracts。geforce_module.h を含む) から生成されるので、手を入れずに変わる。
- GEFORCE_MODULE_OPS_VERSION を 7 → 8、`tools/module_schema.py` の GEFORCE の ops_version を 7 → 8。context の欄を変える時の今までの扱い (GF_FEAT4 で欄を足した時の 4 → 5) と同じ。核が読むのは生成物の `sys/kern/module/module_schema.h` (`tools/gen_module_schema.py` が作る、追跡中) の GEFORCE の行で、ローダー (`sys/kern/module/module_image.c` の `module_image_header`) は部品のヘッダの版を依頼の版とこの行の両方に照らす。7 のままだと新しい geforce.mod を MODULE_ABI_MISMATCH で拒むので、作り直した物を同じコミットに入れる。
- import 45 本・export 2 本・ops_slots 2 は変わらない。部品に入る edid.o・tv_data.o は核の関数を呼ばないので import は足さない。KAPI・SDK・`sdk/kapi.json` は触らない。

### 4.2 HWDEV の契約の CRC

- `tools/gen_hwdev_contract.py` は 2 つを作る。HWDEV_CONTRACT_CRC は傘のヘッダ (production.h から geforce_module.h・display/api.h に届く) を前処理した宣言の文の CRC。HWDEV_LAYOUT_CRC は `tools/hwdev_layout.json` の一覧にある型の大きさと欄の位置の CRC。
- この票で両方が変わる。GeforceModuleContext は 56 → 52 B、display_state は 36 → 32、後ろの 4 欄が 4 ずつ前へ。api.h は gf4_data_bind の宣言が gf4_state_bind に替わる。
- 手で直すのは `tools/hwdev_layout.json` の GeforceModuleContext の "display_data" の 1 行 (レビュー済みの一覧。コンパイラの DWARF と違うと生成が止まる)。生成物は `make all` が作り直した物をそのままコミットする。
- 段 2 で作り直してコミットする生成物は次の 4 本 (どれも追跡中)。1 本でも古いと部品がロードで拒まれる。段 2 の終わりに `git status` で、作り直された生成物が全部コミットに入っている事を確かめる。

| 生成物 | 変わる所 | 古いままの時 |
|---|---|---|
| `sys/dev/hwdev/generated/hwdev_contract.h` | HWDEV_CONTRACT_CRC・HWDEV_LAYOUT_CRC の 2 行と、STATIC_ASSERT の通し番号が 2 つ詰まる事による約 6,000 行の機械的なずれ | 核・kdebug・hwdev.mod の値が合わない |
| `sys/dev/hwdev/generated/hwdev_layout.txt` | GeforceModuleContext の行 | 一覧と実物が合わない |
| `sys/dev/hwdev/generated/hwdev_imports.json` | module_abi_gen (= HWDEV_CONTRACT_CRC)。`tools/mkmod.py` が hwdev.mod のヘッダに入れる値 | 核の依頼の値 (新しい CRC) と部品のヘッダ (古い CRC) が合わず、hwdev.mod が MODULE_ABI_MISMATCH |
| `sys/kern/module/module_schema.h` | GEFORCE の ops_version 7U → 8U | §4.1 のとおり geforce.mod が MODULE_ABI_MISMATCH |

- 照合は今のまま。HWDEV の契約の 2 つの CRC を持つ `hwdev_core_api` は **kdebug.bin の中**に居る (`hwdev_core.o` を kdebug.elf にリンクする、`build/kdebug.mk`)。hwdev.mod のロード (`sys/dev/hwdev/hwdev_module.c` の `hwdev_module_load`) は、kdebug が動いていなければ何もせず、動いていれば kdebug.bin の値と核に組み込んだ HWDEV_CONTRACT_CRC・HWDEV_LAYOUT_CRC を比べ、合わなければ MODULE_ABI_MISMATCH。kdebug.bin 自身も核の像と組になっていて、古い kdebug.bin は像の組の照合で起きない。
- 配り方も今の規則のまま、**核・kdebug.bin・geforce.mod・hwdev.mod を同じビルドの組で配る** ([詳細2](../../../../decisions/gui/GFX_LIB2_D2_DESIGN.md) の契約の段の 3 つに、HWDEV の診断を使う時の kdebug.bin を足した 4 つ)。古い kdebug.bin を残すと HWDEV の診断が起きない。この票の後は、診断の `data->edid_modes` が hwdev.mod から geforce.mod の text への呼び出しになる (今は hwdev.mod から核)。`o->set_mode` などと同じ道で、同じ組で配る限り呼び出しの規約も型も合う。

### 4.3 部品と FD の容量

| 物 | 今 (e288e7c) | 後の見込み | 上限 (`tools/module_schema.py`・ビルド) |
|---|---:|---:|---:|
| geforce.mod のファイル | 218,208 B | 約 233,500〜235,500 B | image_max 262,144 B |
| 部品のメモリ (text+data+bss を頁に丸め) | 344,064 B | 360,448 B 以下 | mem_max 393,216 B |
| 再配置 | 約 1,420 件 | 約 1,450 件 (核の .o で edid 9・tv_data 22) | reloc_max 8,192 件 |
| 起動 FD の空き | 64 KiB 以上 | 核が減る分 (クラスタ単位で約 9 KiB) 増える | 64 KiB 以上 (`tools/mkfat12.py`) |

- 部品は圧縮しないので、核で空く約 9,760 B に対し部品は約 15,300〜17,300 B 増える (部品は -Os なので text は核の 8,301 B より小さくなる見込み。rodata 8,816 B と表 20 B はそのまま)。上限は変えない。部品のファイルの余りは 43,936 B から約 26,600〜28,600 B になるので、この後 GeForce の部品に入る段 (詳細3 D-d、詳細4・5 の GF の接続) は mkmod の行で余りを見る。
- geforce.mod・hwdev.mod・kdebug.bin は起動 FD から除外済み (`build/packages.yaml` の fd.exclude。geforce.mod は 2026-11-03 のユーザー決定)。FD に載るのは核だけなので、FD の空きは増える方向にしか動かない。HDD・CD の `/boot/geforce.mod` に上限は無い。
- 部品を -Os で組んだ edid.o・tv_data.o に未定義シンボル (世代の印を除く) が出ない事を `nm -u` で確かめる。出た時は mkmod が未解決のシンボルで止まるので、黙って通る事は無い。その時は実装者は止まり、設計者に戻す。

### 4.4 PowerMac

GeForce も HWDEV も x86-pc98 だけの機能 (`build/select.mk` が FEATURE_GEFORCE・FEATURE_HWDEV をほかの機種で拒む)。PowerMac の像の大きさと部品は変わらない。
ただし生成物の `sys/kern/module/module_schema.h` は PowerMac の核にも入る共通の表で、GEFORCE の行の版が 7 → 8 に変わる (大きさは同じ、値が 1 つ変わる)。このヘッダを入力に持つ powermac の構成の検査 (gfx2_of_session、gfx2_pixel_ops・gfx_provider_boundary・include_layers・link_layers・build_sources の powermac の構成) は §8 の一覧に入れて回す。検査の期待は変えない。

### 4.5 利用者から見える振る舞い

変わらない。シェルのコマンド・表示とエラーの文言・GUI の操作・`gfxmode`・起動のログの行 (`[geforce] module rc=…`、`[gf4] detect …`) は同じ。モードの列・優先の mode・TV の mode の列と係数は、同じソースを同じ整数演算で組むので同じ値になる。
呼ぶ回数と道も同じ (表を通す間接呼び出しのまま)。計算は検出と mode の設定の時だけで、画素・毎フレームの道には居ない。
違いは 2 つで、どちらも操作には現れない。`ver` の像の大きさと CRC が変わる事、geforce.mod が約 15〜17 KB 大きくなる事。

## 5. 段

2 段、合わせて 1 日以内。段 1 を先に main に入れ、段 2 の前後で同じ検査が同じ期待で通る事を「旧の振る舞いの維持」の証拠にする。段 2 を入れる時期は詳細4 の前 (PM 決定 2026-12-11)。

| 段 | 中身 | 触るファイル | 手で書く行 (見積もり) | 所要 |
|---|---|---|---:|---|
| 1 検査を先に | 検査 gf_display_data を足す。観測は §6.1 の E・T (計算の出力、TV は §11 の全部の値) と、§7 の段 1 の変異 3 本 (登録は変異が空だと通らない)。製品は触らない。像は変わらない | `tests/support/fixtures/gfx2/gf_display_data.c` (新)、`tests/gfx/gf_display_data.py` (新)、`tests/registry.toml` | 約 300 (うち期待の表 約 150) | 3 時間 |
| 2 移す | §3 の全部。検査に §6.1 の S・W・P と §7 の変異を足し、gfx2_gf_detach に D と変異 2 本を足す。前後の像・部品・FD を測る。文書の追従 | 製品: `sys/conf/features/geforce.mk`、`build/sources/order.mk`、`build/geforce-module.mk`、`build/sources/ownership.mk`、`sys/dev/video/geforce/gf_display_data.c`、`geforce_module.c`、`geforce_module.h`、`display/api.h`、`display/service.c`、`tools/module_schema.py`、`tools/hwdev_layout.json`。生成物 (§4.2 の 4 本): `sys/dev/hwdev/generated/` の hwdev_contract.h・hwdev_layout.txt・hwdev_imports.json、`sys/kern/module/module_schema.h`。検査: 段 1 の 3 つ、`tests/support/fixtures/gfx2/gfx2_gf_detach.c`。文書: この票の状態、[geforce_module](geforce_module.md)、GF_FEAT4_DESIGN の配置の行に注記 1 行、予算の実測 1 行 | 製品 約 40、検査 約 100、文書 約 10 (生成物の約 6,000 行は別) | 半日 |

段 2 の実装者が先に読む所: §3 (境目)、§4.2 (生成物の扱い)、§8 (触る検査)。段 2 は核のソースと契約に触るので、完了条件は `make all` (pc98)、§8 のとおり実際の差分で引き直した検査の全部、K1 の 9,000 B (ROLES §0「検査」)。KAPI は変えないので `make clean` は規約の上では要らないが、前後の像を比べる 2 回は同じ手順 (どちらも clean から) で組む。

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

**W — 結線** (段 2 から)。製品の `display/service.c` を fixture に `#include` し (gfx2_gf_detach が geforce_module.c を取り込むのと同じ型、使わない関数は gc-sections で落とす)、fixture の `geforce_context` (display_state だけを入れた物) で `gf4_service_init` を通す。

リンクの入力と fixture が持つ物。設計者が基点 628b89af3 の service.c で同じ形の試作を組み、下の一覧だけでリンクが通り `gf4_service_init` が 0 を返す事を確かめた (32 bit、`-ffunction-sections -fdata-sections -Wl,--gc-sections`)。

- 製品のソース: fixture に取り込む `display/service.c`、リンクする `edid.c`・`tv_data.c`・`gf_display_data.c`。`display/links.c` はリンクしない。
- include の道: gfx2_gf_detach と同じ `-Ibuild/out/geforce -Isys/platform/pc98/video/geforce` (service.c が geforce_module.h と生成の import のヘッダに届く)。`tests/gfx/gf_display_data.py` の準備は gfx2_gf_detach と同じ `make("build/out/geforce/geforce_imports.h")`。
- fixture が定義する変数: `geforce_context` (`display_state` に fixture の `struct gf4_state` を入れた `GeforceModuleContext` を指す)、`struct gf_production` 1 つ (`gf4_service_init(&p, &p.display)` に渡す)。
- fixture が定義する `gf4_links_table` — fixture の `struct gf4_links` を返す。`gf4_service_init` は 4 つのコールバック `i2c_port`・`admission`・`failed`・`scan_changed` が全部非 NULL でないと GF4_EINVAL を返すので、4 つとも fixture の関数を入れる (呼ばれない。`i2c_port` は GF4_ENODEV、ほかは 0 を返す形でよい)。`owner` は `gf4_service_init` が書く。
- fixture が定義する `gf4_exec_table` — 非 NULL の `struct gf4_exec_ops` (中身は 0 でよい) を返す。
- 呼ばれないが、リンクに要る stub 5 つ (どれも `__builtin_trap()`): `gf3_service_get`・`gf4_service_suspend`・`gf4_service_restart`・`gf4_service_recover`・`gf4_display_restore`。`gf4_service_bind` が触る `svc_owner` の初期化子が `svc_owner_start`・`svc_owner_stop`・`svc_owner_recover` を指し、この 3 つが gc-sections で残るため。
- 上のほかに未定義は出ない。出た時 (service.c がこの後の段で変わった時) は、呼ばれない物に限り同じ形の stub を足す。

| 観測 | 期待 |
|---|---|
| `gf4_service_init` の戻りと ctx | 0、`legacy->display4->state` は fixture の state、`->data` は非 NULL で version 2・size は sizeof、関数 3 本が非 NULL。fixture の links の `owner` が ctx |
| E・T の全部を `ctx->data->` 経由で | 上の表と同じ |
| `display_state` が NULL の context | GF4_EINVAL (-401) |
| 同じ引数でもう一度 `gf4_service_init` | 0 (同じ ctx・同じ表のまま) |

**S — state の貸し出し** (段 2 から)。製品の gf_display_data.c をリンクする。

| 観測 | 期待 |
|---|---|
| `gf4_state_bind(&p)` (p は NULL) | 0、p は非 NULL、p->version 2、p->size は sizeof |
| 貸したまま、もう一度 | GF4_EBUSY (-411)、p は変わらない |
| 引数が NULL | GF4_EINVAL (-401) |

製品の道では 2 回目の bind に届かない (§3 の寿命の表)。S は今ある番人を同じ形で残した事の観測。

**D — detach と state の番地** (段 2 から、既存の検査 gfx2_gf_detach に足す)。fixture は `geforce_detach` を呼ぶ前に `context.display_state` に印の番地を入れる。

| 観測 | 期待 |
|---|---|
| 停止が成功する場合 (`geforce_detach` が 1) | `context.display_state` が 0 |
| 停止が失敗する場合 (`geforce_detach` が 0) | `context.display_state` は印の番地のまま |

gfx2_gf_detach の今の観測 (停止の順・解放の数・戻り) は変えない。expect の文にこの 2 行を足す。

**P — 置き場** (段 2 から)。ビルドの後の `build/out/kernel.elf` と `build/out/geforce/geforce.elf` のシンボル表を読む。

| 観測 | 期待 |
|---|---|
| gf4_edid_modes・gf4_tv_modes・gf4_tv_state_calc | kernel.elf に無い。geforce.elf に 3 つとも居る |
| gf4_state_bind | kernel.elf に居る。geforce.elf に無い |
| `display_state` (ローカルのシンボル) | kernel.elf に 1 つだけ居て、大きさが `struct gf4_state` の 25,276 B。geforce.elf にこの名前のシンボルは無い |
| 表 (ローカルのシンボル) | kernel.elf に `display_data` が無い。geforce.elf に `svc_display_data` が居て大きさ 20 B |

シンボル表はローカルも読む (`nm -S` の小文字の種別を含む)。今の kernel.elf では `display_state` は種別 d・大きさ 62bch、`display_data` は種別 d・大きさ 14h で、どちらも同じ名前のシンボルはほかに無い (候補 e288e7c の実物)。

限界。ホスト模型は部品の実物の命令列 (-Os の i386) を走らせない。DDC・MMIO・実機の表示は対象の外。

### 6.2 ゲスト (NP21/W)

NP21/W は PCI を再現しないので、GeForce の機能は NP21/W では動かない。確かめるのは「核が小さくなっても今までどおり動く事」と「ロードの契約」まで。pc98emu に頼む (os32-emu-remote)。

| # | 手順 | 期待 |
|---|---|---|
| N1 | 段 2 の配布物で起動し `ver` | 像の大きさが K1 の値、KAPI の版は変わらない |
| N2 | 今の取り込みの受入と同じ項目 (シェル、GUI の起動と終了、PEGC か Cirrus の表示) | 今までどおり |
| N3 | 下の手順 (0)〜(4) | (0) `ver` が候補の版。(1) 配布物の `boot/geforce.mod` と同じ大きさ。(3) `[geforce] module rc=10 … registered=0` (rc=10 は MODULE_INIT_FAILED。ヘッダの照合 — 像の組・ABI・版 8 — を通り、装置が無いので部品の初期化が失敗した印)。98 の表示で起動し、シェルが使える。(4) 元の `/etc/system.cfg` に戻り、元の表示で起動 |

N3 は採る (PM 決定 2026-12-11)。手順は次のとおりで、(4) の戻しまでを 1 つの項目にする。

0. **HDD の枠で行う。** 起動 FD には geforce.mod が無い (`build/packages.yaml` の fd.exclude) ので、FD の起動では確かめにならない。候補の配布物の同じビルドの一式 (核と `/boot` の部品) を、os32-emu-remote の「配備 (HDD 向け)」の順で枠の HDD に同期する (`hsync` が copied=0 errors=0 になるまで。ブート領域は枠の NP21/W を止めてから、[D1])。再起動して `ver` の Commit・Image CRC が候補の物である事を見る。
1. シェルでゲストの `/boot/geforce.mod` の大きさを見る。
2. 元の `/etc/system.cfg` の写しを取る (ゲストの中の別の名前か、枠の HostDrv へ)。
3. `gfxmode geforce` にし、GUI= が 1 なら 1 でない値にして再起動し、起動のログを採る。
4. **成否に関わらず**、(2) の写しで `/etc/system.cfg` を戻して再起動し、元の表示で起動する事を見る。(3) の起動がシェルに届かず (4) をゲストの中でできない時は、不合格として記録し、枠の NHD を base に戻す (os32-emu-remote の後片付け)。

GUI=1 のままだと選好が pc98 になって `geforce_module_load` が呼ばれず、`[geforce] module` の行が出ない。行が出ない時は合格にしない。
rc=2 (ファイルなし)・rc=4 (像の組の不一致)・rc=6 (ABI・版の不一致) は不合格。移す前の版との rc の比べはしない (両方ともファイルなしでも一致してしまうため)。NP21/W には装置が無いので `geforce_module_init` は platform の確かめで -1 を返し、`module_start` がそれを MODULE_INIT_FAILED にする。

### 6.3 実機 (Ra266)

実機の GeForce 6200 (10de:0221) の受入は、今の構成で書き分ける。持越し台帳の 2026-11-07・11-08 の受入は GeForce を 0:13.0 で見ているが、[RA266](../../../../decisions/realhw/RA266.md) §1-1 の 2026-11-23 の行では 0:13 に USB のカード (OHCI・EHCI) が見えている。今 GeForce が挿さっているかは PM がユーザーに確かめる。カードの差し替えとモニターの結線は物理の操作で、個別の承認が要る。

**挿さっている時。** 同じ日・同じ結線で、移す前の版 → 移した版の順に同じ手順を踏み、行を突き合わせる ([持越し台帳](../../../../tasks/DEFERRED_TESTS.md) の「GeForce 層4の実機受入」の GF-L4-Ra266-* の手順を使う)。

| # | 手順 | 期待 |
|---|---|---|
| R0 配る組 | 実機の更新 (os32-realhw-update)。核・kdebug.bin・geforce.mod・hwdev.mod の 4 つを同じビルドの組で入れる | 4 つの大きさが配布物と同じ |
| R1 ロード | `gfxmode geforce`・GUI=1 でない構成で起動 → `ver` → 起動のログ | `[geforce] module rc=0 … registered=1`、像の大きさが K1 の値。`[hwdev] rejected:` の行が無く、GF4 の表示試験が 1 つ応える (HWDEV が起きている)。これを見てから R2 へ進む |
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

段 2 で足す 6 本。上の 4 本は検査 gf_display_data、下の 2 本は既存の検査 gfx2_gf_detach。段 1 の 3 本は段 2 でもそのまま残す (部品の表を通して同じ観測が落ちる)。

| id | 置換する所 | 変異 | 落ちる観測 |
|---|---|---|---|
| gf_data_table_unbound | `display/service.c` の `svc_production_ctx` の初期化 | `.data=&svc_display_data` を `.data=0` に | W (data が NULL) |
| gf_data_tv_state_unwired | `display/service.c` の表 | `.tv_state = gf4_tv_state_calc,` の行を `/* mutated */` に替える | W・T (tv_state が NULL。実機では TV の mode の設定が GF4_ESTATE) |
| gf_data_tv_modes_unwired | 同上 | `.tv_modes = gf4_tv_modes` を `/* mutated */` に替える | W・T (実機では TV の connector の検出が GF4_EINVAL) |
| gf_data_state_overwrite | `gf_display_data.c` の `gf4_state_bind` | `if (*state) return GF4_EBUSY;` を `/* mutated */` に替える | S (2 回目が 0 を返す) |
| gf_detach_state_kept | `geforce_module.c` の `geforce_detach` | 1 を返す直前の `context.display_state=0;` を `/* mutated */` に替える | D (成功の後も番地が残る) |
| gf_detach_state_dropped | 同上 | 資源が残っている時の拒否の枝 (`owner->chan.staging_live))) {` の直後) に `context.display_state=0;` を足す | D (拒否の後に番地が消える) |

P (置き場) には変異を置かない。核へ戻すには 2 つの .mk を同時に直す必要があり、片方だけの置換はビルドが落ちるか何も変えないので、RED を 1 つの置換で作れない。P は正常の観測と K1 の実測で守る。

## 8. 触る既存の検査と固定

段 2 の差分 (製品・生成物・検査のファイル) から os32-touched-checks で引いた「直接」の検査。括弧は回す構成。段 2 の実装者はこの全部を回し、gf_display_data と gfx2_gf_detach は `--mutate` も付ける。
段 2 の完了条件は、**実際の差分で引き直した一覧**の全部が通る事 (`python3 -B .claude/skills/os32-touched-checks/touched_checks.py`)。下の表は設計の時点 (基点 628b89af3) の一覧で、引き直した結果と違う時は引き直した方を採る。期待を書き換える既存の検査は gfx2_gf_detach だけ (観測と変異を足す)。

| 触るファイル | 名指しする検査 (構成) |
|---|---|
| `sys/conf/features/geforce.mk` | 名指し無し (全件の選択に入る) |
| `build/sources/order.mk` | c_dialect・gfx2_final_i1・gfx2_final_i2・gfx2_final_i3・gfx_provider_boundary・include_layers・link_layers・ring3_instructions (pc98) |
| `build/geforce-module.mk` | 上の 8 件と gfx2_gf_detach・gfx2_layer_module_inputs (pc98) |
| `build/sources/ownership.mk` | build_sources (core・link・link-sh・neg1・pc98・powermac・sh)、include_layers・link_layers (core・pc98・powermac)、src_owner・collection_contract_regress (local) |
| `gf_display_data.c`・`display/service.c` | c_dialect・gfx_provider_boundary・include_layers・link_layers (pc98) |
| `geforce_module.c` | 上の 4 件と gfx2_gf_detach (pc98) |
| `geforce_module.h` | c_dialect・gfx_provider_boundary・include_layers・link_layers・gfx2_gf_detach・gfx2_gf_display・gfx2_gf_flip・gfx2_gf_pll・gfx2_gf_preflight・gfx2_gf_recover・gfx2_gf_route・gfx2_gf_transfer・gfx2_layer_deadline・gfx2_layer_issue・gfx2_layer_module_inputs・gfx2_layer_park・gfx2_pc98_bind (pc98) |
| `display/api.h` | c_dialect・gfx_provider_boundary・include_layers・gfx2_gf_connector・gfx2_gf_detach・gfx2_gf_display・gfx2_gf_flip・gfx2_gf_home・gfx2_gf_modes・gfx2_gf_palette・gfx2_gf_pll・gfx2_gf_preflight・gfx2_gf_recover・gfx2_gf_route・gfx2_gf_transfer・gfx2_layer_deadline・gfx2_layer_issue・gfx2_lost・gfx2_tmds_budget (pc98) |
| `tools/module_schema.py` | block_module_pairs・gfx2_gf_detach・gfx2_layer_module_inputs・gfx_provider_boundary・irq12_delivery・pcm_boot_order・pcm_route・v86_mouse_pack (pc98)、c_dialect (link-sh・pc98)、include_layers・link_layers (pc98・powermac) |
| 生成 `sys/kern/module/module_schema.h` | gfx2_candidate_generation・gfx2_cirrus_draw・gfx2_endpoint_restore・gfx2_gf_detach・gfx2_gf_display・gfx2_gf_flip・gfx2_gf_pll・gfx2_gf_preflight・gfx2_gf_recover・gfx2_gf_route・gfx2_gf_transfer・gfx2_layer_deadline・gfx2_layer_issue・gfx2_layer_park・gfx2_mpeg_prefix・gfx2_overlap_save・gfx2_pc98_bind・gfx2_pc98_pixels・gfx2_pc98_window・gfx2_pegc_draw・gfx2_plan_actual・gfx2_trident_draw・pc98_loop_mount・pc98_loop_mount_regress (pc98)、gfx2_of_session (powermac)、gfx2_pixel_ops・gfx_provider_boundary (pc98・powermac)、c_dialect (link-sh・pc98)、include_layers (core・pc98・powermac) |
| `tools/hwdev_layout.json` | c_dialect・include_layers (pc98) |
| 生成 `hwdev_contract.h` | c_dialect・gfx_provider_boundary・include_layers (pc98) |
| 生成 `hwdev_imports.json` | link_layers (pc98) |
| 生成 `hwdev_layout.txt` | 名指し無し |
| `tests/support/fixtures/gfx2/gfx2_gf_detach.c` | gfx2_gf_detach (pc98) |
| `tests/registry.toml` | collection_contract・collection_contract_regress・registry_fields・test_registration (local)、config_sources_current (pc98・powermac) |
| 段 1 の新しい 2 本 (`tests/gfx/gf_display_data.py`、`tests/support/fixtures/gfx2/gf_display_data.c`) | gf_display_data (pc98) — 登録の後 |

重なりを除くと 53 件、足す gf_display_data を入れて 54 件。edid.c・tv_data.c は差分に出ない (1 バイトも変えない) が、名指しする検査 (include_layers・link_layers・c_dialect・gfx_provider_boundary) は上に入っている。

個別の注意。

- gfx2_gf_detach の fixture は geforce_module.c を取り込む。`geforce_module_load` は gc-sections で落ちるので `gf4_state_bind` の stub は足さない。
- geforce_module.h を取り込む fixture の context は欄の名前で初期化していて、`display_data` を書く物は無い (gfx2_gf_route は `.display_state` だけ)。直さずに通る見込みで、落ちた時は fixture を欄に合わせる。
- gfx2_layer_module_inputs_geforce の変異の目印は GEFORCE_DEF_SOURCES の並び (`sys/dev/video/geforce/production.h sys/include/gfx_hal.h sys/hal/gfx/gfx_hal2.h`)。その行に触らない。
- build_sources・src_owner は ownership.mk の OWN_COMPILE の 2 行で合う。
- hdd_staging (`boot/boot_defs.h`・`tools/mkfat12.py`、どちらも触らない) は名指しに入らない。核の予算は核以外のファイルで決まるので値は動かない。全件の CI で確かめる。

固定。2 本のソースを sources に持って中身のハッシュ・行の並びに固定している検査は無い。`tools/ci/replay/move_map.json` は 2 本のパスを持つが、パスは変えない。

CI の影響選択は、.mk・生成物・核のソースに触るので全件 (full、288 件・343 構成) になる。手元で回すのは上の「直接」まで、全件は取り込みの CI に任せる (os32-land)。

## 9. 前提としない事

- OS32 はシングルタスク。表の貸し借りに排他・世代・参照の数えを足さない。部品は起動の間 pin されていて、表の寿命は部品の寿命で足りる。
- 構造を足さない。新しい型・新しい import・新しい KAPI・新しい部品は無い。足すのは部品の中の表 1 つ (20 B) と検査 1 本。
- 旧の振る舞いを保つ。計算のソースは変えず、呼ぶ所も変えない。
- 整数だけ。浮動小数点は使わない (2 本は今も整数だけ)。

## 10. 決まった事と未決

PM 決定 (2026-12-11、照合 r1 の後)。

- 段 2 を入れる時期は詳細4 の前 (sol の調べの推奨どおり)。
- N3 (`gfxmode geforce` の一時の書き換え) は採る。pc98emu の受入に入れる。
- K1 の 9,000 B は完了の条件。届かない時は PM へ返す。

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
- P2 K1 の揺れ: 約 9,760 B は全像の圧縮の比を掛けた概算で、この 2 本だけの圧縮率は測っていないと明記した。9,000 B は完了の条件に統一した (PM 決定。§1)。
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
