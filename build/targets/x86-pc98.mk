# x86/PC98 product graph, in its original include order.
include build/boot.mk
include build/kernel-objects.mk
include build/kernel.mk
# Standard PC-9821 product guarantees two planar VRAM pages.
$(KERNEL_OBJ_PREFIX)sys/platform/pc98/video/backend_pc98.o: private KERNEL_CFLAGS += -DPC98_TWO_PAGES
MOD_OUT := $(BUILD_OUT)
MOD_DEST := $(BUILD_OUT) $(R1_OUT)
MOD_CFLAGS = $(CFLAGS_BASE) -Os $(1) $(INC_KERNEL) -I.
MOD_LDSCRIPT := build/x86-module.ld
MOD_STAMP := build/config.mk
MOD_PACK_ARGS = --vmkernel $(1)/vmkernel.lz4
MOD_PACK_DEPS = $(1)/vmkernel.lz4
MOD_CC = $(CC)
MOD_LINK = $(MODULE_LD) $(MODULE_LDFLAGS) -Map=$(@:.elf=.map)
define mod_register   # x86-pc98: kexports.o を 2 つの kernel へ、常駐の受け口 (通常と R1) に依存と -I
C_KERNEL_OBJ += $(2)
R1_OBJECTS += $(2)
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(2)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KERNEL_OBJ_PREFIX)$(s:.c=.o) $(R1_OBJ)/$(s:.c=.o)): $(mod_gen)
$(foreach s,$(MOD_$(1)_RESIDENT),$(KERNEL_OBJ_PREFIX)$(s:.c=.o) $(R1_OBJ)/$(s:.c=.o)): private CFLAGS_BASE += -I$(mo)
endef
include build/module.mk
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: sys/conf/modules.mk
include build/libs.mk
include build/os32snd.mk
include build/programs.mk
include build/deploy.mk
include build/image.mk
include build/sdk.mk
include build/assets.mk

# First-build ordering, before compiler-generated .d files exist.
MODULE_PROVIDER_OBJS := $(SQLITE_PROTO_OUT)/sqlite_provider_types.o \
    $(FEP_OUT)/fep_provider_types.o $(CD_OUT)/cd_provider_types.o \
    $(FM_OUT)/fm_provider_types.o \
    $(PCM_OUT)/pcm_provider_types.o $(V86_OUT)/v86_provider_types.o \
    $(LAN_OUT)/lan_provider_types.o $(CIRRUS_OUT)/cirrus_provider_types.o $(GEFORCE_OUT)/geforce_provider_types.o $(TRIDENT_OUT)/trident_provider_types.o
$(C_KERNEL_OBJ) $(ASM_KERNEL_OBJ) $(BUILD_ID_OBJ) $(R1_OBJECTS) \
    $(KDEBUG_OBJS) $(SQLITE_PROTO_OBJS) $(FEP_OBJS) $(CD_OBJS) $(MOD_OBJS) \
    $(FM_OBJS) $(PCM_OBJS) $(V86_OBJS) $(LAN_OBJS) $(CIRRUS_OBJS) $(GEFORCE_OBJS) $(TRIDENT_OBJS) \
    $(ALL_LIB_OBJ) $(CRT0_USER_OBJ) $(CRT0_RESIDENT_OBJ) $(DBG_OBJ) \
    $(SHELL_OBJ) $(SH_OBJ) $(PCI_DECODE_USER_OBJ) $(PC98PT_USER_OBJ) \
    $(SH_PCI_DECODE_OBJ) $(SH_PC98PT_OBJ) $(INST_OBJ) $(BENCH_OBJ) \
    $(BENCH_S2X_OBJ) $(FAULTPROBE_OBJ) $(SQLITE_SA_OBJ) \
    userland/diag/in2_test.o \
    $(patsubst %.c,%.o,$(wildcard userland/cmds/*.c) userland/diag/allocator_bench.c userland/diag/asset_demo.c userland/diag/asset_test.c userland/diag/audit_test.c userland/diag/av_test.c userland/diag/blit_test.c userland/diag/blit_test2.c userland/diag/cfg_bench.c userland/diag/crash.c userland/diag/crtexit.c userland/diag/d0a_test.c userland/diag/db_test.c userland/diag/db_v50_test.c userland/diag/dbq.c userland/diag/demo_tile.c userland/diag/disk_auth_test.c userland/diag/e2seek.c userland/diag/e2test.c userland/diag/ecs_test.c userland/diag/exec_heap_test.c userland/diag/faulttest.c userland/diag/fep_meta_test.c userland/diag/font_lease_test.c userland/diag/font_load_test.c userland/diag/fp_stop.c userland/diag/gfx200_test.c userland/diag/gfx2_i1.c userland/diag/gfx2_i2.c userland/diag/gfx2_i3.c userland/diag/gfx2_rh.c userland/diag/gfx2_ge.c userland/diag/gfx2draw.c userland/diag/gfx_demo200.c userland/diag/gui_busy.c userland/diag/gui_call_test.c userland/diag/h2_stack.c userland/diag/h3a.c userland/diag/h3b.c userland/diag/h5_shape_i.c userland/diag/h5_shape_ii.c userland/diag/h5_shape_iii.c userland/diag/hal_test.c userland/diag/heap_test.c userland/diag/hello.c userland/diag/host_test.c userland/diag/hwscroll_probe.c userland/diag/input_test.c userland/diag/lanbench.c userland/diag/kapi_cost.c userland/diag/kbd_echo.c userland/diag/kcallback_test.c userland/diag/kdebug_probe.c userland/diag/klibc_test.c userland/diag/kout_test.c userland/diag/kprint_boundary.c userland/diag/kstr_bench.c userland/diag/kstr_boundary.c userland/diag/kstr_v86.c userland/diag/layout_cycle_test.c userland/diag/loopfmt_test.c userland/diag/malloc_arena_test.c userland/diag/math_test.c userland/diag/mem_map_test.c userland/diag/mem_stat_compat_test.c userland/diag/mem_stat_test.c userland/diag/mgx_test.c userland/diag/mouse_test.c userland/diag/nop.c userland/diag/pcm_play.c userland/diag/pcm_test.c userland/diag/pegcchk.c userland/diag/pipe_owner_test.c userland/diag/raw_wait_test.c userland/diag/restest.c userland/diag/ring3_fault.c userland/diag/ring3_guard.c userland/diag/ring3_hello.c userland/diag/rotate_test.c userland/diag/save_test.c userland/diag/sbrk_grow_test.c userland/diag/shm_reuse_child.c userland/diag/shm_reuse_test.c userland/diag/shutdown_probe.c userland/diag/snd2_test.c userland/diag/sndl_test.c userland/diag/stat_t.c userland/diag/stop_loop.c userland/diag/t_exit.c userland/diag/test2.c userland/diag/text_ro_test.c userland/diag/tile_bench.c userland/diag/time_test.c userland/diag/trim_back.c userland/diag/trim_front.c $(wildcard userland/system/*.c)) \
    lib/utf8_prog.o lib/lz4_prog.o lib/microtar/microtar_prog.o userland/lib/rt/pkg.o \
    userland/lib/gfx/ui.o $(MODULE_PROVIDER_OBJS) \
    userland/diag/kstr_asm_a.o userland/diag/kstr_c_c.o \
    $(RUST_LZ4_LIB) $(RUST_KAPI_RS) $(SDK_KAPI_HDR) sdk: | $(KAPI_GENERATED)

$(GSHELL_LIB) sdk: | $(RUST_KAPI_RS)

# module_image.h is also included transitively by core and component units.
$(C_KERNEL_OBJ) $(R1_OBJECTS) $(KDEBUG_OBJS) $(FEP_OBJS) $(CD_OBJS) \
    $(MOD_OBJS) $(FM_OBJS) $(PCM_OBJS) $(V86_OBJS) $(LAN_OBJS) $(CIRRUS_OBJS) $(GEFORCE_OBJS) $(TRIDENT_OBJS) \
    $(MODULE_PROVIDER_OBJS): | $(MODULE_SCHEMA)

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
