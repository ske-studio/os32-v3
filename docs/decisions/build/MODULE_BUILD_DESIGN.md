# 部品 (.mod) の組み方を両機種で 1 つの規則にする (mod-build)

> 状態: **現行 (2026-12-23)** — 起草 fable、レビュー Opus・sol・os32powerpc、採否 PM
> 決定: U112 (組み方を先に揃える)・U107 (基本全部そろえる)・U104・U110 (装置の名前の部品)・U106 (PowerMac の sqlite.mod)。

## 0. 結論
- 部品は表 `sys/conf/modules.mk` の行で宣言し、規則 `build/module.mk` (make の define/eval、1 本) が両機種で同じ手順で組む: import の生成 → 本体 → slots・stubs・kexports・provider_types → リンク (VA 0、`--emit-relocs`) → tools/mkmod.py。機種の違いは §4 の変数 7 本とマクロ 1 つに閉じる。
- 規則に載せる: PC-98 の kcg・pcm86・pcm・fm・opna・v86・cirrus・trident、PowerMac の awacs と、これから足す装置の部品 (e82557・lgy98・gem・atapi・usb・ohci・usbkbd・usbmouse・xgip)。手書きのまま: fep (両機種)・sqlite (両機種)・geforce・kdebug・hwdev。lan・cd・usb は置き換わる段で行になる。
- 組んだ部品は両機種とも出力の置き場の直下の `<名前>.mod` (PC-98 は build/out/<名前>.mod と r1、PowerMac は build/out/ppc-powermac/<名前>.mod)。.o・生成物・.elf は今と同じ `<名前>/` の下。
- 今の木: PC-98 の部品の mk 13 本 554 行 + PowerMac 3 本 115 行、x86 のリンクスクリプト 14 本 (名前と注の外は同じ)、tools/module_schema.py は 18 行で枠 32。移す 9 本の mk 約 320 行と .ld 8 本が、規則 約 60 行と表 約 100 行になる。

## 1. 部品を 1 つ足す時に触る所
| 触る所 | 要る理由 | 減らす案 |
|---|---|---|
| sys/conf/modules.mk の行 (§2) | 組む物の宣言 | — |
| tools/module_schema.py の `COMPONENTS` の行 | 番号・道・記号・上限 | 表の ID 列は持たない (規則は名前で引く、§3) |
| tools/prototypes/<名前>_imports.def (PowerMac で常駐の口が違えば `.powermac.def`) | import の表 | 生成器の入力のヘッダは depfile で足り、mk の手書きの一覧 (`*_DEF_SOURCES`) は無くなる |
| 常駐の受け口のソース (PC-98 は sys/conf/features/<機能>.mk の `C_FEATURES`、PowerMac は機種のソースの一覧) | 受け口は kernel の物 | features の `MODULE_FEATURES`・`MODULE_MK_*` (29 行) と build/sources/order.mk の `MODULE_ORDER_LEGACY` は M1 で消える |
| sys/include/config.h の `SYS_<名前>_MOD` | 読む道 | 案: module_schema.py から出す表の道を使う (この設計ではやらない) |
| 媒体の一覧: PC-98 は build/core.yaml・build/kernel.mk の `KERNEL_PAIRED_MODULES`・tools/pc98_in2_image.py、PowerMac は `KB_ROOT_<名前>`・`ROOT_MANIFEST` の規則・tools/ppc/install_packages.py の `required` | 配る物 | `KERNEL_PAIRED_MODULES` は M4 で `MOD_BUILT` から作る。PowerMac の分は N2 (§11) |
| build/sources/ownership.mk | 新しい置き場の持ち主 (`OWN_DIRECTORY`) だけ | 生成物の行・組むソースの行は規則が出す (§6) |
| build/targets/x86-pc98.mk の手の一覧 3 つ (`MODULE_PROVIDER_OBJS` と初回の順の 2 つ) | — | 規則の `MOD_OBJS` に替えて 0 に (M1) |
| tests/registry.toml の検査の `sources`、tests/registry.config_sources.toml (道具で作り直す)、docs/05_drivers.md | 検査と文書 | — |

## 2. 表 (sys/conf/modules.mk)
`MODULES += <名前>` の順が kernel に kexports.o を入れる順。名前は module_schema.py の道 `/boot/<名前>.mod` と同じ。
| 列 `MOD_<名前>_…` | 中身 | 省いた時 |
|---|---|---|
| `ON` | 機種 (`pc98`・`powermac`) | 必須 |
| `NEED` | 像の旗 `FEATURE_<旗>` の名前。**全部が 1 の時だけ**組む (AND) | 条件なし |
| `SRCS` | 本体のソース (.c・.S)。**リンクの順**。.o は `<名前>/<basename>.o` | 必須 |
| `CFLAGS` | 部品だけの `-D` | 無し |
| `LDFLAGS` | `--gc-sections -u <記号>`・`--defsym` | 無し |
| `LIBS` | .o の後ろに並べる .a・.o (遅延の `=` で書いてよい。§3 の末尾の 1 行がリンクの前提に結ぶ) | 無し |
| `RESIDENT` | `<名前>_imports.h` を読む常駐のソース (生成物への依存と `-I` が付く) | 必須 |
| `OWNER` | 生成物の層と持ち主 `<層>|<持ち主>` | `デバイス固有実装|<名前>` |
| `MK` | 手書きの mk。在れば規則は使わず、その mk をこの位置で include するだけ | 規則で組む |
```make
MODULES += fm
MOD_fm_ON := pc98
MOD_fm_NEED := FM
MOD_fm_SRCS := $(addprefix sys/dev/sound/fm/,fm_body.c fm_adpcm.c fm.c opn_probe.c opn_chip.c)
MOD_fm_CFLAGS := -DOS32_FM_MODULE
MOD_fm_LDFLAGS := --gc-sections -u fm_module_ops
MOD_fm_LIBS = $(OPNA_KERNEL_ARCHIVE)
MOD_fm_RESIDENT := sys/dev/sound/fm/fm_module.c
MODULES += awacs
MOD_awacs_ON := powermac
MOD_awacs_NEED := EXEC
MOD_awacs_SRCS := $(addprefix sys/dev/sound/awacs/,awacs_body.c awacs_codec.c awacs_hw.c)
MOD_awacs_LDFLAGS := --gc-sections -u awacs_module_ops
MOD_awacs_RESIDENT := sys/platform/powermac/snd_boot.c
MODULES += lgy98        # nic S4。ne2000_io.asm は NASM なので規則の外 (build/platform/pc98.mk に規則 1 つ) で組み、LIBS に置く
MOD_lgy98_ON := pc98
MOD_lgy98_NEED := PC98_DEVICES
MOD_lgy98_SRCS := $(addprefix sys/dev/net/ne2000/,lgy98_body.c lgy98.c nic_lgy98.c ne2000.c ne2000_ring.c)
MOD_lgy98_LIBS = $(BUILD_OUT)/lgy98/ne2000_io.o
MOD_lgy98_RESIDENT := sys/dev/net/ne2000/lgy98_module.c
MODULES += gem          # PowerMac。gem_body.c・gem_module.c は仮の名。link の像 (LINK=1・EXEC=0) は今どおり常駐に組む
MOD_gem_ON := powermac
MOD_gem_NEED := LINK EXEC
MOD_gem_SRCS := sys/platform/powermac/gem_body.c sys/platform/powermac/nic_gem.c $(addprefix sys/dev/net/gem/,gem_mac.c gem_phy.c gem_reset.c gem_ring.c gem_rx.c gem_tx.c)
MOD_gem_RESIDENT := sys/platform/powermac/gem_module.c
MODULES += geforce      # 手書きの部品の行 (この 4 行だけ)
MOD_geforce_ON := pc98
MOD_geforce_NEED := GEFORCE
MOD_geforce_MK := build/geforce-module.mk
```
- PC-98 の行の順は今のリンクの順に固定: kdebug hwdev sqlite fep cd kcg fm opna pcm86 pcm v86 lan cirrus geforce trident usb (usb は `NEED` 無し。今も無条件)。移す前の部品と手書きの部品は `MK` の行で同じ位置に置く。
- PowerMac の行は M1 では awacs だけ。fep・sqlite は build/targets/ppc-powermac.mk の今の include のまま (生成だけを使う像・機種で違う mk を `MK` の行で書けない)。
- 機種で値が違う行は make の式で書く (例: PowerMac にも opna.mod を足す時は `ON := pc98 powermac` にし、`OPNA_KERNEL_ARCHIVE` を機種ごとに定義する。usb の `NEED` は PowerMac だけ `USB EXEC`)。
- 1 ファイルだけの旗は行の下に target 固有の変数で書く。pcm の `PCM_DIAG_FLAG` (`-DSND2_REFILL_DIAG`) は、TICK_PROBE の時 build/kernel-objects.mk が同じ `-D` を kernel の旗に足しているので書かない。

## 3. 規則 (build/module.mk の全文)
```make
include sys/conf/modules.mk
$(foreach v,MOD_BUILT MOD_OBJS MOD_COMPILED MOD_INCS MOD_OWN_GENERATED MOD_OWN_IMPORT_PROVIDER,$(eval $(v) :=))
MOD_GENS = --kapi-abi-gen $(shell python3 -c 'import json; print(json.load(open("sdk/kapi.json"))["version"])') --layout-gen $(shell sed -n 's/^\#define OS32_MEMORY_LAYOUT_GENERATION \([0-9]*\).*/\1/p' sdk/include/os32/os32_generations.h)
.PHONY: mod-missing-depfile
mo = $(MOD_OUT)/$(1)
mn = $(mo)/$(1)
mod_w = $(or $(MOD_$(1)_OWNER),デバイス固有実装|$(1))
mod_gen = $(addprefix $(mn)_,imports.h imports.json import_slots.c import_stubs.S provider_types.c kexports.c)
mod_objs = $(addprefix $(mo)/,$(addsuffix .o,$(basename $(notdir $(MOD_$(1)_SRCS))))) $(mn)_import_slots.o $(mn)_import_stubs.o
mod_deps = $(mod_gen) $(MOD_STAMP) sys/conf/modules.mk build/module.mk
mod_on = $(and $(filter $(PLATFORM),$(MOD_$(1)_ON)),$(if $(strip $(foreach f,$(MOD_$(1)_NEED),$(if $(filter 1,$(FEATURE_$(f))),,x))),,1))
define mod_cc      # $(1) 名前、$(2) ソース。endef の前の空行は要る (foreach が規則をつなぐ)
$(mo)/$(basename $(notdir $(2))).o: $(2) $(mod_deps)
	$$(MOD_CC) $$(call MOD_CFLAGS,$$(MOD_$(1)_CFLAGS)) -I$$(@D) -c $$< -o $$@

endef
define mod_pack    # $(1) 名前、$(2) 出力の置き場
$(2)/$(1).mod: $(mn).elf $(mn)_imports.json $(mn)_provider_types.o $(call MOD_PACK_DEPS,$(2)) tools/mkmod.py tools/module_schema.py sdk/target_profile.py sdk/kapi.json sdk/include/os32/os32_generations.h build/module.mk
	@mkdir -p $$(@D)
	python3 -B tools/mkmod.py --target $(ARCH)-$(PLATFORM) --module $(1) --elf $$< --metadata $(mn)_imports.json $(call MOD_PACK_ARGS,$(2)) $$(MOD_GENS) -o $$@

endef
define mod_rule    # $(1) 名前
$(mod_gen) &: tools/prototypes/$(1)_imports.def $(wildcard tools/prototypes/$(1)_imports.$(PLATFORM).def) tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/module_schema.py sdk/kapi.json $(if $(wildcard $(mn)_imports.d),,mod-missing-depfile)
	@mkdir -p $$(@D)
	python3 -B tools/gen_sqlite_imports.py --module $(1) --target $(ARCH)-$(PLATFORM) --out-dir $$(@D) --depfile $(mn)_imports.d
$(foreach s,$(MOD_$(1)_SRCS),$(call mod_cc,$(1),$(s)))
$(mn)_import_slots.o $(mn)_provider_types.o $(mn)_kexports.o: $(mo)/%.o: $(mo)/%.c $(mod_deps)
	$$(MOD_CC) $$(call MOD_CFLAGS,-Werror) -I$$(@D) -c $$< -o $$@
$(mn)_import_stubs.o: $(mn)_import_stubs.S $(mod_deps)
	$$(MOD_CC) $$(CFLAGS_MACHINE) -c $$< -o $$@
$(mn).elf: $(mod_objs) $(MOD_LDSCRIPT) sdk/link/generations.ld
	$$(MOD_LINK) --emit-relocs $$(MOD_$(1)_LDFLAGS) -e $(1)_module_init -T $(MOD_LDSCRIPT) $(mod_objs) $$(MOD_$(1)_LIBS) -o $$@
$(foreach d,$(MOD_DEST),$(call mod_pack,$(1),$(d)))
$(call mod_register,$(1),$(mn)_kexports.o)
MOD_OBJS += $(mod_objs) $(mn)_provider_types.o $(mn)_kexports.o
MOD_INCS += -I$(mo)
MOD_COMPILED += $(MOD_$(1)_SRCS) $(filter %.c %.S,$(mod_gen))
MOD_OWN_GENERATED += $(foreach f,import_slots.c import_stubs.S provider_types.c,$(mn)_$(f)|$(mod_w)) $(mn)_imports.h|$(mod_w)|module_import|$(mn).elf $(mn)_kexports.c|$(mod_w)|kernel_exports
MOD_OWN_IMPORT_PROVIDER += $(mn)_import_stubs.S|$(mn)_imports.json
-include $(patsubst %.o,%.d,$(mod_objs) $(mn)_provider_types.o $(mn)_kexports.o) $(wildcard $(mn)_imports.d)
endef
$(foreach m,$(MODULES),$(if $(call mod_on,$(m)),$(eval MOD_BUILT += $(m))$(if $(MOD_$(m)_MK),$(eval include $(MOD_$(m)_MK)),$(eval $(call mod_rule,$(m))))))
# 機種の mk の末尾 (LIBS の中身を定義する mk を全部読んだ後) に 1 行 `$(mod_libs_deps)` を書く
mod_libs_deps = $(foreach m,$(MOD_BUILT),$(if $(MOD_$(m)_MK),,$(if $(value MOD_$(m)_LIBS),$(if $(strip $(MOD_$(m)_LIBS)),$(eval $(MOD_OUT)/$(m)/$(m).elf: $(filter %.o %.a,$(MOD_$(m)_LIBS))),$(error MOD_$(m)_LIBS expands to nothing)))))
```
- `MOD_BUILT` はこの像で組む部品の名前 (手書きの行も入る)。番号は表に持たず、tools/mkmod.py に `--module <名前>` を足して `COMPONENTS` の道 `/boot/<名前>.mod` の行から引く (約 5 行。`--module-id` は手書きの規則の為に残す)。
- `LIBS` は規則を読む時点では未定義の事がある (`OPNA_KERNEL_ARCHIVE` は後から読む build/os32snd.mk が決める)。レシピは走る時に展開し、前提は `mod_libs_deps` が後から結ぶ。書いたのに空へ展開された行は止める。
- 生成器の入力のヘッダは depfile が持つ (今の PowerMac の形に揃える)。depfile だけが無い時は次の make で作り直す (build/fep-common.mk と同じ考え)。
- 生成した C は `-Werror` を足して組む (PC-98 の今の形。PowerMac は kernel の旗に既に在り、重なるだけ)。stub は両機種 `$(CFLAGS_MACHINE)` (PowerMac は `KB_MACHINE` と同じ並びに `-MMD -MP` が付くだけ)。
- x86 のスクリプトは新しい `build/x86-module.ld` 1 本 (build/ppc-module.ld と同じ形: `ENTRY` を書かず `-e`、`KEEP(*(.data.*_import_slots))`)。移した部品の `build/<名前>-module.ld` はその段で消す。

## 4. 機種で違う所 (機種の mk が build/module.mk を読む前に決める)
| 名前 | x86-pc98 | ppc-powermac |
|---|---|---|
| `MOD_OUT`・`MOD_DEST` | `$(BUILD_OUT)`・`$(BUILD_OUT) $(R1_OUT)` | `$(KB_OUT)`・`$(KB_OUT)` (像ごとに 1 つ) |
| `MOD_CFLAGS` (遅延。`$(1)` = 部品の旗) | `$(CFLAGS_BASE) -Os $(1) $(INC_KERNEL) -I.` | `$(KB_FLAGS) $(1)` → M1 のコミット b で `$(KB_FLAGS) -fno-common $(1)` |
| `MOD_LDSCRIPT`・`MOD_STAMP` | `build/x86-module.ld`・`build/config.mk` | `build/ppc-module.ld`・`$(KB_GEN)/stamp build/targets/ppc-powermac.mk` |
| `MOD_PACK_ARGS`・`MOD_PACK_DEPS` (`$(1)` = 出力の置き場) | `--vmkernel $(1)/vmkernel.lz4`・`$(1)/vmkernel.lz4` | 空・`tools/ppc/module_rela.py` |
| `MOD_CC`・`MOD_LINK` (M1 の間だけ) | `$(CC)`・`$(MODULE_LD) $(MODULE_LDFLAGS) -Map=$(@:.elf=.map)` | a: `$(KB_CC)`・`$(PPC_CROSS_DIR)/bin/powerpc-elf-ld` → b: PC-98 と同じ式。b の後は変数をやめて規則に直に書く |
```make
define mod_register   # x86-pc98: kexports.o を 2 つの kernel へ、常駐の受け口 (通常と R1) に依存と -I
C_KERNEL_OBJ += $(2)
R1_OBJECTS += $(2)
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(2)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KERNEL_OBJ_PREFIX)$(s:.c=.o) $(R1_OBJ)/$(s:.c=.o)): $(mod_gen)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KERNEL_OBJ_PREFIX)$(s:.c=.o) $(R1_OBJ)/$(s:.c=.o)): private CFLAGS_BASE += -I$(mo)
endef
define mod_register   # ppc-powermac
KB_EXTRA += $(2)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KB_OUT)/$(s:.c=.o)): $(mod_gen)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KB_OUT)/$(s:.c=.o)): private KB_TU_FLAGS += -I$(mo)
endef
```
- **旗の決まり**: 部品の C は kernel の旗の変数 (PC-98 は `CFLAGS_BASE`、PowerMac は `KB_FLAGS`) を名前で引いて組む。写し・`filter-out`・別の並びを作らない。struct の形を変える旗 (PowerMac の普段の像の `USB_STAT_DIAG`、PC-98 の診断の像の旗) は kernel の旗に在るので部品にも届く。部品だけの旗は足すだけ。kernel の旗が変われば `MOD_STAMP` で部品も組み直す。
- 最適化は `MOD_CFLAGS` の中 (PC-98 は `-Os`、PowerMac は kernel の `-O2` のまま)。PowerMac で `-Os` にしない理由は §9 の 3。
- PC-98: build/targets/x86-pc98.mk の今の include の行を `include build/module.mk` に替え (build/usb-module.mk の行も表へ)、手の一覧 3 つに `$(MOD_OBJS)` を使い、`$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: sys/conf/modules.mk` を足す (`PROFILE_MAKEFILES` は build/ の下しか拾わない)。
- PowerMac: `include build/ppc-awacs-module.mk` の行を `include build/module.mk` に替える (同じ位置。fep・sqlite の後、build/ppc-root-pair.mk の前 — そこの規則が `KB_EXTRA` を読む時に展開する)。`KB_SELECT_MK += sys/conf/modules.mk build/module.mk`。監査 (`audit`) の `-I$(AWACS_OUT)` は `$(MOD_INCS)` に。snd_boot.o の `-DPM_SND_LOAD_TEST` は今の 1 行のまま残す。`KB_ROOT_AWACS`・`KB_ROOT_FEP` は `$(KB_OUT)/awacs.mod`・`$(KB_OUT)/fep.mod` に (fep は手書きの mk の出力の行を直すだけ)。

## 5. 今の部品
| 部品 | 扱い | 外れる所 |
|---|---|---|
| kcg・pcm86・pcm・cirrus・trident | 規則 | 無し (slots・stubs が最後で、今の `*_OBJS` の順を `SRCS` に写せる) |
| fm・opna | 規則 | `LIBS` (build/os32snd.mk の `layout.ok` への依存の行はそこに残す)。opna は `OWNER := デバイス固有実装|soft_opna`、`LDFLAGS` に `--defsym memcpy=kmemcpy --defsym memset=kmemset` |
| v86 | 規則 | `OWNER := 機種固有実装|pc98` |
| awacs | 規則 | 無し |
| fep (両機種) | 手書きのまま | PowerMac は mmu.o がリンクの先頭、生成物が 2 つ多い、生成だけを使う像が在る。直すのは PowerMac の出力の道だけ (M1) |
| lan・cd・usb | 手書き (`MK`) のまま、置き換わる段で行へ | lan → e82557 (nic S3)・lgy98 (S4)、cd → atapi (C1)、usb → usb・ohci・usbkbd・usbmouse・xgip (U2b・U3)。build/e82557-module.mk・lgy98-module.mk・usb-parts.mk・atapi-module.mk は作らない |
| geforce | 手書き (`MK`) | 旗の組が 2 つ、slots・stubs がリンクの途中、同じソースを常駐にも組む、受入用の像 (`GEFORCE_ACCEPT`) |
| sqlite (両機種)・kdebug・hwdev | 手書き | gnu89・softfloat・生成物 10 本 / 別の生成器・生成物が木の中 |
- usb-split の 6 本 (usb・ohci・usbkbd・usbmouse・xgip・atapi) は行だけで足せる。xgip の .S は `SRCS` に書ける (規則は .c と同じ旗で gcc に渡す)。

## 6. 所属・依存・並列
- 規則が出す行: 生成物 5 本の層と持ち主 (`MOD_OWN_GENERATED`)、stub と imports.json の対 (`MOD_OWN_IMPORT_PROVIDER`)、組むソース (本体と生成物 4 本、`MOD_COMPILED`)。PowerMac は像ごとに make を回すので、置き場 2 つ (ppc-powermac・ppc-kboot/link-sh) の分が自然に出る。
- 読む側 (M1): tests/support/product.py の `layer_inventory` が、両機種で `MOD_OWN_GENERATED`・`MOD_OWN_IMPORT_PROVIDER` を `make_values` で読んで表に足す (今 PowerMac の `KB_GENERATED_OWNERS` を読むのと同じ形。食い違えば落とす)。組むソースは今ある仕組みで足りる: build/sources/ownership.mk に `OWN_COMPILE_SET += MOD_COMPILED|<全部の構成>` の 1 行。
- 固定の行 (移した部品の `OWN_GENERATED` 5・`OWN_IMPORT_PROVIDER` 1・生成物の `OWN_COMPILE` 4・ソースの `OWN_COMPILE`、PowerMac は置き場ごと) は M4 で消す。それまでは同じ値が 2 か所に在るだけで食い違わない。手書きの部品の行は残る。
- 依存: .o は生成物の全部・`MOD_STAMP`・表・規則に依存し、ヘッダは `-MMD` の .d。表を触ると規則に載る部品の全部が組み直しになる (ccache に当たる)。
- 並列と clean: 生成は `&:` で 1 回。部品ごとに置き場が別で、共有する一時ファイルは無い。出力は全部 `MOD_OUT`・`MOD_DEST` の下で、今の clean で消える。

## 7. 段
| 段 | 中身 | 通す条件 |
|---|---|---|
| M1 | 規則・表・`build/x86-module.ld`・mkmod の `--module`・`layer_inventory`・`OWN_COMPILE_SET` の 1 行。kcg (PC-98) と awacs (PowerMac) を移す。PC-98 の他の部品は `MK` の行。PowerMac の awacs.mod・fep.mod を置き場の直下へ。**コミット a**: 今の旗のまま移す。**コミット b** (PowerMac だけ): `$(CC)` (ccache) と `$(MODULE_LD) $(MODULE_LDFLAGS)` への切り替え、`-fno-common` | a・b それぞれで下の比較が同じ |
| M2a | 音: pcm86・pcm・fm・opna | 同じ |
| M2b | v86・cirrus・trident | 同じ |
| M4 | 後片付け: 固定の所属の行、`KERNEL_PAIRED_MODULES` を `MOD_BUILT` から、docs/08_build.md §8-2・docs/05_drivers.md、診断の像の比較を 1 回 | 同じ + 診断の像 |
(fep を移す段 M3 は無い。番号は詰めない。)
- **比較**: 基点と HEAD を別の作業木で、同じ `OS32_BUILD_COMMIT` と `SOURCE_DATE_EPOCH` を渡して組む (tools/build_compare.py と同じ渡し方)。
  - PC-98: `python3 -B tools/ci/sep_identity.py --work <空の置き場>` (build/out の .o .elf .bin .mod .lz4 .a を道で対にする)。.elf だけが違い .mod と kernel が同じなら可 (スクリプトを 1 本にした分)。
  - PowerMac: sep_identity は ppc-kboot の 6 像の .o しか見ないので、手で sha256 を比べて報告に貼る — 製品 (`make ARCH=ppc PLATFORM=powermac all`) と 6 像 (`PPC_IMAGES`) の PPCKERN.ELF・.mod・root、救済 FD (`fd-media`) の PPCKERN.ELF、C-GUI の像 (`PPC_C_GUI=1`)。.mod は道が変わるので名前で対にする。root の像が時刻で変わる時は中のファイルごとに比べる。
  - 診断の像 (M4 で 1 回): PC-98 の `make kernel-usb-stat-diag`・`make kernel-tick-probe`・`GEFORCE_ACCEPT` の 3 値。
- 違いが出たら理由を書いて PM へ (止まる)。b の `-fno-common` は、今の awacs の .o に COMMON が無いので変わらない見込み。
- 並べ方: M1 が先。M2a・M2b・nic S3 以降・usb-split は表の別の行を触るだけなので、1 本ずつ取り込めば並べて進められる。

## 8. ほかの設計との順
- nic-split (docs/decisions/network/NIC_MODULES_DESIGN.md、S0〜S2 は木に在る): S3 は build/e82557-module.{mk,ld} を作らず、行 lan (`MK`) を規則の行 e82557 に替える。S4 は行 lgy98 と NASM の規則 1 つ。どちらも M1 の後。
- usb-split (docs/decisions/usb/USB_PARTS_DESIGN.md): U2b・U3・C1・P1・P2 は既に「mod-build M1」を前提に書いてある。そのまま。
- PowerMac: `KB_ROOT_*` の行を触るのは M1 だけ。A2 はその上 (M1 が先)、C0・A3 は M1 と並べてよい。sqlite S1 の mk (build/ppc-sqlite-module.mk) は M1 の後に PowerMac の側で合わせる: 出力を `$(KB_OUT)/sqlite.mod` に、`$(CC)` と `MOD_CFLAGS` を引く形に、§9 の 3。
- 音の枝の PowerMac の opna.mod: M2a の後なら行の `ON` を足すだけ。先に入るなら手書きで入れ、M2a で行にする。

## 9. PowerMac の PM の 3 件
1. 像ごとの sqlite3.c の組み直し: 規則に鍵つきの置き場は作らない。部品は `$(CC)` (build/config.mk が ccache を通す) で組むので、2 つ目の像からは ccache に当たる。数字は sqlite の mk を合わせる段で `ccache -s` の差と所要を 1 回測る (**未測定**)。
2. `-fno-common`: PowerMac の `MOD_CFLAGS` に入れ、規則に載る全部の部品に付ける。PC-98 には付けない (今の map で 16 本の内 8 本に COMMON が在ってバイトが変わる。x86 のスクリプトは COMMON を .bss に置くので困っていない)。手書きの sqlite の規則は、`MOD_CFLAGS` を引く形に直すまで VFS の 1 行を残す (消すと `-fcommon` に戻る)。
3. `-Os` と `_restgpr_*_x`: os32powerpc の案 (c) を採る。`_restgpr_*_x` を呼ぶ 8 本 (os32_sqlite_vfs・os32_sqlite_module・softfloat_abi・divdi3・f64_to_i64・f64_to_ui64・s_roundPackToF64・s_normRoundPackToF64) だけ `-O2`、sqlite3.c は `-Os` のまま (S1 の実測の像 469,308 / 524,288 B)。規則に載る部品は `-O2` なので起きない。新しい部品を足す段で `nm -u` に `_savegpr_`・`_restgpr_` が無い事を見る。

## 10. 触る検査 (回す物は スキル os32-touched-checks で引く。下は直しが要る物)
| 段 | 検査 | 直す所 |
|---|---|---|
| M1 | awacs_boot・kkc_link | 部品の道 (tests/sound/awacs_boot.py の `MOD` と imports.json の道、tests/input/kkc_link.py の fep.mod) |
| M1 | include_layers・link_layers・build_sources・src_owner・x86_pcat_common_compile | `layer_inventory` の読み足し。固定の行を前提にした所が無いかは M4 で確かめる |
| M1 | block_module_pairs・deploy_generation・ppc_hdd_install_7450・config_sources_current | mkmod と build/targets/x86-pc98.mk が入力。registry.config_sources.toml を作り直す |
| M2a | opna_kernel_link・opna_module | 変異 2 つ (`undefined`・`libgcc`) の目印を表の `MOD_opna_LIBS` の行に作り直す |
| M2b | gfx2_layer_module_inputs・v86_mouse_pack | cirrus・trident の変異 3 つは、mk の一覧が無くなるので、規則の depfile を読む行 (`-include … _imports.d`) を消す変異 1 つに作り直す。geforce の 2 つはそのまま |
| 全段 | build_identity・x86_media_build・ppc_media_build | 直し無し |

## 11. N2 (配る物の一覧) との境
- この設計が約束する事: 出力は置き場の直下の `<名前>.mod`、`MOD_BUILT` がこの像で組む部品の名前。
- N2 の側: 一覧は手書きの行で持ち、「`MOD_BUILT` に在る部品が一覧に行を持つ」を検査で見る。PowerMac の fep・sqlite は表に無いので、N2 でその 2 つを `MOD_BUILT` に足す 1 行を include の所に書く。`KB_ROOT_*`・`ROOT_MANIFEST`・install_packages.py の整理は N2。

## 12. 未確認 (実装の段で確かめる。ビルドも検査も回していない)
- `build/x86-module.ld` 1 本と `-e` で .mod が今と同じになる事、`-u`・`-Map` の位置を替えたリンクが同じになる事 (M1 の比較で分かる)。
- `RESIDENT` が空の行で `mod_register` の規則の行が通るか (全部の行で必須にしてあるので当たらない)。
- `KERNEL_PAIRED_MODULES` の順が生成物 (generations-manifest.json など) に出るか。出るなら M4 で今の順を保つ式にする。
- PowerMac の root の像が同じ `SOURCE_DATE_EPOCH` で同じバイトになるか。
- `Inventory` を直に読む検査が、移した部品の固定の行を前提にしていないか (M4 で消す前に見る)。
- ccache の効きの数字 (§9 の 1)。
