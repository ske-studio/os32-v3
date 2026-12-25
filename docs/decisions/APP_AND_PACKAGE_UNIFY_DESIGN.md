# 命令・アプリの組み方と、配る物の一覧を、両機種で 1 つにする (N2、確定設計)
出所: fable 起草、Opus・sol のレビュー、PM の採否 (2026-12-23 確定)
> 状態: **実装中 (2026-12-23)** — C0 (PowerMac の荷物の自動分割)・A3 (命令表と両機種の規則)・A2 (PowerMac の中間物の置き場) 済み。後続段は §7 の順で進める。

基準は e0f3e7b71。付録 A (命令)、B (置き場)、C (root) は必要時に設計調査の台本 `gen_appendix.py` で成果物・make の記録・root.iso から作る (台本と 2026-12-23 の出力 `APPENDIX.r2.md` は、リポジトリの外の PowerPC の PM の作業置き場 `~/os32-tmp/run/ppc-n2-design/`。`sites.py` は同 `run/lanbulk-3-speed/`)。救済 FD・物理 CD・C-GUI の調査像には別の木の成果物も含む。B2 で同じ基点から取り直し、awacs.mod の有無と PPC_ROOT_DIAG=1 の構成を確認する。

| 略号 | ファイル |
|---|---|
| PM | `build/programs.mk` |
| PU | `build/ppc-user.mk` |
| PMK | `build/targets/ppc-powermac.mk` |
| IB | `build/ppc-install-boot.mk` |
| IP | `tools/ppc/install_packages.py` |
| DY | `userland/deploy.yaml` |
| CY | `build/core.yaml` |
| PY | `build/packages.yaml` |
| AC | `build/app.conf` |

## 0. 決まり
- **バイトが変わらない段は、機種ごとの今のコマンド列・入力の順・道をそのまま出す。** 揃えるのは「変わる段」(C0・C1・C3・C2) でだけ。
- 1 つにする物は 3 つ: (1) 命令の名前の並びと例外の行 (`build/apps.mk`)、(2) 配る物の行 (DY・CY・PY に `machines:`)、(3) 荷物と root を作る道具 (`mkpkg.py --plan --machine`)。規則の型 (`APP_RULE`) は機種ごとに 1 つずつ持つ。
- 段の順: **C0 → A3 → A2 → B1 → B2 → C1 → C3 → C2** (§7)。

## 1. 分割前の構成
- 両機種で組む命令は **65 本** (付録 A。PC-98 の .bin 186 本、PowerMac 65 本、PowerMac だけの名前は 0)。内訳は userland/cmds/*.c の 28 本 (v86 は userland/cmds/pc98/)、utils 24 本、system 5 本 (install・cdinst・lz4・gfxmodes・gfxdiag)、diag 5 本 (sndl_test・fep_meta_test・pcm_test・pcm_play・lanbench)、sh・shell・mucom。
- リンクの入力は機種で違う (付録 A の「入力の順」)。PC-98 は `CRT NANO <名>.o [--start-group <.a…> --end-group] -lc -lgcc`、PowerMac は `CRT <名>.o <.o…> [<.a>] -L… NANO -lc -lgcc`。例: cfg は PC-98 が libos32cfg.a・libos32msg.a、PowerMac が cfg の .o 7 本 + os32_msg.o。imgview・imgconv は PowerMac が `$(PPC_CLIENT_OBJ)` の全部 (cfg 7・host 3・utf8)。hclip・hdate・lpr・wget は host の .o 3 本。
- **ヘッダの値が機種で違うのは 3 本だけ** (付録 A の末尾): cdinst (heap 2097152 / 0)、install (heap 262144 / 0)、sh (heap 0・stack 0・launcher / heap 131072・stack 65536・宣言なし)。api は両機種とも全部 109 (mkos32x が下限に上げる)。
- 配る CD (images/os32_install.iso) から起動した時の root は **fdroot** (`physical-install-elfs`、PMK の `physical-install-elfs` の `PPC_RESCUE_FLAGS` + build/ppc-fd-root.json − /etc/netcd.cfg)。ramroot (build/ppc-ram-root.json、`private-iso`) は受入の像の root。中身は付録 C (製品 34・link-sh 19・救済 FD 20・物理 CD 20・C-GUI 32 ファイル)。
- C0 の前の荷物: MINIMAL.PKG 101 ファイル (118 項目)、MINIMAL2.PKG 91 ファイル (93 項目)。元の道と一覧の行の対応は付録 B (ソースの木のまま 114、build/out を共用 4、`{user}` 66、`{out}` 1、行なし 7、木に同じ中身が無い 2)。
- `write_packages(prune=True)` (tools/mkpkg.py の write_packages) は出力先のほかの *.PKG を消す。`unified()` (tools/ppc/boot_media.py の unified) と IB は、C0 の前は PowerMac の荷物の名前を決め打ちしていた。

## 2. 段 C0 — 荷物を自動で分ける (最初に出す。これだけで実装できる)
**目的**: PowerMac の荷物が 128 項目を超えても、手で MINIMAL3 を足さずに済むようにする。A・B を待たない。中身の振り分け (NORMAL・DEBUG) は変えない (C1)。

**変える所 (製品 3 ファイル)**

1. `tools/ppc/install_packages.py`
   - installer_packages の import に `split_files` を足す。
   - MINIMAL の生成を次に替える (BOOT.PKG の行はそのまま)。`files`・`manuals` の作り方は変えない (変異の目印 3 本 `for path in utilities:`・`('/sys/lib/libos32snd.shlib', sound),`・`('/usr/bin/sndl_test.bin', diag),` が在る)。
     ```python
     names = ['PLAN.BIN', 'BOOT.PKG']
     for name, part in split_files('MINIMAL', files + manuals):
         (cd/f'{name}.PKG').write_bytes(build_pkg(name, 1, part, False, version))
         names.append(f'{name}.PKG')
     (cd/'packages.list').write_text('\n'.join(names) + '\n')
     ```
   - `__main__` (置き場へ移す所): `packages.list` を読んで名前の順に移し、置き場の `MINIMAL*.PKG` のうち一覧に無い物を消し、**最後に** `packages.list` を移す (make の目標なので最後)。
2. `build/ppc-install-boot.mk`
   - HD_PACKAGES の目標を 1 つのファイルにする (`&:` をやめる)。依存の行とレシピの文字はそのまま (変異の目印 `$(KB_SND_BINS) $(KB_UTIL_BINS) LICENSES/utils.txt docs/manpages` が在る)。
     ```make
     HD_PKG_LIST := $(HD_DIR)/packages.list
     $(HD_PKG_LIST): <従来の依存>
         <従来のレシピ>
     $(BOOT_ISO): $(HD_PKG_LIST) $(HD_MEDIA_FILES)
     HD_MEDIA_ARGS = $(HD_MEDIA_FILES) $$(sed 's|^|$(HD_DIR)/|' $(HD_PKG_LIST))
     ```
     `HD_MEDIA_ARGS` を使うのは PMK の `BOOT_ISO` のレシピ 1 か所だけなので、シェルの置換で足りる。並びは今と同じ (PLAN.BIN・BOOT.PKG・MINIMAL.PKG・MINIMAL2.PKG…)。
   - `install-product-packages: $(HD_PKG_LIST)`。
   - install-inputs で `mkdir -p` の次に `rm -f "$(INSTALL_INPUTS_DIR)"/*.PKG` を足し、PKG の cp 3 行を `for f in $$(grep '\.PKG$$' $(HD_PKG_LIST)); do cp $(HD_DIR)/$$f "$(INSTALL_INPUTS_DIR)/$$f" || exit 1; done` に。既存の ELF 2 行はそのまま (目印 `cp $(PPC_PHYSICAL_OUT)/PPCKERN.ELF`)。
3. `tools/ppc/boot_media.py の unified`: `'PPC': sorted([*ppc.glob('*.PKG'), ppc/'LOADER.ELF', ppc/'PPCKERN.ELF'])`。BOOT.PKG・MINIMAL.PKG が無ければ ValueError。今の 5 本は名前の順なので並びは変わらない。

cdinst・install・mkpkg.py は変えない (cdinst は連番を欠けるまで読む、userland/system/cdinst.c の pkg_series_count)。

**検査の追従 (6 ファイル)**

| ファイル | 変える所 |
|---|---|
| tests/support/media.py | `ppc_pkg_series(folder, base)` を足す (base.PKG・base2.PKG… を欠けるまで読み、項目をつないで返す)。x86_verify の 5 本固定を「ELF 2 本 + BOOT.PKG + MINIMAL の連番 1 本以上」に |
| tests/infra/ppc_install_media.py | verify の originals を `hdd/packages.list` の .PKG から。install alias は一覧の全部。内容の比較は BOOT はそのまま、MINIMAL は連番をつないだ物 = `expected` ∪ `manuals`、並びの末尾 = `list(manuals)`、各 PKG は flags 0・128 項目以下 |
| tests/support/ppc_hdd_install.py の install | `{"BOOT.PKG", "MINIMAL.PKG"}` が在る事に |
| tests/system/ppc_sndl_product.py の package、tests/gfx/gfx2_gfxdiag_image.py の verify、tests/support/fixtures/gfx2_draw_abi/media.py の powermac_media | `MINIMAL.PKG` 1 本読みを `ppc_pkg_series` に |
| tests/registry.toml | ppc_install_media の expect の文。変異を 1 本足す: IP の `split_files('MINIMAL', files + manuals)` を `split_files('MINIMAL', files + manuals, 10**6)` に → build_pkg が 128 項目超で止まる (tools/mkpkg.py の build_pkg) |

- **変わる物**: PowerMac の MINIMAL.PKG (101 ファイル + 説明書の先頭 約 10 本で 128 項目)、MINIMAL2.PKG (残りの説明書 約 81 本)、`hdd/packages.list` (新)、powermac の boot.iso、images/os32_install.iso の PPC/。root.iso・PPCKERN.ELF・PRODUCT.ELF・BOOT.PKG・PLAN.BIN と PC-98 の全部は不変 (cmp)。HDD に入るファイルの集合と中身は同じ。
- **完了条件**: (1) `IMAGE=powermac` を組み、`python3 tools/mkpkg.py --list` で各 PKG が 128 項目以下、2 本のファイルの和が基点の MINIMAL + MINIMAL2 と同じ (道と sha256)。(2) 上の「不変」を cmp。(3) 6 構成が組める。(4) 設計調査の台本 `sites.py` で週次の差し込みを確かめる。ppc_install_media は週次専用。C0 では例外として手元で新しい変異とともに確認し、PR に `--weekly-rows` を付ける。受入 (PR に書く): QEMU で cdinst の Minimal → HDD 起動 → `ver`・`man ls`。
- **C1 で捨てる行**: IP の上の 5 行と `manuals` の組み立てだけ。`packages.list`・掃除・boot_media の glob・`ppc_pkg_series` は C1 でもそのまま使う。

## 3. 組み方 (段 A3・A2)
### 3-1. 表 `build/apps.mk` (新、両機種が include)
```make
APPS_cmds   := $(basename $(notdir $(wildcard userland/cmds/*.c)))
APPS_system := lz4 gfxmodes gfxdiag
APPS_diag   := sndl_test fep_meta_test pcm_test pcm_play lanbench
APP_ONLY_v86 := pc98
APP_NAMES = $(foreach g,cmds system diag,$(foreach n,$(APPS_$(g)),$(if $(filter-out $(PLATFORM),$(APP_ONLY_$(n))),,$(n))))
$(foreach g,cmds system diag,$(foreach n,$(APPS_$(g)),$(eval APP_DIR_$(n) := userland/$(g))))
APP_CF_cfg.pc98       := $(INC_libos32cfg)
APP_GRP_cfg.pc98      := $(LIBCFG_OBJ) $(LIBMSG_OBJ)
APP_DEP_cfg.pc98      := userland/lib/cfg/libos32cfg.h
APP_CF_cfg.powermac   := -Ibuild/out/gen/i18n
APP_IN_cfg.powermac    = $(filter $(PPC_CLIENT_DIR)/userland/lib/cfg/%,$(PPC_CLIENT_OBJ))
APP_DEP_cfg.powermac   = $(MSG_HEADERS)
APP_GRP_sndl_test.pc98      = userland/x86/sndl_fault.o $(LIBDIR)/libos32sndl.a
APP_IN_sndl_test.powermac   = $(APP_ODIR)/sndl_fault.o $(APP_ODIR)/libos32sndl.a
APP_DEP_sndl_test.pc98     := userland/diag/sndl_midi.inc
APP_MK_sh.powermac := --stack 65536 --heap 131072
```
- 行の変数は 4 種: `APP_CF_<名>.<機種>` (足す旗)、`APP_IN_<名>.<機種>` (本体の .o の後ろに並べる入力)、`APP_GRP_<名>.pc98` (`--start-group` の中)、`APP_DEP_<名>.<機種>` (足す依存)。値は付録 A の「入力の順」「旗」をそのまま写す (tar・lz4・wget・imgconv・imgview・lpr・hclip・hdate・gfxdiag・gfxmodes が同じ形で並ぶ)。
- `APP_ONLY_<名>` は機種 1 つだけ。代入の行の後ろに注記を書かない (値に空白が残る)。`.powermac` の行のうち PU の変数を使う物は `=` (後から決まる)。
- 表に入れない物: PC-98 だけの .bin 121 本と PowerMac の探針 (付録 A の末尾の 2 行)、utils (build/utils.mk の今の型)、mucom (build/mucom.mk)、gshell。lib/lz4_prog.o・lz4_lib.o・microtar_prog.o・microtar.o・x86/sndl_fault.o・ppc/sndl_fault.o・gfxdiag_legacy*.o を作る行は機種の .mk に今のまま残す (PM の `lib/lz4_prog.o`・`lib/microtar/microtar_prog.o`・`userland/system/gfxdiag_legacy.o`、PU の `sndl_fault.o`・`lz4_lib.o`・`microtar.o`・`gfxdiag_legacy_nosys.o`)。
- sh・shell・install・cdinst は規則を機種ごとに今のまま残す。表が持つのは mkos32x の引数だけ (`APP_MK_sh.powermac` と AC)。

### 3-2. 規則の型 (機種ごとに 1 つ)
PC-98 (PM に置く)。行を持つ名前だけ規則を作る。行の無い cmds は今の型の規則 (PM の `userland/cmds/%.elf`、`-MT $@` で .elf を直に作る) のまま、行の無い diag・system は今の `DEFINE_TEST`・wildcard のまま:
```make
define APP_RULE
$(2)/$(1).o: $(2)/$(1).c $$(APP_DEP_$(1).pc98) | $$(ABI_CONTRACT_ORDER)
	$$(CC) $$(PROGRAM_FLAGS) $$(APP_CF_$(1).pc98) -c $$< -o $$@
$(2)/$(1).elf: sdk/link/app.ld $$(CRT0_OBJ) $(2)/$(1).o $$(APP_IN_$(1).pc98) $$(APP_GRP_$(1).pc98)
	$$(LD) $$(PROGRAM_LDFLAGS) -o $$@ $$(CRT0_OBJ) $(2)/$(1).o $$(APP_IN_$(1).pc98) $$(if $$(APP_GRP_$(1).pc98),$$(LGRP_BEG) $$(APP_GRP_$(1).pc98) $$(LGRP_END)) -lc -lgcc
endef
$(foreach n,$(APP_NAMES),$(if $(strip $(APP_CF_$(n).pc98)$(APP_IN_$(n).pc98)$(APP_GRP_$(n).pc98)),$(eval $(call APP_RULE,$(n),$(APP_DIR_$(n))))))
```
PowerMac (PU に置く、`ifeq ($(IMAGE),powermac)` の中)。リンクは今の共通の規則 (PU の `PPC_USER_LINK`) を使い、2 つ目の filter に `%/libos32sndl.a` を足すだけ:
```make
APP_ODIR = $(PPC_USER_OUT)
define APP_RULE
$$(APP_ODIR)/$(1).o: $(2)/$(1).c $$(APP_DEP_$(1).powermac) $$(SDK_KAPI_HDR) build/ppc-user.mk | $$(APP_ODIR)
	$$(CC) $$(PPC_USER_FLAGS) $$(APP_CF_$(1).powermac) -Iuserland/lib -Iuserland/lib/host -MMD -MP -c $$< -o $$@
$$(APP_ODIR)/$(1).elf: $$(APP_IN_$(1).powermac)
PPC_USER_APPS += $$(APP_ODIR)/$(1)
endef
$(foreach n,$(APP_NAMES),$(eval $(call APP_RULE,$(n),$(APP_DIR_$(n)))))
```
- eval の中は make の変数・自動変数を全部 `$$` で書く (`$(1)`・`$(2)` だけ 1 つ)。シェルの変数はレシピに無い。同じ .o を作る規則は 1 つ (消す行: PM = cfg・tar・wget・imgconv・imgview・lpr・hclip・hdate の .o と .elf の規則、`userland/system/lz4.o`・`lz4.elf`、`DEFINE_TEST` の sndl_test・gfxdiag・gfxmodes の 3 行。PU = sndl_test・lanbench・man・df・ime・fep_meta_test・osriview・imgconv・imgview・gfxmodes・gfxdiag・pcm_test・pcm_play の .o と .elf の規則、`PPC_CMDS` の定義から hclip・hdate・lpr・wget の .elf の行までの塊 (上の「残す」物は除く)。PMK = `PPC_CMD_NAMES`。memstat・atadeny・learnprb・gfx2ext・gxlayer・gxcur・gxfull・paldac は探針なので残す)。
- 旗の `-I` だけが今と違う名前 (PowerMac の imgview・gfxdiag・gfxmodes・mucom の compile.o など、付録 A の `--I…`) は型の旗に寄せ、cmp が違った名前だけ `APP_CF` に今の旗を書く。
- .d: PC-98 の行を持つ名前は今も `-MT` 無しの明示規則なので .d の形は変わらない。PowerMac は置き場が同じ (A3) なので古い .d をそのまま読める。A2 で置き場を移す時は古い .o・.d を読まない (新しい道に無い)。
- .bin: AC を読む 6 行 (PM の `%.bin`) を `define APP_CONF_SH` (引数 = AC の鍵) に出して apps.mk に置き、PM の `%.bin` と PowerMac の .bin 規則が同じ断片を使う。PowerMac の規則は `python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf … $$_decl $(APP_MK_$*.powermac)` で、A3 では宣言 (gfx・cui) だけを AC から取る (heap・launcher は C2)。PU の `%.bin` の名前の決め打ち (gfxmodes・gfxdiag・osriview・imgview) が消える。paldac・gxfull・MPEG は探針なので今の行のまま。

### 3-3. 展開の例
| 名前 | PC-98 | PowerMac |
|---|---|---|
| less | 型を通らない。PM の `userland/cmds/%.elf`: `$(CC) $(PROGRAM_FLAGS) -MT userland/cmds/less.elf -c userland/cmds/less.c -o userland/cmds/less.o` → `$(LD) $(PROGRAM_LDFLAGS) -o userland/cmds/less.elf $(CRT0_OBJ) userland/cmds/less.o -lc -lgcc` | `$(CC) $(PPC_USER_FLAGS) -Iuserland/lib -Iuserland/lib/host -MMD -MP -c userland/cmds/less.c -o $(PPC_USER_OUT)/less.o` → PU の `PPC_USER_LINK` `$(PPC_USER_LINK) -o …/less.elf CRT …/less.o $(PPC_USER_LIBS)` |
| cfg | `$(CC) $(PROGRAM_FLAGS) $(INC_libos32cfg) -c userland/cmds/cfg.c -o userland/cmds/cfg.o` → `$(LD) … -o userland/cmds/cfg.elf $(CRT0_OBJ) userland/cmds/cfg.o $(LGRP_BEG) $(LIBCFG_OBJ) $(LIBMSG_OBJ) $(LGRP_END) -lc -lgcc` | `$(CC) $(PPC_USER_FLAGS) -Ibuild/out/gen/i18n -Iuserland/lib -Iuserland/lib/host -MMD -MP -c userland/cmds/cfg.c -o …/cfg.o` → `… -o …/cfg.elf CRT …/cfg.o <cfg の .o 7 本> <os32_msg.o> $(PPC_USER_LIBS)` |
| sndl_test | `$(CC) $(PROGRAM_FLAGS) -c userland/diag/sndl_test.c -o userland/diag/sndl_test.o` → `$(LD) … -o userland/diag/sndl_test.elf $(CRT0_OBJ) userland/diag/sndl_test.o $(LGRP_BEG) userland/x86/sndl_fault.o build/out/lib/libos32sndl.a $(LGRP_END) -lc -lgcc` | `… -c userland/diag/sndl_test.c -o …/sndl_test.o` → `… -o …/sndl_test.elf CRT …/sndl_test.o …/sndl_fault.o …/libos32sndl.a $(PPC_USER_LIBS)` |
| install | 規則は PM の `install.bin` のまま。.bin は `mkos32x … --api 101 --heap 262144` (AC) | 規則は PU の `PPC_INST_SRC` のまま。.bin は `mkos32x … --target ppc-powermac` (C2 の後は `--heap 262144` が付く) |
| sh | 規則は PM の `sh.bin` のまま。.bin は `--api 105 --launcher` | 規則は PU の `sh.bin` のまま。.bin は `--target ppc-powermac --stack 65536 --heap 131072` (C2 でも変えない) |

cfg の os32_msg.o は今 `$(PPC_USER_OUT)/cfg.elf` の依存に別の行で足されている物なので、`APP_IN_cfg.powermac` に付録 A の順で書き足す。

### 3-4. A2 — PowerMac の置き場を枝分かれに
`APP_ODIR = $(PPC_USER_OUT)/$(patsubst userland/%,%,$(2))` (cmds・system・diag)、utils は `UTIL_DEST := $(PPC_USER_OUT)/cmds` (PC-98 の `userland/cmds` と同じ)。shell.bin・sh.bin・install.bin・cdinst.bin・libos32snd.shlib・mucom-build/・探針・c-gui/ は今の場所。一覧の glob `{user}/cmds/*.bin` を両機種で同じ行にするための段で、変わるのは中間物の道だけ。**A3 を先にする**: A3 の後なら A2 は `APP_ODIR`・`UTIL_DEST` の 2 行と、道を書いている PMK の `PPC_CMD_NAMES と関連する出力`・IB の `HD_PKG_LIST`・tests の追従になる (逆順だと PU の上の約 40 の規則の道を直してから A3 で消す)。A2 は PMK が mod-build と重なるので、その初版の後。

## 4. 一覧 (段 B1・B2)
### 4-1. 行の形と置き場 (B1)
```yaml
    - host: "{user}/cmds/less.bin"
      guest: /bin/less.bin
      tags: [base]
    - host: {pc98: build/out/mucom-build/mucom.bin, powermac: "{user}/mucom-build/mucom.bin"}
      guest: /bin/mucom.bin
      tags: [programs]
    - host: "{out}/v86.mod"
      guest: /boot/v86.mod
      tags: [core]
      machines: [pc98]
```
- `machines:` が無い行 = 両機種。host は 3 通り: (a) そのまま (ソースの木の物と、機種に依らない build/out の messages.db・unicode.bin・kkc.dic・kkc.con)、(b) `{user}`・`{out}` (機種ごとの成果物)、(c) 機種 → 道の表 (置き場の形が機種で違う物だけ: mucom、辞書 `assets/fep.db` / `{out}/hdd/FEP.DB`)。
- 置き場は PY の `machines:` に既定を書き、make が `--dir` で上書きする: pc98 = `{user: userland, out: build/out}`、powermac = `{user: build/out/ppc-powermac/user, out: build/out/ppc-powermac}`。
- **置換の関数は 1 つ**: `tools/deploy_manifests.py` の `host_for(entry, machine, dirs)`。`load_merged(relpaths=None, include_host_only=False, machine='pc98', dirs=None)` (今の 2 引数は保つ) が `machines:` で行を絞り、host を解決済みの文字列にして返す。PY の `files:`・`boot`・`fd:`・`roots:` を読む `plan_packages` も同じ関数を呼ぶ。タグ・重複・exclude の確かめは絞った後。既定が pc98 なので、今の呼び手は呼び方を変えずに今と同じ道を受け取る。
- 今の道と行の対応は付録 B。B1 で動かす道は 2 つ: PowerMac の settings.db を `$(KB_OUT)/settings.db` に (IB の `HD_SETTINGS`、PY の `settings.db` の行を `{out}/settings.db` に)、部品は `{out}/<名前>.mod` (mod-build が出す)。足す行は 7 つ (付録 B の「行なし」: awacs.mod・/etc/motd・shino16.kcg・shino16.txt・powermac-bsd.txt は `machines: [powermac]`、BOOT の 2 つは IP が作るので行にしない)。
- B1 は `.mod` の行が出揃った後に、印と置き場を付ける台本 (何度でも回せる) で当てる。PowerMac はまだ計画を使わないので両機種ともバイト不変。
- mkpkg.py に足す引数は 3 つ: `--machine <名>`、`--dir <鍵>=<道>`、`--root-json <root の名前>`。`--plan`・`--check-plan`・`--fd-args`・`--fd-inputs` はそのまま。
- 計画の problems に足す行は 2 つ: 「glob が 0 件」(今は mkpkg.py の `if not live: continue` で通る)、「machine が powermac なのに host が userland/ の .bin・.shlib」(x86 の成果物が PowerMac の荷物に入るのを止める)。

**B1 で決めた事 (PM、2026-12-24、実装前の照合から)**
- **`{bound}` を足す**: PowerMac の部品 (.mod) と kdebug.bin は、`{out}` の物をそのまま入れると荷物の中身と違う。カーネルとの組の印 (tools/ppc/root_pair.py の bind_module) を付けた物が入るため。行は両機種とも `{bound}/<名>` と書く。pc98 = `build/out`。powermac は B1 では `build/out/ppc-powermac` (まだ使わない)、C1 で印を付けた写しの置き場 `$(HD_DIR)/bound` に替え、写しを作る make の規則を 1 本足す (KB_ELF に依る)。IP の sqlite.mod の印付けはこれに吸収する。
- 計画に足す行は awacs.mod・gem.mod・/etc/motd・shino16.kcg・shino16.txt・powermac-bsd.lz4 (`machines: [powermac]`)。boot.hfs・plan.bin は IP が作るので行にしない。
- tests/support/impact.py の revision_media_inputs は host の表を読めるようにし、表の時は全部の機種の値を入力に数える。`{…}` で始まる物は生成物なので、今 build/out の行を扱っているのと同じに扱う。

### 4-2. root (B2)
PY に `roots:` を足す。中身は**今の root.iso の一覧 (付録 C) から写す**。
```yaml
roots:
  ramroot: {add: [<build/ppc-ram-root.json の 13 行の guest>]}
  fdroot:  {add: [<build/ppc-fd-root.json の 6 行の guest>]}
```
- `mkpkg.py --plan PY --machine powermac --root-json ramroot` が今の json と同じ形 (guest → host) を出す。make は `build/ppc-*-root.json` を読んでいた所 (PMK の `ROOT_MANIFEST と physical-install-elfs`) でこの出力 (`$(KB_OUT)/root-template.json`) を読む。**その先は変えない**: PMK の `ROOT_MANIFEST` の足し引き (shell.bin・kdebug.bin・system.cfg・fep.mod・awacs.mod・installer・mucom の 5 + 3 ファイル)、`KB_ROOT_BINS`・`KB_GUI_BINS`・`PPC_ROOT_DIAG`・`ROOT_SYS_BIN`、物理 CD の `del d["/etc/netcd.cfg"]`、motd (`mkroot_image.py --motd`)、`ROOT_MANIFEST`・`PPC_UNICODE`・`KB_ROOT_BINS=` の受入の上書きは今のまま。`--root-add`・`--root-drop` は作らない。
- root.iso・fd.iso・boot.iso・PPCKERN.ELF は不変 (cmp)。消えるのは json 2 つ。
- json を読んでいる 7 ファイルの追従: tests/support/ppc_fixture.py の diagnostic_media・link_media・hwb_media・palette_media、tests/system/ppc_configured_nap.py の verify、tests/system/ext2_format_shell.py の product、tests/system/ppc_netcd.py の media は tests/support に置く 1 つの関数 (`--root-json` を呼ぶ) に替える。tests/support/impact.py の revision_media_inputs、tests/infra/collection_contract.py の verify_deleted_paths・verify_fixed_plans、tests/infra/landing_evidence.py の verify_media_ancestor・verify_candidate_fetch は入力の一覧を PY に替え、impact.py は基点の木に json が在れば今どおり読む (古い基点との差分を引けるように)。変異 2 本 (json を書き換える物) は PY の `roots:` に付け替える。

**B2 で決めた事 (PM、2026-12-24)**
- `roots.*.add` の host は、配備の行 → 荷物の `files:` → `fd.only` の順に guest (fd.only は fd 名) で引く。/etc/netcd.cfg は `fd.only` の行の host を機種別の表にして引く (HDD には配らない)。
- 起動 root の一覧は今の json (ramroot 16 行・fdroot 6 行) から写す。

## 5. 荷物と root を揃える (段 C1・C3・C2)
### 5-1. C1 — PowerMac の荷物を計画から作る
- IB の `$(HD_PKG_LIST)` のレシピを 2 行にする: `mkpkg.py --plan build/packages.yaml --machine powermac --dir user=$(KB_SH_OUT) --dir out=$(KB_OUT) --output $(HD_DIR)` (古い *.PKG を消す) → IP (BOOT.PKG・PLAN.BIN を書き、`packages.list` を置き場の *.PKG から作る)。IP は「root.iso = カーネルに埋めた root」「PRODUCT.ELF の pair・build ID」の確かめと BOOT だけになる。PY の `boot` は `machines: [pc98]`。
- 依存: 荷物は `APP_NAMES`・`UTIL_NAMES` の .bin と、配備の行だけに名前がある物・`$(KB_ELF)` に依る (glob の行が指す物を先に組む)。`mkpkg.py --fd-inputs` と同じ役の出力は作らない。
- **GUI.PKG**: DY の標準フォント 5 本 (`/usr/share/fonts/`、機種に依らない) に印を付けないので、PowerMac にも GUI.PKG が出来、cdinst の Normal・Full が通る (userland/system/cdinst.c の report_missing_packages は変えない)。
- tests/support/media.py の ppc_hdd_additions の写し (`ppc_hdd_additions`) を消し、期待は `expand_plan(machine='powermac')` から引く。
- HDD に入る道が変わる物: `/bin/{lanbench,pcm_test,pcm_play}.bin` → `/usr/bin/` (DEBUG)、`/sys/licenses/ubase/license` → `LICENSE`、`/sys/licenses/mucom88/os32.txt` → `README.OS32`、`/bin/in2_test.bin` → `/usr/bin/` (NORMAL)、`/sys/licenses/padmap/{license,os32.txt}` → `{LICENSE,README.OS32}`、`/fonts/shino16.txt` は今のまま + `/usr/share/fonts/` の 5 本 (GUI)。Minimal で入る物は PC-98 と同じ集合 (core・base) になり、今 Minimal で入っている命令・説明書は Normal に移る。PowerMac は鍵盤が USB だけなので、例外として usb・ohci・usbkbd・usbmouse は core に入れる (PC-98 は programs)。

**C1 で決めた事**
- C-GUI の試験像も HDD の荷物は製品と同じ計画から作る。sqlite.mod と fep.mod の生成規則を起動 root の収録条件から分け、root には従来どおり入れない。
- GUI の字形の束は PC-98 と同じ生成規則を両機種から読む。荷物の作成時は部品と kdebug.bin の印を PPCKERN.ELF と照合する。

### 5-2. C3 — 配る CD の起動 root を PC-98 の起動 FD に揃える
- `roots.fdroot` を `{from: [minimal], exclude: <fd: と同じ並び>, rename: <fd: と同じ並び>, add: [/fonts/shino16.kcg, /fonts/shino16.txt]}` にする。exclude・rename は PY の `fd:` (PY の `fd`) の並びを YAML の参照で共用し、`/boot/awacs.mod` (音、PC-98 の opna.mod と同じ理由) を足す。フォント 2 つは PowerMac に ROM の字形が無いので残す。/etc/netcd.cfg・/etc/system.cfg・motd は今の make の足し引きのまま。
- 見え方の変化 (CD・救済 FD から起動した直後): 増える = grep・cfg・/etc/filetype・settings.tsv・settings.db・sfloat.txt、部品のうち FD に載る物。減る = mucom と曲のデータ・許諾、format.1・hdprep.1 (PC-98 の起動 FD にも無い)。
- 8.3: `/etc/filetypes` は 9 文字で tools/mkroot_image.py の check_collision が止めるので、`fd:` と同じ `/etc/filetype` で載せる。HDD へ写す時に正規名へ戻す表 (userland/system/install.c の `fd_renames`・`fd_map_to_hdd`、今は `#ifndef PLATFORM_INSTALL_ROOT_FILE` の中) を PowerMac でも通す: 表の直前の `#ifndef` を表と関数の外へ出し、fd_map_to_hdd の呼び出しを両機種で同じにする。PC-98 の行 (vmkrnl.lz4・boot_hdd・loader_h・fmgen) は PowerMac の root に無いので当たらない。**PC-98 の install.bin は不変 (cmp で確かめる。違えば「変わる物」に足して PC-98 の FD 導入を受入に入れる)。**
- ramroot (受入の像) は揃えない。
- 1 MiB は今どおり tools/ppc/root_pair.py が止める。C3 の完了条件に「fdroot の圧縮後の大きさと残り」を書いて返す。

### 5-3. C2 — install・cdinst の heap を PowerMac でも AC から
PowerMac の .bin 規則で `APP_CONF_SH` の heap も渡す。変わるのは install.bin (0 → 262144)・cdinst.bin (0 → 2097152) の 2 本と、それを含む root.iso・PPCKERN.ELF・PRODUCT.ELF・BOOT.HFS・fd.iso・boot.iso。sh は実機で必要量を確認するまで変えない。AC に機種の列を足すと PM の awk と検査にも影響する。 PC-98 の実際の値は heap 0 (= 64 KiB)・stack 0 で、PowerMac は 131072・65536 を明示している (PU の `sh.bin`)。値の差は機種の実装の差なので `APP_MK_sh.powermac` の 1 行で持ち、AC に機種の列は作らない。launcher は PowerMac の sh に付けない (GUI の段で決める)。

## 6. 検査
期待を一覧から引く所で、製品と同じ誤りをしないために試験に手で残す見方は 3 つ:

1. 荷物ごとの「必ず在る」「在ってはならない」の短い表 (MINIMAL に /sys/shell.bin・/sbin/cdinst.bin、/bin/less.bin (base、両機種とも)、NORMAL に /bin/sh.bin、PowerMac のどの荷物にも /boot/vmkernel.lz4・/bin/v86.bin が無い)。
2. 中身の機種: PowerMac の荷物と root の**実行像 (/bin・/sbin・/usr/bin の .bin、shell.bin) と .shlib** のヘッダに `OS32X_FLAG_PPC32` が立ち、PC-98 の荷物には 1 本も無い。データの .bin (unicode.bin・mucompcm.bin・kdebug.bin) と .mod は見ない。
3. `userland/cmds/*.c` の名前が、PowerMac の荷物の /bin に全部在る (一覧を通らずに木の glob から)。

| 段 | 追従する検査・表 |
|---|---|
| C0 | §2 の表 |
| A3 | ppc_sndl_product (レシピの文字列 ` -o {user}/crt0.o` を数えている、tests/system/ppc_sndl_product.py の package。規則をまとめて同じ行が 2 回出ない事)。build/sources/ownership.mk: apps.mk の `OWN_FILE`、`userland/cmds/*.c` の 29 行 (PowerMac も組んでいるのに `powermac` が付くのは 6 行だけ) を表から `OWN_COMPILE += userland/cmds/<名>.c\|pc98\|powermac` (v86 は pc98 だけ) に。registry.config_sources.toml の再生成。変異の目印のうち 上の消す行に当たる物の付け替え |
| A2 | ppc_media_build・ppc_gui_media・ppc_fd_media・ppc_install_media・ppc_sndl_product の道、`KB_GENERATED_OWNERS` (PU の `KB_GENERATED_OWNERS`、PMK の `KB_GENERATED_OWNERS`)、tests/support/ppc_fixture.py の差し込み (sites.py)、tests/support/media.py の ppc_hdd_additions |
| B1 | yaml を読む呼び手が `load_merged`・`resolve_entry` を通る事を確かめる: tools/hdd_image_budget.py の required_files、tests/infra/hdd_staging.py の verify_media_boundary、tests/support/impact.py の revision_media_inputs、tests/sound/opna_rhythm_pack.py の verify・tests/sound/mucom88_player.py の verify、tools/gen_deploy_set.py の main、tools/prune_stale.py の wanted_guest_paths、tools/nhd_deploy.py の resolve_files_from_entry・resolve_guest_path、tools/hostdrv_deploy.py の resolve_files_from_entry。`--check-plan` を両機種で。x86_media_build・deploy_generation は変えない (PC-98 の不変の証人) |
| B2 | §4-2 の 7 ファイルと変異 2 本 |
| C1 | ppc_install_media (期待を計画から + 上の 1〜3)、ppc_sndl_product (shlib は NORMAL、sndl_test は DEBUG)、gfx2_gfxdiag_image、IP を書き換える変異 3 本を DY の行に付け替え、「MOD_BUILT の部品が一覧に行を持つ」(mod-build への返事) |
| C3 | ppc_install_media の「物理 CD の root = 救済 FD − netcd.cfg」 (verify)、ppc_fd_media、install_replace (PC-98 の install) |
| C2 | 付録 A の「ヘッダが機種で違う命令」が sh だけになる事を台本で |

バイトの比べ方 (全段): 基点と同じ `OS32_BUILD_COMMIT`、PC-98 は `-f Makefile -f epoch.mk -W sys/kapi/kapi_sysinfo.c -W lib/nkf/nkf.c`、`tools.build_compare.artifacts(root, True)` の全件と images/ の 4 つ。PowerMac は 6 構成の PPCKERN.ELF・PRODUCT.ELF・root.iso・boot.iso・fd.iso・*.PKG と、`user/` の下の .elf・.bin・.shlib・.a の全件 (A2 は旧 → 新の道の対応で比べる)。

## 7. 段
| 段 | 中身 | 大きさ | バイト | 変異 (足す分) | 触る主なファイル |
|---|---|---|---|---|---|
| C0 | 荷物の自動の分け (§2) | 半日 (実装のみ) | **変わる** (PowerMac の MINIMAL*.PKG と ISO) | 1 | IP・IB・boot_media.py・tests 6 |
| A3 | apps.mk と規則の型 2 つ、`PPC_CMD_NAMES` を消す、宣言を AC から (A1 を含む) | 1.5 日 | 両機種 不変 | 2: `APP_ONLY_v86` を消す → PowerMac の荷物に v86.bin が混ざる (週次の ppc_install_media の全件の照合が捕まえる)、AC の imgview の gfx を消す → ヘッダが変わる | PM・PU・PMK・ownership.mk |
| A2 | PowerMac の置き場を cmds/・system/・diag/ に (mod-build の初版の後) | 1 日 | 不変 (道だけ) | 0 (付け替えだけ) | PU・PMK・IB・tests 約 15 |
| B1 | `machines:`・置き場・`host_for`・`--machine`・`--dir` (.mod の行が出揃った後、台本で) | 1 日 | 両機種 不変 | 2: v86.mod の印を消す → PowerMac の計画が落ちる、`--dir user=userland` → problems | DY・CY・PY・mkpkg.py・deploy_manifests.py |
| B2 | `roots:` と `--root-json`、json 2 つを消す | 1 日 | 不変 | 0 (2 本の付け替え) | PY・PMK・mkpkg.py・tests 7 |
| C1 | PowerMac の荷物を計画から。GUI.PKG。IP を BOOT だけに | 1.5 日 | **変わる** | 2: DY の sndl_test の行を消す、フォントの行に `machines: [pc98]` → GUI.PKG が無い | IB・IP・DY・tests 6 |
| C3 | fdroot の 1 MiB 制限を確認。fdroot = MINIMAL − fd.exclude、install の名前の表を PowerMac でも | 1 日 | **変わる** | 2: `roots.fdroot.rename` の filetype を消す → mkroot_image が止める、install.c の表の filetype の行を消す → HDD に /etc/filetypes が無い | PY・install.c・PMK |
| C2 | install・cdinst の heap を AC から | 半日 | **変わる** | 1: AC の cdinst の heap を 0 に | PU・apps.mk |

- A3 では C0 と同じ検査の変更を確認する。A2 → B1 → B2 → C1 → C3 は一直線。C2 は受入を分けるため最後。C0 と C1 は USB・GEM・sqlite の部品の段より前。音の枝 PR #38 は PU の snd の所と DY に触るので A3 の前に入れるか A3 を載せ直す。

変わる物 (全部):

| 段 | PC-98 | PowerMac |
|---|---|---|
| C0 | 無し | §2 の「変わる物」 |
| A3・A2・B1・B2 | 無し | 無し (A2 は中間物の道だけ) |
| C1 | 無し | MINIMAL.PKG (core・base だけ、版 2)、MINIMAL2.PKG (無くなる)、GUI.PKG・NORMAL*.PKG・DEBUG.PKG (新)、packages.list、boot.iso、os32_install.iso の PPC/、§5-1 の HDD の道。root.iso・PPCKERN.ELF・PRODUCT.ELF は不変 |
| C3 | install.bin は不変の見込み (cmp) | 救済 FD・物理 CD の root.iso → その PPCKERN.ELF・fd.iso・os32_install.iso、install.bin (全構成の root に入るので全 root.iso)。CD から起動した直後に使える命令 (§5-2) |
| C2 | 無し | install.bin・cdinst.bin → 全 root.iso・PPCKERN.ELF・PRODUCT.ELF・BOOT.HFS・BOOT.PKG・fd.iso・boot.iso |

受入 (変わる段、QEMU、PR に書いて os32pm へ): C0 = cdinst の Minimal、C1 = Minimal・Normal・Full → HDD 起動 → `ver`・`ls /usr/bin`・`man ls`。C3 = 配る CD から起動 → `grep`・`cfg list` → install → HDD 起動 → `ls /etc/filetypes`。C2 = install・cdinst を 1 回ずつ。

## 8. 書く場所の数 (N2 の後)
| 足す物 | 今 | 後 |
|---|---|---|
| 普通の命令 (NORMAL、例 wc) | 4: ソース、PMK の `PPC_CMD_NAMES`、tests/support/media.py の ppc_hdd_additions、ownership.mk | **書くのは 1** (`userland/cmds/<名>.c`) + 再生成 1 (registry.config_sources.toml) |
| MINIMAL の命令 (less・grep) | 5 か所・4 ファイル | 2 か所 (ソース、DY の行と exclude) + 再生成 1 |
| ライブラリを使う命令 (wget) | 上 + PM の規則 2 つ + PU の `PPC_CLIENT_OBJ` | 上 + apps.mk に機種ごとの行 (`APP_GRP_…pc98`・`APP_IN_…powermac`) |
| gfx・heap の宣言 | AC 1 行 + PU の `%.bin` の直書き | AC 1 行 |
| system・diag のアプリ | PC-98 4 + PowerMac 4 | ソース + apps.mk の組に 1 語 + DY 1 行 (+ AC) |
| 設定ファイル・文書 | DY 1 行 + PowerMac 3 (IB の `HD_DATA`・IP の `installer_packages`・tests/support/media.py の ppc_hdd_additions) | DY 1 行 |
| root に載せる物 | json 1 行 | fdroot は MINIMAL に入れば載る。ramroot は PY の `roots:` に 1 語 |

## 9. N2 に入れない物 (1 行ずつ)
- D22 (PowerMac の `programs`・`libs` の目標): 後の段の候補。
- リンクの入力と旗を機種の間で揃える (PowerMac を .a に、PC-98 を `-MT` 無しに): バイトが変わるので N2 の後の候補。それまで apps.mk の例外の行は機種ごとに 2 列。
- 辞書 (assets/fep.db と hdd/FEP.DB) を 1 つの成果物にする: 中身が違う理由を確かめていない。後の候補。
- recover-settings と CD 起動での SQLite: CD 起動では SQLite を載せないので、PC-98 の起動 FD と同じ NOSYS の案内になる。残る差は「PowerMac の root は FD 装置でない」の 1 点。
- gshell・GUI・hsync・試験の命令を PowerMac に: 一覧の `machines: [pc98]` を 1 行消す形で後の段。
