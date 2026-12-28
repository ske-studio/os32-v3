# x86/PC98 product graph, in its original include order.
include build/boot.mk
include build/kernel-objects.mk
# Standard PC-9821 product guarantees two planar VRAM pages.
$(KERNEL_OBJ_PREFIX)sys/platform/pc98/video/backend_pc98.o: private KERNEL_CFLAGS += -DPC98_TWO_PAGES
MOD_OUT := $(BUILD_OUT)
MOD_DEST := $(BUILD_OUT) $(R1_OUT)
MOD_CFLAGS = $(KERNEL_CFLAGS) -Os $(1) $(INC_KERNEL) -I.
MOD_LDSCRIPT := build/x86-module.ld
MOD_STAMP := build/config.mk
MOD_PACK_ARGS = --vmkernel $(1)/vmkernel.lz4
MOD_PACK_DEPS = $(1)/vmkernel.lz4
define mod_register   # x86-pc98: kexports.o を 2 つの kernel へ、常駐の受け口 (通常と R1) に依存と -I
C_KERNEL_OBJ += $(2)
R1_OBJECTS += $(2)
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(2)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KERNEL_OBJ_PREFIX)$(s:.c=.o) $(R1_OBJ)/$(s:.c=.o)): $(mod_gen)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KERNEL_OBJ_PREFIX)$(s:.c=.o) $(R1_OBJ)/$(s:.c=.o)): private KERNEL_CFLAGS += -I$(mo)
endef
SQLITE_FP_SRCS := $(SOFTFLOAT_SQLITE_SOURCES)
SQLITE_FP_CFLAGS := $(SOFTFLOAT_FLAGS)
include build/module.mk
ifneq ($(filter geforce,$(MOD_BUILT)),)
include build/geforce-pc98.mk
endif
include build/kernel.mk
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: sys/conf/modules.mk
include build/libs.mk
include build/opna.mk
include build/programs.mk
SHLIB_OUT := userland
SHLIB_OBJDIR := $(BUILD_OUT)
SHLIB_CFLAGS = $(filter-out -ffunction-sections -fdata-sections,$(PROGRAM_FLAGS))
SHLIB_LD = $(LD)
SHLIB_LDSCRIPT := $(SDK_TARGET_SHLIB_LINK)
SHLIB_HEADER_SRC := userland/lib/snd/header.asm
# Without the GOT, snd has only BSS past rodata and raw ends before __shlib_data_start.
SHLIB_SND_FLAGS := -fPIC
SHLIB_RUST := $(SDK_TARGET_RUST)
SHLIB_CARGO := userland/rust/target
SHLIB_LIBC := $(CROSS_DIR)/i386-elf/lib/libc.a
SHLIB_LIBGCC := $(CROSS_DIR)/lib/gcc/i386-elf/13.2.0/libgcc.a
include build/shlib.mk
include build/deploy.mk
include build/image.mk
PC98_LIB = $(LIBDIR)/libos32pc98.a
ALL_LIB_OBJ += userland/lib/pc98/display.o
userland/lib/pc98/display.o: userland/lib/pc98/display.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32gfx2) -Ilib -Isys/kern -c $< -o $@

$(PC98_LIB): userland/lib/pc98/display.o
	$(AR) rcsD $@ $^

SDK_PLATFORM_ARCHIVES := $(PC98_LIB)
include build/sdk.mk
include build/assets.mk

# First-build ordering, before compiler-generated .d files exist.
$(C_KERNEL_OBJ) $(ASM_KERNEL_OBJ) $(BUILD_ID_OBJ) $(R1_OBJECTS) \
    $(KDEBUG_OBJS) $(MOD_OBJS) \
    $(ALL_LIB_OBJ) $(CRT0_USER_OBJ) $(CRT0_RESIDENT_OBJ) $(DBG_OBJ) \
    $(SHELL_OBJ) $(SH_OBJ) $(INST_OBJ) \
    userland/diag/x86/kstr_asm_a.o userland/diag/x86/kstr_c_c.o \
    userland/diag/in2_test.o \
    $(patsubst %.c,%.o,$(C_CMDS) $(C_TESTS) $(wildcard userland/system/*.c)) \
    lib/utf8_prog.o lib/lz4_prog.o \
    $(RUST_LZ4_LIB) $(RUST_KAPI_RS) $(SDK_KAPI_HDR) sdk: | $(KAPI_GENERATED)

$(GSHELL_LIB) sdk: | $(RUST_KAPI_RS)

# module_image.h is also included transitively by core and component units.
$(C_KERNEL_OBJ) $(R1_OBJECTS) $(KDEBUG_OBJS) \
    $(MOD_OBJS): | $(MODULE_SCHEMA)

# Profile changes are ordinary prerequisites, including component providers.
ALL_TARGET_OBJECTS = $(sort $(foreach variable,$(filter %_OBJ %_OBJS %_OBJECTS,$(.VARIABLES)),$(if $(filter-out ALL_TARGET_OBJECTS,$(variable)),$($(variable)))))
$(filter %.o,$(ALL_TARGET_OBJECTS)) $(BOOT_ALL_OBJ) $(BOOT_DBG_ALL_OBJ): $(PROFILE_MAKEFILES) $(SELECTION_STAMP)
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf $(LAYOUT_HEADER): $(PROFILE_MAKEFILES) sdk/target_profile.py
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: sdk/link_guard.py sdk/os32x_hdr.py
$(KERNEL_PAIRED_MODULES) $(R1_PAIRED_MODULES): sdk/target_profile.py

# === ヘッダ依存の取り込み ===
# 各 .c のコンパイル時に -MMD -MP (build/config.mk の DEPFLAGS) が生成する .d を読み込む。
# これにより構造体定義などヘッダを変更したとき、依存する .o が必ず再ビルドされる。
# Rust の target/ 以下にも .d があるため除外する。
# Ignore legacy core .d files beside sources, including lib/: those describe
# the old objects. User-side sys/kern/*_prog.d stays in scope until the 6b task.
DEPFILES := $(C_KERNEL_OBJ:.o=.d) $(BUILD_ID_OBJ:.o=.d) \
            $(shell find $(BUILD_OUT) boot programs userland sdk \
              -name '*.d' -not -path '*/target/*' 2>/dev/null) \
            $(shell find lib -name '*_prog.d' -not -path '*/target/*' 2>/dev/null)
-include $(DEPFILES)

# === 汎用パターンルール (ASM) ===
%.bin: %.asm
	$(AS) -f bin $< -o $@

%.o: %.asm
	$(AS) -p sdk/crt/generations.inc -f elf32 $< -o $@

# === 主要ターゲット ===
# ゲームは SDK 経由でビルドするので、programs (= SDK のもとになる
# ライブラリ群) と sdk のあとに置く。iso はパッケージ生成を含むため最後。
# 起動 FD は 2 種とも作る — 中身は CD の MINIMAL と同じ集合なので、MINIMAL に
# 足した物が FD の容量に収まらなければここで落ちる (build/image.mk)。
all: boot $(BUILD_OUT)/kernel.bin $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES) \
     images/os32_boot.d88 images/os32_boot144.img programs sdk assets-deployed pc98-dev-iso
	# 全成果物が揃った世代表に配置表を合わせる (kernel 単独の表より広い集合)。
	@python3 tools/gen_generation_manifest.py
	@python3 tools/gen_memmap.py --manifest --write
	@python3 tools/gen_deploy_set.py

# === 外部リポジトリ (git submodule) ===
# apps/ = ske-studio/os32-apps、game/ = ske-studio/os32-game。どちらも SDK だけで
# ビルドする独立リポジトリで、この Makefile は SDK と CROSS_DIR を渡して呼ぶだけ。
# 検証した組み合わせは submodule のポインタとして os32 のコミットに残る。
# 空なら `git submodule update --init` を促す。
EXT_MAKEFLAGS = OS32_SDK=$(abspath build/sdk) CROSS_DIR=$(CROSS_DIR)
define ext_check
	@[ -f $(1)/Makefile ] || { echo "ERROR: $(1)/ is empty — run: git submodule update --init $(1)"; exit 1; }
endef
apps: sdk
	@rm -f build/out/external.ready
	$(call ext_check,apps)
	$(MAKE) -C apps $(EXT_MAKEFLAGS) all
game: sdk
	@rm -f build/out/external.ready
	$(call ext_check,game)
	$(MAKE) -C game $(EXT_MAKEFLAGS) all
external: apps game
	$(MAKE) -C game $(EXT_MAKEFLAGS) data
	@mkdir -p build/out
	@python3 tools/deploy_manifests.py
clean-external:
	rm -f build/out/external.ready
	-[ -f apps/Makefile ] && $(MAKE) -C apps $(EXT_MAKEFLAGS) clean
	-[ -f game/Makefile ] && $(MAKE) -C game $(EXT_MAKEFLAGS) clean
.PHONY: apps game external clean-external

# === クリーン (全サブモジュール) ===
clean: clean-kernel clean-programs clean-libs clean-images clean-sdk clean-assets clean-deps
	rm -f os.img os.d88 os_install.img os_install.d88 os_raw.img
	# 部品の中間物・生成物も消す。ソース側の生成物と取得済みフォントは保持する。
	rm -rf "$(BUILD_OUT)"

# 依存ファイル (.d) の一括削除 — Rust の target/ 以下は対象外
clean-deps:
	@find $(BUILD_OUT) boot kernel drivers platform net gfx fs exec kapi lib programs userland sdk \
	  -name '*.d' -not -path '*/target/*' -delete 2>/dev/null || true

.PHONY: all clean clean-deps


ifneq ($(filter 0,$(foreach feature,$(KNOWN_FEATURE_VARIABLES),$($(feature)))),)
ifneq ($(filter-out kernel-compile,$(MAKECMDGOALS)),)
$(error 非搭載サービス未実装: use kernel-compile for feature-off configurations)
endif
ifeq ($(MAKECMDGOALS),)
$(error 非搭載サービス未実装: use kernel-compile for feature-off configurations)
endif
endif

$(mod_libs_deps)
