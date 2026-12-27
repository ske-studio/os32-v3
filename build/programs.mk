# ============================================================================
# programs.mk — 外部プログラム (OS32X) ビルドルール
# ============================================================================

# === ベースプログラム (単体ソースファイル → 自動ビルド) ===
SNDL_FAULT = userland/x86/sndl_fault.o
GFX_LEGACY := userland/system/gfxdiag_legacy.o
GFX_LEGACY_LIB = $(LIBDIR)/libos32pc98.a
include build/apps.mk

NANO_LIB = $(LIBDIR)/libos32nano.a
APP_OUT := userland
APP_CFLAGS_BASE = $(PROGRAM_FLAGS)
APP_LINK = $(LD) $(PROGRAM_LDFLAGS)
APP_CRT = $(CRT0_OBJ)
APP_LIBS := -lc -lgcc
APP_CRT_DIR := sdk/crt
APP_START := sdk/crt/crt0_c.c
APP_CRT0 := sdk/crt/crt0.asm
APP_UNICODE := $(BUILD_OUT)/unicode.bin
APP_CARGO := userland/rust/target
APP_NANO := $(NANO_LIB)
NANO_BUILD := sdk/allocator/build_nano.py
NANO_ARGS := $(LIBDIR)/nano
NANO_DEPS := sdk/allocator/check_link.py $(CROSS_DIR)/i386-elf/lib/libc.a
FDISK_SRC := userland/cmds/fdisk/fdisk.c sys/fs/pc98pt.c sys/fs/pc98pt_edit.c sys/platform/pc98/install_plan.c sys/platform/pc98/install_hdprep.c
DIAG_EXCLUDE := tickprobe ring3_fault ring3_guard
DIAG_GUI = $(BUILD_OUT)/gui_stub.o
APP_CF_hal_test += $(KDEBUG_MEASURE_FLAG)
APP_DEP_hal_test = $(SELECTION_STAMP)
APP_IN_kstr_bench := userland/diag/x86/kstr_asm_a.o userland/diag/x86/kstr_c_c.o
userland/diag/x86/gdi_test.elf: $(SELECTION_STAMP)

# Default images retain the paths consumed by deployment; alternate builds stay isolated.
RESIDENT_OUT = $(if $(LANSTIM),$(BUILD_OUT)/lanstim,$(if $(filter-out build/out,$(BUILD_OUT)),$(BUILD_OUT)/resident,userland))
ifneq ($(LANSTIM),)
userland/shell.bin userland/gshell.bin:
	cp $< $@
endif
ifneq ($(RESIDENT_OUT),userland)
.PHONY: userland/shell.bin userland/gshell.bin
userland/shell.bin: $(RESIDENT_OUT)/shell.bin
userland/gshell.bin: $(RESIDENT_OUT)/gshell.bin
endif
ifneq ($(LANSTIM)$(filter userland,$(RESIDENT_OUT)),)
# Repackage the deployment paths only when the measurement mode has changed.
SHELL_MODE = build/out/shell.mode
$(SHELL_MODE): FORCE
	@mkdir -p $(@D)
	@if [ "$$(cat $@ 2>/dev/null)" != "[$(LANSTIM)]" ]; then echo "[$(LANSTIM)]" > $@; fi
userland/shell.bin userland/gshell.bin: $(SHELL_MODE)
endif

INST_DIR := userland/system
INST_PLATFORM := install_target.c install_disk.c install_plan.c install_hdprep.c
INST_FS := sys/fs/pc98pt.c
SHELL_PLATFORM := hd_drive.c install_plan.c install_hdprep.c
SHELL_BUILD := $(BUILD_OUT)
SHELL_LAYOUT := $(LAYOUT_HEADER)
RES_CRT := $(CRT0_RESIDENT_OBJ)
RES_SCRIPT := $(SDK_TARGET_APP_SYS_LINK)
RES_LINK = $(LD) $(subst $(SDK_TARGET_APP_LINK),$(SHELL_BUILD)/app_sys.ld,$(PROGRAM_LDFLAGS))
GSHELL_CARGO := userland/gshell/target

include build/messages.mk
include build/app-rules.mk
BASE_PROGRAMS_BIN := $(APP_BINS) userland/diag/x86/ring3_fault.bin userland/diag/x86/ring3_guard.bin $(INSTALL_APPS:%=$(INST_DIR)/%.bin) userland/shell.bin
.SECONDARY: $(BASE_PROGRAMS_BIN:.bin=.elf) $(BASE_PROGRAMS_BIN:.bin=.raw)
clean-sh:
	rm -rf $(SH_OBJDIR)
	rm -f userland/sh.elf userland/sh.raw userland/sh.bin

.PHONY: clean-sh

clean-gshell:
	cd $(GSHELL_DIR) && cargo clean 2>/dev/null || true
	rm -f userland/gshell.elf userland/gshell.raw userland/gshell.bin

.PHONY: gshell clean-gshell

# === Game (対戦スゴロクRPG) ===
# ゲームは game/Makefile が SDK 経由でビルドする。ここでは定義を持たない。
# ゲームは別リポジトリ ske-studio/os32-game (SDK 経由ビルド)。

# (SKK Module / LZSS Command は廃止済み)

# === LZ4 Command ===

lz4_cmd: $(CRT0_OBJ) userland/system/lz4.bin

# 自前で世代を刻印する診断は CRT と libc を使わない。
APP_MK_ring3_fault := --ring3
APP_API_ring3_fault := 39
APP_API_ring3_guard := 39
$(addprefix userland/diag/x86/,ring3_fault.o ring3_guard.o): userland/diag/x86/%.o: userland/diag/x86/%.c userland/diag/x86/ring3_marker.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@
$(addprefix userland/diag/x86/,ring3_fault.elf ring3_guard.elf): %.elf: %.o $(SDK_TARGET_APP_LINK)
	$(APP_LINK) -o $@ $<
.PHONY: ring3_fault ring3_guard
ring3_fault: userland/diag/x86/ring3_fault.bin
ring3_guard: userland/diag/x86/ring3_guard.bin

# --- hello_r3 (M2 KAPI トランポリン検証: 既存 hello.c をソース無変更で CPL=3) ---
# hello.elf (crt0 リンク済み, 通常ビルド) をそのまま使い、--ring3 を付けた
# 別名 .bin にする。api->kprintf(%d/%s) / api->magic / api->version /
# crt0 の sys_exit 往復を CPL=3 で網羅する (T1-T5)。ソースは一切変えない。
userland/diag/x86/hello_r3.bin: userland/diag/hello.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	$(OBJCOPY) -O binary $< userland/diag/x86/hello_r3.raw
	python3 sdk/mkos32x.py userland/diag/x86/hello_r3.raw $@ --elf $< --api 39 --ring3
	@rm -f userland/diag/x86/hello_r3.raw

hello_r3: userland/diag/x86/hello_r3.bin
.PHONY: hello_r3

.PHONY: sndl_test gfxdiag gfxmodes
sndl_test: $(CRT0_OBJ) userland/diag/sndl_test.bin
gfxdiag: $(CRT0_OBJ) userland/system/gfxdiag.bin
gfxmodes: $(CRT0_OBJ) userland/system/gfxmodes.bin
# kstr_bench — kstring のアセンブリ版と C 版を実機で測る
#
# **出荷するソースそのもの**を測る。写しは作らない。sys/kern/kstring_asm.asm と
# sys/kern/kstring_c.c は 13 本すべてが同名なので 1 つの実行ファイルに入らない。
# objcopy --redefine-syms に
# 接頭辞を付けさせ、アセンブリ版を a_*、C 版を c_* にして同居させる
# (libc の memcpy / strlen 等とも衝突しなくなる副産物つき)。
#
# 名前の表はここが管理元。sys/kern/kstring_asm.asm の global が増減したら
# ここと userland/diag/x86/kstr_bench.c の kb_build_table を直す
# ホストの計測枠試験は TT2 (2026-10-24) で削除。実機の計測器は保持。
KSTR_BENCH_FUNCS = \
	kmemcpy \
	memcpy \
	kmemset \
	memset \
	kstrlen \
	strlen \
	kstrcmp \
	strcmp \
	kstrncmp \
	strncmp \
	kstrcpy \
	kstrncpy \
	memcmp

userland/diag/x86/kstr_asm_a.o: sys/kern/kstring_asm.asm
	$(AS) -p sdk/crt/generations.inc -f elf32 $< -o userland/diag/x86/kstr_asm_raw.o
	@for f in $(KSTR_BENCH_FUNCS); do echo "$$f a_$$f"; done > userland/diag/x86/kstr_ren_a.txt
	$(OBJCOPY) --redefine-syms=userland/diag/x86/kstr_ren_a.txt userland/diag/x86/kstr_asm_raw.o $@
	@rm -f userland/diag/x86/kstr_asm_raw.o userland/diag/x86/kstr_ren_a.txt

userland/diag/x86/kstr_c_c.o: sys/kern/kstring_c.c sys/kern/kstring.h sys/include/types.h sys/include/callconv.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Ilib -Isys/kern -c $< -o userland/diag/x86/kstr_c_raw.o
	@for f in $(KSTR_BENCH_FUNCS); do echo "$$f c_$$f"; done > userland/diag/x86/kstr_ren_c.txt
	$(OBJCOPY) --redefine-syms=userland/diag/x86/kstr_ren_c.txt userland/diag/x86/kstr_c_raw.o $@
	@rm -f userland/diag/x86/kstr_c_raw.o userland/diag/x86/kstr_c_raw.d userland/diag/x86/kstr_ren_c.txt

kstr_bench: $(CRT0_OBJ) userland/diag/x86/kstr_bench.bin

programs: $(RUST_BINS)
# Rustクリーン
clean-rust:
	cd $(RUST_PROGRAMS_DIR) && cargo clean 2>/dev/null || true

FORCE:
.PHONY: clean-rust FORCE

# === プログラム集約ターゲット ===
programs_base: $(CRT0_OBJ) $(BASE_PROGRAMS_BIN) $(BUILD_OUT)/int80.img $(BUILD_OUT)/fmtone.img $(BUILD_OUT)/fmscore.img

$(BUILD_OUT)/fmtone.img: userland/diag/soft86_tone.asm
	@mkdir -p $(@D)
	$(AS) -f bin $< -o $@

$(BUILD_OUT)/fmscore.img: userland/diag/soft86_score.asm
	@mkdir -p $(@D)
	$(AS) -f bin $< -o $@

$(BUILD_OUT)/int80.img: tools/gen_v86_int80.py
	python3 $< --out $@

programs: libs $(DBG_OBJ) programs_base $(SHELL_APPS) hello_r3 shlib

# === KAPI ヘッダ依存 ===
userland/%.o: $(SDK_KAPI_HDR)
$(shell find userland -name '*.o' 2>/dev/null): $(SDK_KAPI_HDR)

# === プログラムクリーン ===
clean-programs: clean-rust clean-gshell
	rm -f userland/x86/sndl_fault.o
	rm -f $(foreach d,cmds cmds/pc98 diag diag/x86 diag/pc98,$(addprefix userland/$(d)/,*.o *.elf *.raw *.bin))
	rm -f $(UTIL_OBJECTS) $(UTIL_OBJECTS:.o=.d)
	rm -f userland/diag/x86/kstr_ren_a.txt userland/diag/x86/kstr_ren_c.txt userland/diag/x86/kstr_c_raw.d
	rm -f userland/system/*.o userland/system/*.elf userland/system/*.raw userland/system/*.bin
	rm -f sdk/crt/*.o sdk/crt/resident/*.o
	rm -rf $(SH_OBJDIR) $(INST_BUILD) $(RES_OBJDIR)
	rm -f userland/sh.elf userland/sh.raw userland/sh.bin

	rm -f userland/lib/rt/*.o
	rm -f lib/lz4_prog.o lib/utf8_prog.o
	rm -f lib/zlib/*.o
	rm -f $(BUILD_OUT)/unicode.bin tools/gen_unicode

.PHONY: programs programs_base game lz4_cmd faultprobe
.PHONY: gfx200_test gfx_demo200 db_test e2test math_test
.PHONY: kstr_bench

.PHONY: unicode_bin
.PHONY: clean-programs

# Explicit opt-in only. .fixture files never enter deploy manifests/packages.
.PHONY: h2-fixtures
h2-fixtures: userland/diag/h2_stack.bin userland/shell.bin userland/libos32gui.shlib userland/diag/gui_demo.bin
	python3 tools/ops/gen_h2_fixtures.py --out $(BUILD_OUT)/h2-isolated

# ARM コンパイル計測 (移植性準備の順序 1)。カーネル側の C ソースを 1 本ずつ
# arm-none-eabi-gcc に通し、通った本数と失敗の分類を出す。
#
# **`check` の列にはわざと入れていない。** これは合否の門ではなく計測器で、
# 今 ARM で通らないのは当たり前 (x86 前提でよい、と決めて書いてある)。
# 門にすると「直さないと緑にならない」圧力がかかり、まだ設計の決まっていない
# arch/ の分離を急がせてしまう。io.h 経由への統一 (順序 2) や arch/ 導入
# (順序 3) の効果を同じ物差しで見るために、独立したターゲットとして呼ぶ。
#
# arm-none-eabi-gcc が無い環境では SKIP して終了コード 0。
check-arm-compile:
	@python3 tools/ops/check_arm_compile.py

.PHONY: check-arm-compile

include build/mucom.mk
