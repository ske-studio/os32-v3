# 表示のドライバを足す・直す時に手を入れる所を減らす

> 状態: **確定 (2026-12-27)**、実装中。起草 fable、レビュー sol・Opus、採否 Opus、PM が確定。行数は見込み。
> 範囲: (1) 種別の番号 (2) 表示の部品の読み込み (3) 供給の「表から引く」部分。Rage 128 の実装と、そのためだけの口は作らない。

## 1. 結論
数えるのは「部品で配る表示のドライバを 1 つ足す時に、既存の仕組みへ手で書き足す所」。

| 場面 | 前 | 後 |
|---|---|---|
| PC-98 に 1 つ足す | 22 か所 | 4 ファイル: `pgalloc.h` の 1 行、`gfx_selector.c` の表の行とその隣 (sync の配列・色の包み・要れば鍵)、`x_module.c` (約 35 行)、`GFX=` の選択肢 (`platform_bootgfx.h`) |
| PowerMac に 2 つ目を足す | 約 21 か所 | `pgalloc.h`・`display_provider.c`・`x_module.c` の 3 ファイルと、Rage 128 の最初の段に残る物 (§8) |
| 直す時 | V2 の口の一覧 2、V1 の口の一覧 3、選ぶ順 2、束の可否 2、種別と名前の対応 3 | どれも 1 |

- 前も後も要る物 (数に入れていない): `modules.mk` の 1 組、部品の ID とパス、imports の .def、`ownership.mk` の weak の行、機種の物理 (窓の予約と写像、失敗の時の戻し方)。
- 行: 差し引き 約 −200 (sys の下)。検査の新設は 0。KAPI・ABI・部品の版と `DISPLAY_FALLBACK_BACKEND` (§8) は変えない。

## 2. 種別の番号 — 元は `sys/kern/mm/pgalloc.h` の `LEDGER_SF_*`
足す時はここに 1 行。pref の値は「0 = 自動、ほかは種別の番号」。`GFX_PREF_AUTO` (0) だけを `display_provider.h` へ移す。

- `tools/prototypes/{cirrus,geforce,trident}_imports.def` の contracts からも `*_kind.h` の行を消す (替えは置かない。カーネルと部品は同じビルドで組み、起動の時に対で照合する)。
- 消す: `*_kind.h` 6 本と `GFX2_KIND_*` (`LEDGER_SF_*` に書き換える)、照合の宣言 12 行、`OS32_SURFACE_<装置>` 6 行 (木の中に使い手は無い)、`GFX_PREF_<装置>` 5、`GFX_VER_*` 5、`VER_GFX_*` 5、`gfx_get_backend_pref`。`GFX_VER_UNKNOWN` (0) は残す。
- `surface_query.c` は `if (!s->backend) return OS32_ERR_INVAL;`。値は供給の表から来るので上限は見ない。
- `pgalloc_surface.inc` の重なりの特例は、Trident の名指しを `sf->backend != other->backend ||` に替える。残りの条件 (同じ持ち主・両方 VRAM・UC・DISPLAY と CLIENT の対・同じ形) は変えない。今当たるのは Trident だけ。
- `userland/gshell/src/gx.rs` の注記の先を `sys/kern/mm/pgalloc.h` にする。
- やらない: `LEDGER_SF_*` の名前の付け替え (足す時の数は同じ)。`lease.c`・`surface_query.c` の PC98 (4 面の束) の名指しは、足す時に触らないので残す。

## 3. 部品の読み込み — 新設 `sys/hal/gfx/gfx_module.{h,c}`
```c
#define GFX_BACKEND_ABSENT { .name = "unavailable" }   /* modes が無いので選ばれない */
struct gfx_module {
    struct module_handle handle;
    GfxBackend *backend;      /* 公開先 (&gfx_backend_x) */
    const void *context;      /* 部品の入口の第 2 引数 */
    int (*started)(struct module_record *, u32 *exports);   /* 装置の続き。NULL 可 */
    GfxBackend candidate;
    bool registered;
};
int  gfx_module_load(struct gfx_module *m, const struct module_request *q);
void gfx_module_withdraw(struct gfx_module *m);
int  gfx_module_in_ro(const struct module_record *r, const void *p, u32 bytes);
```

**`gfx_module_load` の順** (戻り値 0 = 成功、ほかは `module_result`)
1. `handle.generation` が在れば `MODULE_BUSY`。
2. request を写し、`lifecycle.start` に共通の start を差す (detach は呼び手の物)。
3. `module_load`、続いて `loading = m` → `module_start` → `loading = 0`。失敗はその値を返す。
4. `module_exports` が NULL なら `MODULE_INIT_FAILED`。
5. ここまで成功した時だけ `*m->backend = m->candidate`。

**共通の start の順** (0 以外を返すと `module_start` が detach を呼ぶ)
1. 入口 (&candidate, context)。0 以外は `[gfx] module init rc=%d` を出してその値を返す (`module_start` が値を丸めるため。Trident の `stage=context` の行はこれに替わる)。
2. V1 の口: probe・init・child_defaults・query・shutdown・present_rect・set_palette・enter・leave は NULL 不可で text の中。ほかの関数の口は NULL か text の中。`direct_ops` は NULL か、RO の中で 6 口が NULL か text。
3. `candidate.v2` が在れば、RO の中である事と `gfx2_backend_check(v2, r)`。`candidate.v2_mod = r`。表は写さず部品の RO を直に指す (登録の間は部品の頁が返らず、外す時は `gfx2_lost_be` に替わる)。
4. `module_ref_acquire(handle, owner, MODULE_REF_REGISTRATION, 0)`、`registered = true`。
5. `started` が在れば呼ぶ。0 以外なら `gfx_module_withdraw(m)` してその値を返す。

2〜4 の失敗は `MODULE_INIT_FAILED`。登録の参照を取るのも返すのも `gfx_module.c` だけ。

- **`gfx_module_withdraw`**: `*backend` を「無い」に戻し、`registered` なら参照を返して false にする。2 回呼んでもよい。
- **`gfx2_backend_check`**: `backend_reg.c` の `be_check` の名前を変えて `gfx2_int.h` に宣言する。中の行は変えない。`geforce_module.c` の V2 の口の一覧と `gf_v2_kcopy` は消える。

**装置に残る物**

| 装置 | 読み込み | `started` | detach |
|---|---|---|---|
| cirrus | 文脈、request、今のログ | 無し | 登録済みで選択中なら断る → withdraw → 1 |
| trident | 資源・診断の初期化、request、今のログ | 下の順 | 観測点を外す → armed なら断る → adapter の登録解除 → 診断を消す → withdraw → 資源を返す (今と同じ順) |
| geforce | 出口の初期化、request、今のログ | `exports[2]` の観測点の表の登録 → 再起動の hook | 今の形のまま。`m.registered` なら断る。**withdraw は呼ばない** |

- trident の `started`: 名前とモードの確かめ → `restore_entry = exports[3]` → `exports[4]` が text の中か → 観測点の表の登録 → `exports[2]` の prepare → モードと診断の確かめ。どの失敗も診断の 2 つの変数を NULL にする。`exports[0]`・`exports[1]` の確かめは消す (版と text は読み込みの検査が見る)。
- trident の `context.backend` の初期値は `&m.candidate`。`gfx_module_load` が 0 を返した直後に `&gfx_backend_trident` へ替える。`arm` の `pinned` は `m.registered` を読む。
- geforce の `context.backend` は初めから公開先。`failed:` の後始末は消し、読み込みの失敗の枝 (今もある) の 1 か所で出口を全部消す。
- cirrus の fill_rect・blit・prepare の 3 条件と、prepare が要るという条件は消す (同じビルドの部品で崩れない)。
- `module_start` が start の成功の後で失敗した時: 公開の前なので後端は「無い」のまま。cirrus と trident は detach で外れ、geforce は断って隔離される (今と同じ)。
- やらない: request の定型を畳む事 (部品 19 本に同じ形、TASK_PPC_ALIGN_X86 §8 の段 12)。

## 4. 供給 — 新設 `sys/hal/gfx/provider.c`
機種は表を出す。最後の行が受け皿で、`.v1 = DISPLAY_FALLBACK_BACKEND` と書く。

```c
extern const struct gfx_provider *const display_table;   /* 実体は機種の中の static な配列 */
extern const u32 display_table_count;
```

`struct gfx_provider` に足す欄 (8 つ。どれも今の分岐の置き換えで使い手がある)

| 欄 | 意味 | 立てる行 |
|---|---|---|
| `const char *ver_name` | ver の GFX の名前 | "98"・"PEGC"・"Cirrus"・"GeForce"・"Trident"・"OF-fb" |
| `u8 bundle_role` | 束で貸す役 (0 = 無し) | pc98 = DISPLAY、of_fb = CLIENT |
| `bool client_before_init` | init の前に CLIENT を結ぶ | geforce・trident・of_fb |
| `bool auto_probe` | 自動の候補 (表の順) | cirrus・pegc |
| `bool init_by_query` | 初期化済みを `query(NULL)` で見る | geforce (probe は識別だけなので) |
| `u32 (*key)(void)` | 予約の鍵 (NULL = 既定) | pc98・trident・geforce・of_fb |
| `void (*cancel)(void)` | 選べなかった時の取り消し | trident |
| `int (*load)(void)` | 部品の読み込み | trident・cirrus・geforce |

共通の関数。名前と引数は今のまま、`*` の 3 つだけ新しい。**`v1` が NULL の行 (weak の後端がリンクされていない) は、引く・選ぶ・列挙のどれでも飛ばす。行が無い時は 0 か NULL を返す。**

- `display_provider_for(be)`: be が NULL なら NULL。`_by_kind(kind)`・`_ledger(be)`: 表を引く。
- `_bundle_ok(role, kind)`: 行が在り、`bundle_role` が 0 でなく、`role` と同じ時だけ 1。`_client_before_init(be)`: 行の欄。
- `display_provider_preference()`: 保存した値。`gfx_set_backend_pref(pref)`: `by_kind(pref)` が無ければ `GFX_PREF_AUTO`。`display_provider_pref_named(name)`*: `driver` が同じ行の kind、無ければ `GFX_PREF_AUTO`。
- `display_surfaces_ready(kind)`*: 台帳に DISPLAY と CLIENT の両方が在る。
- `display_provider_key(be)`: 行が無ければ 0。`key` が在ればその値。無ければ `return display_surfaces_ready(p->kind) ? LEDGER_OWNER_GFX : 0;`。0 なら `try_backend` は取得も probe もしない。
- `display_provider_probe(be)`: `be->prepare` が在れば呼ぶ → `modes` か `probe` が無ければ 0 → `be->probe()`。prepare の中身が在るのは trident と of_fb だけ。
- `display_provider_initialized(be)`: `init_by_query` なら `be->query && be->query(NULL)`、ほかは `!be->probe || be->probe()`。prepare は呼ばない。of_fb の probe は `of_fb_ready` なので、今の判定と同じ。
- `display_provider_cancel(be)`: 行と `cancel` が在れば呼ぶ。
- `display_provider_select(pref, legacy200, only, try_one)`:
  1. `only` が在れば `try_one(only)` の値を返す。
  2. 最後の行より前を表の順に見る。pref が 0 なら `auto_probe` の行、0 でなければ `kind == pref` の行を試す。
  3. 0 か `OS32_ERR_BUSY` はそのまま返す。
  4. ほかの失敗で pref が 0 でなければ `[gfx] <driver> stage=select rc=%d -> <最後の行の driver>` を 1 行出す。自動は pref が 0、組み込みの指定は受け皿か 0 なので出ない。
  5. 最後に受け皿を試してその値を返す。
- `display_provider_register_selected(device)`: device が NULL なら 0。今の PC-98 の形で ACTIVE を登録し、初めて成功した時だけ、ほかの行のうち「`auto_probe` か最後の行」で、鍵が 0 でなく `modes` と `probe` が在る物を flags 0 で登録する。`OS32_ERR_NOSYS` は 0 にして返す。
- `void display_provider_load_modules(void)`*: 表の順に、`load` が在り、`auto_probe` か `kind == pref` の行を読む。失敗しても次へ進む (各 load が自分の行を出す)。

**PC-98 に残る物**
- 表、sync の配列、色の包み 4 本。表の並びは trident・cirrus・geforce・pegc・pc98 (部品を読む順は今と同じ。自動の順と列挙の順も変わらない)。
- 鍵 3 本: pc98 は `LEDGER_MAX_OWNERS`。trident は `trident_resources_get()` が在る時だけ `trident_display_key()`。geforce は **`display_surfaces_ready(LEDGER_SF_GEFORCE)` の時だけ** `geforce_display_key()`。
- `cirrus_probe_allowed`: `display_provider_preference()` を読む。Cirrus の probe だけがここを呼ぶので、`cirrus_probed = 1` をここで付ける。`gfx_cirrus_probed` は残す。
- lifecycle.inc の init_failed・idle_safe・restore_fallback・raster_reset。`display_provider_ver_kind` は Cirrus 待ちの特例の後に `return display_provider_ledger(backend);`。
- `kernel_gfx_config.inc` の鎖は `pref = display_provider_pref_named(gfxmode); if (pref == LEDGER_SF_GEFORCE) pref = gfx_geforce_pref(GUI の値);` と `gfx_set_backend_pref(pref);`。
- `kernel.c` は `display_provider_load_modules();` の 1 行。`splash.c` は `display_provider_preference()` で控えて戻す。

**PowerMac に残る物**
- 表 1 行、of_fb の鍵 (今の条件)、OF の画面の引き取り (boot_reserve)、色と present の門、init_failed ほか。`gfx_backend_unsupported` を消す。
- `display_provider_ver_kind` は `return display_provider_ledger(b);`。`display_dual.c` の `a->kind ==` を消す (adapter は 1 つ)。

**`GFX=` の名前の検査**: `lib/bootjson.c` の `GFX_NAME` の名前の鎖を消す。知らない名前は、カーネルが自動として扱い、`gfxmode` は `platform_bootgfx.h` の表で断る。

**ver**: 両機種の `ver_backend.c` は `p = display_provider_by_kind(s->gfx_kind)` を引き、`p ? p->ver_name : NULL` を `ver_gfx_value` へ渡す。NULL は "unknown" と出る (今の文)。

## 5. 段の分け方と依頼のまとめ方
| 段 | 中身 | 大きさ | 先に要る物 |
|---|---|---|---|
| 1 | §2 のうち `GFX2_KIND_*`・公開の名前・照合・範囲・重なりの特例・`gx.rs` | 半日 | — |
| 2 | §3 | 1 日 | — |
| 3 | §4 の for・by_kind・ledger・bundle_ok・pref・名前で引く・client_before_init・ver の名前。`GFX_PREF_<装置>`・`GFX_VER_*` を消す | 1 日 | 段 1 |
| 4 | §4 の key・probe・initialized・cancel・select・register_selected・load_modules | 1 日 | 段 3 |

- **段 1+2 は 1 回の依頼にまとめてよい。** 触る行が重ならず、どちらも利用者に見える動きが変わらない。コミットは 2 つに分ける。
- **段 3+4 は 1 回にまとめる (分けない)。** 同じ 3 ファイルの続きで、分けると `gfx_get_backend_pref` を消した後の kernel.c・`pc98_boot_display.c`・表の並びに途中だけの形が要る。
- 2 回の依頼は順に出す (`registry.toml` と display_provider.c が重なる)。どちらも両機種を同じ候補で入れ、両機種の `make all` を回す。

## 6. 触るファイル
| ファイル | 変わり方 | 依頼 |
|---|---|---|
| `sys/platform/pc98/video/{pc98,pegc}_kind.h`、`sys/dev/video/*/*_kind.h` (6 本) | 消す | 1 |
| `sdk/include/os32/os32_surface.h`、`sys/kern/exec/surface_query.c`、`sys/kern/mm/pgalloc_surface.inc`、`userland/gshell/src/gx.rs` | §2 | 1 |
| `GFX2_KIND_*` の使い手 (trident/present.c、geforce/gf_v2_ops.c、pc98/video/{backend_pegc,pegc_v2}.c、両機種の display_dual.c と表) | 書き換えだけ | 1 |
| `sys/hal/gfx/gfx_module.{h,c}` | 新設 約 95 行 | 1 |
| `cirrus_module.c` / `trident_module.c` / `geforce_module.c` | 86 → 約 45 / 223 → 約 185 / 399 → 約 300 | 1 |
| `sys/hal/gfx/v2/{backend_reg.c,gfx2_int.h}` | 名前と宣言 | 1 |
| `sys/hal/gfx/provider.c` | 新設 約 110 行 | 2 |
| `sys/include/display_provider.h` | 欄 8、宣言 | 2 |
| `sys/platform/pc98/{gfx_selector.c,gfx_selector_lifecycle.inc,gfx_config.h,kernel_gfx_config.inc,ver_backend.c,kernel.c,splash.c,gfx_surfaces.c,platform_display_fallback.h}` | §4 | 2 |
| `sys/platform/powermac/{display_provider.c,ver_backend.c,display_dual.c}` | §4 | 2 |
| `sys/platform/{pc98,powermac}/display_bundle.c` | 消す | 2 |
| `lib/bootjson.c` | 名前の鎖を消す | 2 |
| `trident_display.h`・`cirrus_display.h`・`geforce_contract.h` | load の weak の宣言 1 行ずつ | 2 |
| `build/sources/common.mk`・`build/platform/*.mk`・`build/sources/ownership.mk` | 一覧の +2 −2、weak の +3 | 1・2 |
| 文書: KAPI_SPEC の surface の 2 行、`docs/design/{mm/pgalloc,exec/surface_query,sdk/include/os32/os32_surface}.md`、HAL_V2_DESIGN §11-7 (写しの 1 行)、ARCH_COMPAT_CONTRACT の AC-DISPLAY-2、TASK_PPC_ALIGN_X86 §8 の段 7、RAGE128_HAL §4 | 置き換え | 各回 |

## 7. 触る既存の検査と変異の目印 (新設 0)
**依頼 1 (段 1+2)**
- 固定の `*_kind.h` の include と `GFX2_KIND_*` を `LEDGER_SF_*` に書き換える。`tests/registry.toml` の sources の `*_kind.h` 135 か所は `sys/kern/mm/pgalloc.h` に置き換え、重複を消す (道具で一括)。
- `gfx_module.c` を一覧に足す検査は無い見込み (「無い」の後端が関数を指さず、load は gc-sections で落ちる)。リンクが落ちたら `gfx2_gf_detach.py`・`gfx2_video_order.py` に足す。
- 目印は動かない: `backend_reg.c` の行、`trident_direct_owner`、`gf_heat_direct_gui`、表の行の中の文字列。
- 回す: gfx_provider_boundary、gfx2_reserved_3d、gfx2_planar_budget、gfx2_session_switch、gfx2_of_session、gfx2_of_dac、gfx2_register_twice、gfx2_module_{abi,text}、gfx2_video_order、gfx2_video_caps、gfx2_gf_{heat,route,detach,display}、gfx2_{cirrus,pegc,trident}_draw、gfx2_pc98_bind、gfx2_candidate_window、hal_routes、層の検査。

**依頼 2 (段 3+4)**
- 一覧に `sys/hal/gfx/provider.c` を足す: `gfx_provider_boundary.py` (両機種)、`gfx2_pc98_bind.py` の SOURCES に 1 回 (UNITS と借りる検査はここから展開される)、`gfx2_planar_budget.py`、`gfx2_reserved_3d.py` (両機種)、`gfx2_of_session.py` の SOURCES (gfx2_of_dac も共用)。
- 固定に代役を足す: `gfx2_planar_budget.c`・`gfx2_reserved_3d.c` に `ledger_surface_find` (NULL を返す)、後者の PowerMac に `of_fb_ready` (0 を返す)。表の鍵の関数がリンクに残るため。
- `display_bundle.c` を外す: `gfx2_pc98_bind.py` の UNITS からは消すだけ。`gfx2_planar_landing.py`・`gfx2_planar_reserve.py` は `provider.c` に替え、固定に pc98 の 1 行の `display_table` を置く。registry の sources の 4 件 (planar 2 本・gfx2_pc98_bind・pc98_legacy) も直す。
- registry の sources に `gfx_selector.c` か `powermac/display_provider.c` を書く行へ `provider.c` を足す (約 24 件、道具で一括)。
- 固定の書き換え: `GFX_PREF_<装置>` → `LEDGER_SF_*`、`gfx2_trident_draw.c` の `gfx_get_backend_pref` → `display_provider_preference`。`pc98_boot_display.c` は load の代役 3 行を `display_provider_load_modules` の 1 行に、pref の代役を消す。`of_start.c` に kprintf の代役。`gfx_provider_boundary.c` の偽の `cirrus_probe` は `cirrus_probe_allowed()` を呼んでから今の値を返し、`np2_detect` の代役を足す。`tests/sound/pcm_default.py` に `display_provider_by_kind` の代役 1 行。
- 目印の付け替え:
  - `gfx2_probe_unready` (provider.c): `display_surfaces_ready(p->kind) ? LEDGER_OWNER_GFX : 0` → `LEDGER_OWNER_GFX` (面がそろう時の値は変わらない)
  - `gfx_repeat_enumeration`・`gfx_of_skip_register`: ファイルを provider.c に替えるだけ。文字列は同じ
  - `pegc_boot_prepare` (kernel.c): `    display_provider_load_modules();` の前に `gfx_prepare_backend();` を挟む
  - `gfx2_skip_unselected` (gfx_surfaces.c): 挿入側の `GFX_PREF_TRIDENT` → `LEDGER_SF_TRIDENT`
- 動かない目印: `gfx_ver_premature_target` (`!gfx_cirrus_probed()` は残る)、`gfx2_of_missing`、表の行の中の文字列。表は欄を足すだけにし、`.sync = cirrus_sync, .fixed_scan = true,`・`.sync = geforce_sync, .scan_pool = GFX2_POOL_VRAM,`・`.apply_palette = geforce_session_palette, .driver = "geforce"`・PowerMac の `.scan_pool = GFX2_POOL_SYSMEM, .driver` と `.driver = "of_fb",` の並びを保つ。
- 回す: 依頼 1 の一式に、gfx2_planar_{landing,reserve}、gfx2_pc98_{pixels,window}、pc98_legacy、gfx2_plan_actual、pcm_default、ppc_fb_band、collection_contract を足す。

## 8. 残す違いと理由、やらない事
- 窓の予約と写像、失敗の時の戻し方、`display_dual.c`、Cirrus 待ちの特例: 装置の番地・98 の出力の切り替え・文字の面の持ち方が機種で違う。
- やらない (得が小さい): sync の配列と色の包みを共通へ、`gfx_foreground_*`・`gfx_owner_exit` の PowerMac の空の 3 本。
- **Rage 128 の最初の段に残る物**:
  - `DISPLAY_FALLBACK_BACKEND` を初期値だけに残し、ほか 8 か所を「表の最後の行」を返す関数に替える。
  - PowerMac の `display_provider_load_modules()` の呼び出し。置く所は root の mount の後・`gfx_boot_reserve` の前 (RAGE128_HAL §6)。
  - PowerMac の `GFX=` の読みと、`platform_bootgfx.h` の選択肢。
  - PowerMac の `display_provider_builtin_pref` を 0 から `LEDGER_SF_OF_FB` にする。0 のままだと、`auto_probe` の行が増えた時に組み込みの画面の指定が Rage 128 を選ぶ。`active_pref` の比べと目印 `gfx2_of_missing` も一緒に見る。

## 9. 受入 (利用者の入口から)
- 両機種で同じ手順: 起動 → `ver` の GFX の行 → `gfxmode list` → 一覧に在るモードを `gfxmode test` → GUI を開いて Settings の表示の頁 → 閉じて文字の画面へ戻る → もう一度 `ver`。
- PC-98 (NP21/W、pc98emu): 上に加え、`gfxmode` で `GFX=` を書いて再起動。自動・`pegc`・`pc98`・`cirrus` の 4 通り。`[cirrus] module rc=...` の行が今と同じ所に出る。選べない装置を明示した時は `[gfx] <名前> stage=select rc=... -> pc98` が出て 98 で動く。
- PC-98 実機 (Ra266、節目): `GFX=geforce` と `GFX=trident`。カーネルと部品を一緒に入れ替える。
- PowerMac (QEMU の HDD 起動、ppc_gui_accept の手順): 同じ手順。`ver` は `OF-fb <幅>x<高さ>x8 bpp`。`GFX=` の選択肢は空なので、保存と再起動の手順は無い。G4 は台帳の行のまま。

## 10. 組んで確かめる事
1. 固定が上の一覧だけでリンクできるか。層の検査が `display_table` の宣言と weak の 3 行で通るか。
2. `gf_backend_v2` が部品の RO に入る事 (今の検査が同じ条件を見て通っているので、通る見込み)。
3. registry の sources を `pgalloc.h` に替えた時に、差分から選ばれる検査の数。
4. 新設の 2 ファイルの設計書は足さず、この文書とソースの頭の注記で足りる。
