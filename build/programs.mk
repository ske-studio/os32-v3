# ============================================================================
# programs.mk — 外部プログラム (OS32X) ビルドルール
# ============================================================================

# === ベースプログラム (単体ソースファイル → 自動ビルド) ===
SNDL_FAULT = userland/x86/sndl_fault.o
GFX_LEGACY = userland/system/gfxdiag_legacy.o $(LIBDIR)/libos32pc98.a
include build/apps.mk
C_SYSTEM = \
	$(filter-out \
	userland/system/gfxmodes.c userland/system/gfxdiag.c userland/system/gfxdiag_legacy%.c \
	userland/system/lz4.c \
	userland/system/cdinst.c \
	$(INST_SHARED_SRC), \
	$(wildcard userland/system/*.c))
# cdinst / install が共有する hd0 の検査と書き込み (票 TASK_HDD_INSTALL 段 2)。
# main を持たないので単体のプログラムにはしない (下の INST_OBJ でリンクする)
INST_SHARED_SRC = userland/system/inst_disk.c userland/system/inst_hdd.c

NANO_LIB = $(LIBDIR)/libos32nano.a
UTIL_DEST := userland/cmds
UTIL_CFLAGS = $(PROGRAM_FLAGS)
UTIL_CRT := $(CRT0_OBJ)
UTIL_LINK = $(LD) $(PROGRAM_LDFLAGS)
UTIL_LIBS := -lc -lgcc
include build/utils.mk
include build/fsck.mk

APP_DIR_fdisk := userland/cmds
UTIL_APPS += $(UTIL_DEST)/fdisk
FDISK_DIR := $(UTIL_OBJ)/fdisk
FDISK_SRC := userland/cmds/fdisk/fdisk.c sys/fs/pc98pt.c sys/fs/pc98pt_edit.c \
             sys/platform/pc98/fdisk_backend.c sys/platform/pc98/install_plan.c \
             sys/platform/pc98/install_hdprep.c
FDISK_OBJ := $(addprefix $(FDISK_DIR)/,$(FDISK_SRC:.c=.o))
UTIL_OBJECTS += $(FDISK_OBJ)
$(FDISK_DIR)/sys/platform/%.o: private FDISK_FLAGS := -Isys/platform/pc98
$(FDISK_OBJ): $(FDISK_DIR)/%.o: %.c build/out/gen/i18n/msg_fdisk.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(UTIL_CFLAGS) $(UTIL_FLAGS) -Isys/include $(FDISK_FLAGS) -Iuserland/lib -Ibuild/out/gen/i18n -c $< -o $@
-include $(FDISK_OBJ:.o=.d)
$(UTIL_DEST)/fdisk.elf: $(FDISK_OBJ) $(UTIL_CRT) $(SDK_TARGET_APP_LINK) $(LIBMSG_OBJ)
	$(UTIL_LINK) --gc-sections -o $@ $(UTIL_CRT) $(FDISK_OBJ) $(LIBMSG_OBJ) $(UTIL_LIBS)
C_BASE_PROGRAMS = $(C_CMDS) $(C_TESTS) $(C_SYSTEM)
BASE_PROGRAMS_BIN = $(addsuffix .bin,$(UTIL_APPS)) $(C_BASE_PROGRAMS:.c=.bin) userland/shell.bin userland/diag/h2_stack512.bin

# Pattern-rule intermediates must survive so the next build can reuse them.
.SECONDARY: $(BASE_PROGRAMS_BIN:.bin=.elf) $(BASE_PROGRAMS_BIN:.bin=.raw)

# T2g in-tree fixtures use the private SDK allocator inspection/serve seam.
userland/diag/trim_back.elf userland/diag/trim_front.elf: PROGRAM_FLAGS += -Isdk/allocator
userland/diag/trim_back.elf userland/diag/trim_front.elf: sdk/allocator/nano_adapter.h

userland/diag/hal_test.o: private PROGRAM_FLAGS += $(KDEBUG_MEASURE_FLAG)
# KDEBUG_MEASURE_FLAG は選択した KERNEL_CFLAGS にも入る。
userland/diag/hal_test.o userland/diag/x86/gdi_test.elf: $(SELECTION_STAMP)

userland/diag/lanbench.elf: userland/diag/lanbench_core.h lib/crc32_core.inc

# nano libc keeps %f optional; the compatibility test exercises it explicitly.
userland/diag/klibc_test.elf: PROGRAM_LDFLAGS += -u _printf_float

# === CRT0 ビルドルール ===
sdk/crt/crt0.o: sdk/crt/crt0.asm
	$(AS) -f elf32 $< -o $@

sdk/crt/help.o: sdk/crt/help.c sdk/include/os32/help.h $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

sdk/crt/crt0_c.o: sdk/crt/crt0_c.c sdk/include/os32/help.h $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

CRT_SYSCALLS_DEPS = sdk/allocator/nano_adapter.c sdk/allocator/nano_adapter.h

# Validated private nano + USER adapter. syscalls.o is hashed into the receipt
# consumed by link_guard, so stale CRTs cannot silently own a second break.
$(NANO_LIB) $(NANO_LIB:.a=.json) &: $(CRT_SYSCALLS_DEPS) sdk/allocator/build_nano.py sdk/allocator/check_link.py sdk/allocator/nano_inputs.json tools/check_nano_inputs.py $(CROSS_DIR)/i386-elf/lib/libc.a sdk/crt/syscalls.o $(SDK_KAPI_HDR)
	python3 sdk/allocator/build_nano.py $(LIBDIR)/nano --crt sdk/crt/syscalls.o
	cp $(LIBDIR)/nano/libos32nano.a $(LIBDIR)/nano/libos32nano.json $(LIBDIR)/

sdk/crt/resident/nano_adapter.o: $(CRT_SYSCALLS_DEPS) $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(PROGRAM_FLAGS) -DOS32_CRT_RESIDENT -c sdk/allocator/nano_adapter.c -o $@

sdk/crt/syscalls.o: sdk/crt/syscalls.c $(CRT_SYSCALLS_DEPS) userland/lib/rt/ls.c sdk/include/os32/ls.h $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

# Resident shell has a separate object and a fixed morecore backend.
sdk/crt/resident/syscalls.o: sdk/crt/syscalls.c $(CRT_SYSCALLS_DEPS) userland/lib/rt/ls.c sdk/include/os32/ls.h $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(PROGRAM_FLAGS) -DOS32_CRT_RESIDENT -c $< -o $@

userland/lib/rt/dbgserial.o: userland/lib/rt/dbgserial.c userland/lib/rt/dbgserial.h $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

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
$(RESIDENT_OUT)/%.raw: $(RESIDENT_OUT)/%.elf
	$(OBJCOPY) -O binary $< $@
$(RESIDENT_OUT)/%.bin: $(RESIDENT_OUT)/%.raw $(RESIDENT_OUT)/%.elf build/app.conf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	@_api=$$(awk '$$1 == "userland/$*" { print $$2 }' build/app.conf); \
	_opts=""; if [ "$*" = "gshell" ]; then _opts="--gfx"; fi; \
	python3 sdk/mkos32x.py $< $@ --elf $(RESIDENT_OUT)/$*.elf --api $$_api --heap 0 $$_opts
endif
ifneq ($(LANSTIM)$(filter userland,$(RESIDENT_OUT)),)
# Repackage the deployment paths only when the measurement mode has changed.
SHELL_MODE = build/out/shell.mode
$(SHELL_MODE): FORCE
	@mkdir -p $(@D)
	@if [ "$$(cat $@ 2>/dev/null)" != "[$(LANSTIM)]" ]; then echo "[$(LANSTIM)]" > $@; fi
userland/shell.bin userland/gshell.bin: $(SHELL_MODE)
endif

# === Shell Module ===
SHELL_SESSION = $(if $(LANSTIM),$(RESIDENT_OUT)/shell/lanbench_session.o)
INST_HDRS = \
	sys/platform/$(PLATFORM)/platform_install_layout.h \
	sys/include/platform_install_boot.h \
	userland/system/inst_hdd.h \
	userland/system/inst_disk.h \
	userland/shell/hdprep_plan.h \
	sys/fs/pc98pt.h \
	sys/fs/ext2/ext2_layout.h \
	$(SDK_KAPI_HDR)
SHELL_INSTALL_OBJ = hd_drive.o install_plan.o install_hdprep.o
SHELL_OBJ = $(SHELL_SRC:.c=.o) $(addprefix userland/shell/,$(SHELL_INSTALL_OBJ))

$(addprefix userland/shell/,$(SHELL_INSTALL_OBJ)): userland/shell/%.o: sys/platform/$(PLATFORM)/%.c $(INST_HDRS) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

# ヘッダと .inc の明示依存 (B7)。生成済み .d は Makefile の DEPFILES でも読む。
# 初回ビルドでも常駐側・外部プログラム側に同じ依存を与える。
# sys/include/memmap.h: cmd_sys.c の `mem` が常駐帯の定数を印字する (FONTPERF F3b で
# 帯を再割りしたとき、これが無いと旧い番地を印字する shell.bin が出来た)。
# lib/crc32_core.inc: cmd_peek.c の CRC32 (hsync・ローダと同じ核)。
SHELL_DEPS = \
	sys/include/usb_stat_contract.h \
	sys/include/probe_contract.h \
	sys/include/hwb_contract.h \
	userland/shell/hwb.h \
	sys/include/gf_command_contract.h \
	sys/include/gf_foundation_contract.h \
	sys/include/gfinit_contract.h \
	sys/include/recover_contract.h \
	sys/include/tri_command_contract.h \
	sys/include/gf5_result_contract.h \
	sys/include/pci_decode_contract.h \
	sdk/include/os32/ls.h \
	userland/shell/shell.h \
	userland/shell/hdprep_plan.h \
	sys/fs/pc98pt.h \
	sys/include/memmap.h \
	lib/crc32_core.inc \
	$(wildcard userland/shell/*.inc)

ifneq ($(LANSTIM),)
SHELL_MEASURE_OBJ := $(addprefix userland/shell/,rshell.o rshell_lan.o lanbench_session.o)
SHELL_OBJ := $(filter-out $(SHELL_MEASURE_OBJ),$(SHELL_OBJ)) $(SHELL_MEASURE_OBJ:userland/%=$(RESIDENT_OUT)/%)
$(RESIDENT_OUT)/shell/%.o: userland/shell/%.c $(SHELL_DEPS) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(PROGRAM_FLAGS) -DLANSTIM -Iuserland/shell $(INC_libos32filer) -c $< -o $@
endif

userland/shell/%.o: userland/shell/%.c $(SHELL_DEPS) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Iuserland/shell $(INC_libos32filer) -c $< -o $@

# PCI の純粋な復号 (sys/dev/pci/pci_decode.c) を `lspci` / `pcidump` からも使う。
# **写さない** — BAR の種別と番地、クラス名、Header Type の切り出しは
# カーネルと同じソースを CPL=3 用にもコンパイルして繋ぐ。復号の旧検査は撤去済み。ここを変更する際に tests/ に検査を追加する。
PCI_DECODE_USER_OBJ = userland/shell/pci_decode_user.o
$(PCI_DECODE_USER_OBJ): sys/dev/pci/pci_decode.c sys/dev/pci/pci_decode.h sys/include/pci_decode_contract.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Idrivers -c sys/dev/pci/pci_decode.c -o $@

# 区画表の共有部 (sys/fs/pc98pt.c) も同じ扱い — `hdprep` が書く区画表は
# カーネル・ローダ・nhd_deploy.py と 1 バイトも違ってはいけない
# (票 TASK_HDD_INSTALL 段 1-4)。
PC98PT_USER_OBJ = userland/shell/pc98pt_user.o
$(PC98PT_USER_OBJ): sys/fs/pc98pt.c sys/fs/pc98pt.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Idrivers -c sys/fs/pc98pt.c -o $@

$(BUILD_OUT)/app_sys.ld: sdk/link/app_sys.ld $(LAYOUT_HEADER)
	$(CC) -E -P -x c -I$(BUILD_OUT) $< -o $@

$(RESIDENT_OUT)/shell.elf: $(BUILD_OUT)/app_sys.ld $(CRT0_RESIDENT_OBJ) $(SHELL_OBJ) $(PCI_DECODE_USER_OBJ) $(PC98PT_USER_OBJ) $(FILER_DRAW_OBJ) $(LIBSAVE_OBJ) $(LIBMSG_OBJ)
	@mkdir -p $(@D)
	$(LD) -m elf_i386 -T $(BUILD_OUT)/app_sys.ld -nostdlib --nmagic --gc-sections -L$(LIBDIR) -L$(CROSS_DIR)/i386-elf/lib -L$(CROSS_DIR)/lib/gcc/i386-elf/13.2.0 -o $@ $(CRT0_RESIDENT_OBJ) $(SHELL_OBJ) $(PCI_DECODE_USER_OBJ) $(PC98PT_USER_OBJ) $(LGRP_BEG) $(FILER_DRAW_OBJ) -los32save $(LIBMSG_OBJ) $(LGRP_END) -lc -lgcc

# === sh — 同じシェルのソースを CPL=3 の外部アプリとして (票 T9 D1) ===
# 常駐 shell.bin (app_sys.ld = MEM_SHELL_LOAD_ADDR) の規則は上のまま一切変えない。同じ
# $(SHELL_SRC) を -DSHELL_AS_APP 付きで**専用の出力先** $(SH_OBJDIR) へ
# コンパイルし、crt0 + sdk/link/app.ld (0x500000) でリンクして sh.bin にする。
# .o を常駐の $(SHELL_OBJ) と混ぜないのが肝 — 混ぜると -DSHELL_AS_APP 付きの
# .o が shell.bin に流れ込む。受入 S7 は「shell.bin の SHA-256 が変更前後で
# 一致」なので、出力先もフラグも常駐側とは完全に分ける。
# 追加 OBJ (FILER_DRAW_OBJ / -los32save) は常駐と同じものをリンクする。
SH_OBJDIR = userland/shell/sh_obj
SH_OBJ = $(addprefix $(SH_OBJDIR)/,$(SHELL_INSTALL_OBJ)) $(patsubst userland/shell/%.c,$(SH_OBJDIR)/%.o,$(filter-out userland/shell/lanbench_session.c,$(SHELL_SRC)))

$(addprefix $(SH_OBJDIR)/,$(SHELL_INSTALL_OBJ)): $(SH_OBJDIR)/%.o: sys/platform/$(PLATFORM)/%.c $(INST_HDRS) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(PROGRAM_FLAGS) -DSHELL_AS_APP -c $< -o $@

userland/shell/cmd_hw.o $(SH_OBJDIR)/cmd_hw.o userland/shell/hwb_exec.o $(SH_OBJDIR)/hwb_exec.o: private PROGRAM_FLAGS += -Isys/platform/$(INC_MACHINE)
$(SH_OBJDIR)/%.o: userland/shell/%.c $(SHELL_DEPS) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(SH_OBJDIR)
	$(CC) $(PROGRAM_FLAGS) -DSHELL_AS_APP -Iuserland/shell $(INC_libos32filer) -c $< -o $@

# 常駐側と同じ sys/dev/pci/pci_decode.c を、sh.bin 用の出力先へ。
SH_PCI_DECODE_OBJ = $(SH_OBJDIR)/pci_decode_user.o
$(SH_PCI_DECODE_OBJ): sys/dev/pci/pci_decode.c sys/dev/pci/pci_decode.h sys/include/pci_decode_contract.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(SH_OBJDIR)
	$(CC) $(PROGRAM_FLAGS) -DSHELL_AS_APP -Idrivers -c sys/dev/pci/pci_decode.c -o $@

SH_PC98PT_OBJ = $(SH_OBJDIR)/pc98pt_user.o
$(SH_PC98PT_OBJ): sys/fs/pc98pt.c sys/fs/pc98pt.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(SH_OBJDIR)
	$(CC) $(PROGRAM_FLAGS) -DSHELL_AS_APP -Idrivers -c sys/fs/pc98pt.c -o $@

# main.c だけが #include する .inc の明示依存 (レシピ無し = 上のパターン規則に
# 前提だけを足す)。$(SHELL_DEPS) の wildcard でも拾えるが、wildcard は
# Makefile 読み込み時の 1 度しか評価されないので、新しく足した .inc が
# 同じ make の中で見落とされない保証をここに置く (userland/system/*.elf の
# install_recover.inc / hsync_protect.inc と同じ書き方)。
userland/shell/main.o:    userland/shell/sh_exec.inc userland/shell/sh_policy.inc userland/lib/input/libos32input_policy.h
userland/shell/ui.o $(SH_OBJDIR)/ui.o: userland/lib/input/libos32input_policy.h userland/lib/input/libos32input_prompt.h sys/platform/pc98/platform_input_caps.h
$(SH_OBJDIR)/main.o:      userland/shell/sh_exec.inc userland/shell/sh_policy.inc userland/lib/input/libos32input_policy.h

include build/messages.mk
$(addprefix userland/shell/,$(SHELL_MSG_OBJ)) $(addprefix $(SH_OBJDIR)/,$(SHELL_MSG_OBJ)): $(MSG_HEADERS) userland/lib/msg/os32_msg.h
$(addprefix userland/shell/,$(SHELL_MSG_OBJ)) $(addprefix $(SH_OBJDIR)/,$(SHELL_MSG_OBJ)): private PROGRAM_FLAGS += -Ibuild/out/gen/i18n
ifneq ($(LANSTIM),)
$(RESIDENT_OUT)/shell/rshell.o: $(MSG_HEADERS) userland/lib/msg/os32_msg.h
$(RESIDENT_OUT)/shell/rshell.o: private PROGRAM_FLAGS += -Ibuild/out/gen/i18n
endif

userland/sh.elf: sdk/link/app.ld $(CRT0_OBJ) $(SH_OBJ) $(SH_PCI_DECODE_OBJ) $(SH_PC98PT_OBJ) $(FILER_DRAW_OBJ) $(LIBMSG_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(SH_OBJ) $(SH_PCI_DECODE_OBJ) $(SH_PC98PT_OBJ) $(LGRP_BEG) $(FILER_DRAW_OBJ) -los32save $(LIBMSG_OBJ) $(LGRP_END) -lc -lgcc

sh: $(CRT0_OBJ) userland/sh.bin

clean-sh:
	rm -rf $(SH_OBJDIR)
	rm -f userland/sh.elf userland/sh.raw userland/sh.bin

.PHONY: sh clean-sh

# === gshell — GUI シェル (Rust、票 W1) ===
# shell.bin と同じシェル帯 (MEM_SHELL_LOAD_ADDR, app_sys.ld) に常駐する WM。userland/rust の
# ワークスペース外 (userland/gshell/、独立ワークスペース) にあるので
# DEFINE_RUST_PROGRAM は使わず個別に書く。カーネルが /bin/gshell.bin を
# シェル帯へ直接ロードする (config.h SYS_GSHELL_BIN、K4)。
GSHELL_DIR = userland/gshell
# RUST_TARGET_JSON はこの後 (Rust 節) で定義されるので、ここでは前提の
# 展開時に空にならないよう profile の値 (build/sdk-target.mk) から直に作る。
GSHELL_LIB = $(GSHELL_DIR)/target/$(basename $(notdir $(SDK_TARGET_RUST)))/release/libgshell.a

# GSHELL_FEATURES: ゲスト fixture の cargo feature (例 r1_fixture、T7b-b2 b2③)。
# 既定は空 = 製品 build。fixture 版の配備は `make gshell GSHELL_FEATURES=r1_fixture`
# の後に deploy する (deploy の programs は gshell を組み直さない)。
GSHELL_FEATURES ?=
ifneq ($(LANSTIM),)
override GSHELL_FEATURES += lanstim
endif
GSHELL_FEATURE_STAMP = $(GSHELL_DIR)/target/.os32-features
$(GSHELL_LIB): FORCE $(RUST_KAPI_RS)
	cd $(GSHELL_DIR) && OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release $(if $(GSHELL_FEATURES),--features "$(GSHELL_FEATURES)")
	@# cargo は feature を切り替えると前の build の成果物を古い mtime のまま戻す
	@# (hard link) ので、feature が前回と違うときだけ時刻を進めて gshell.elf を組み直す。
	@if [ "$$(cat $(GSHELL_FEATURE_STAMP) 2>/dev/null)" != "[$(GSHELL_FEATURES)]" ]; then \
		echo "[$(GSHELL_FEATURES)]" > $(GSHELL_FEATURE_STAMP); touch $@; fi

$(RESIDENT_OUT)/gshell.elf: $(SHELL_SESSION) userland/shell/bootcfg.o $(BUILD_OUT)/app_sys.ld $(CRT0_RESIDENT_OBJ) $(GSHELL_LIB) $(LIBMATH_OBJ) $(GFX2_OBJ) $(LIBCFG_OBJ) $(LIBMSG_OBJ)
	@mkdir -p $(@D)
	$(LD) -m elf_i386 -T $(BUILD_OUT)/app_sys.ld -nostdlib --nmagic --gc-sections --allow-multiple-definition \
		-L$(LIBDIR) -L$(CROSS_DIR)/i386-elf/lib -L$(CROSS_DIR)/lib/gcc/i386-elf/13.2.0 \
		-o $@ $(CRT0_RESIDENT_OBJ) $(SHELL_SESSION) userland/shell/bootcfg.o $(LGRP_BEG) $(LIBMATH_OBJ) $(GFX2_OBJ) $(LIBCFG_OBJ) $(LIBMSG_OBJ) $(GSHELL_LIB) $(LGRP_END) -lc -lgcc

gshell: $(CRT0_RESIDENT_OBJ) userland/gshell.bin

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

# === CD Installer (cdinst) ===
userland/lib/rt/pkg.o: userland/lib/rt/pkg.c userland/lib/rt/pkg.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/system/cdinst.o: userland/system/cdinst.c userland/lib/rt/pkg.h userland/lib/rt/dbgserial.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

# hd0 の規則は install と共有 (userland/system/inst_hdd.c / inst_disk.c)。区画表
# (sys/fs/pc98pt.c)、幾何と計画 (userland/shell/hdprep_plan.c)、ext2 の配置
# (sys/fs/ext2/ext2_layout.c) はカーネル・hdprep と同じソースを組む — **写さない**
# (票 TASK_HDD_INSTALL 段 2-9)。
userland/system/inst_disk.o: userland/system/inst_disk.c $(INST_HDRS) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@
userland/system/inst_hdd.o: userland/system/inst_hdd.c $(INST_HDRS) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@
userland/system/ext2_layout_user.o: sys/fs/ext2/ext2_layout.c sys/fs/ext2/ext2_layout.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@
userland/system/hdprep_plan_inst.o: userland/shell/hdprep_plan.c userland/shell/hdprep_plan.h sys/fs/pc98pt.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@
userland/system/pc98pt_inst.o: sys/fs/pc98pt.c sys/fs/pc98pt.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Idrivers -c $< -o $@
userland/system/install_disk.o: sys/platform/$(PLATFORM)/install_disk.c $(INST_HDRS) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/system/install_target.o: sys/platform/$(PLATFORM)/install_target.c $(INST_HDRS) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

INST_OBJ = \
	userland/system/install_target.o \
	userland/system/install_disk.o \
	userland/shell/install_plan.o \
	userland/system/inst_hdd.o \
	userland/system/inst_disk.o \
	userland/system/hdprep_plan_inst.o \
	userland/system/pc98pt_inst.o \
	userland/system/ext2_layout_user.o

userland/system/install_target.o: sys/include/ide_contract.h sys/include/types.h
userland/system/install_target.o userland/shell/install_hdprep.o $(SH_OBJDIR)/install_hdprep.o: sys/platform/$(PLATFORM)/install_geometry.h
INST_MSG_TARGETS = userland/system/install.elf userland/system/cdinst.o \
    userland/system/inst_disk.o userland/system/inst_hdd.o userland/system/install_target.o
$(INST_MSG_TARGETS): $(MSG_HEADERS) userland/lib/msg/os32_msg.h
$(INST_MSG_TARGETS): private PROGRAM_FLAGS += -ffunction-sections -Ibuild/out/gen/i18n
userland/system/cdinst.o: $(INST_HDRS)
$(INST_OBJ) userland/system/install.elf userland/system/cdinst.o \
userland/shell/cmd_hdprep.o userland/shell/hdprep_plan.o userland/shell/install_hdprep.o \
$(addprefix $(SH_OBJDIR)/,cmd_hdprep.o hdprep_plan.o $(SHELL_INSTALL_OBJ)): private PROGRAM_FLAGS += -Isys/platform/$(INC_MACHINE)
userland/shell/cmd_hdprep.o userland/shell/hdprep_plan.o \
$(addprefix $(SH_OBJDIR)/,cmd_hdprep.o hdprep_plan.o): $(INST_HDRS)
userland/system/cdinst.elf: sdk/link/app.ld $(CRT0_OBJ) userland/system/cdinst.o userland/lib/rt/pkg.o $(DBG_OBJ) $(INST_OBJ) $(LIBMSG_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/cdinst.o userland/lib/rt/pkg.o $(DBG_OBJ) $(INST_OBJ) $(LIBMSG_OBJ) -lc -lgcc

cdinst: $(CRT0_OBJ) userland/system/cdinst.bin

# --- faultprobe (リング3 フォールト注入テスト, M3) ---
FAULTPROBE_SRC = userland/diag/faultprobe/main.c
FAULTPROBE_OBJ = $(FAULTPROBE_SRC:.c=.o)

userland/diag/faultprobe/%.o: userland/diag/faultprobe/%.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/faultprobe.elf: sdk/link/app.ld $(CRT0_OBJ) $(FAULTPROBE_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(FAULTPROBE_OBJ) $(LGRP_BEG) $(LGRP_END) -lc -lgcc

faultprobe: $(CRT0_OBJ) userland/diag/faultprobe.bin

# --- ring3_fault / ring3_guard (CPL=3、crt0 を付けず自前で刻印) ---
userland/diag/x86/ring3_fault.o userland/diag/x86/ring3_guard.o: userland/diag/x86/ring3_marker.h
# --- ring3_fault (CPL=3 フォールト kill 検証, v2 M1e) ---
# crt0 非依存・--ring3 バイナリ。わざとカーネル帯域へ
# 書き込み #PF させ、M1e の kill + fault_kill_count を検証する。
userland/diag/x86/ring3_fault.o: userland/diag/x86/ring3_fault.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/x86/ring3_fault.elf: userland/diag/x86/ring3_fault.o sdk/link/app.ld
	$(LD) -m elf_i386 -T sdk/link/app.ld -nostdlib --nmagic --gc-sections -o $@ userland/diag/x86/ring3_fault.o

userland/diag/x86/ring3_fault.bin: userland/diag/x86/ring3_fault.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	$(OBJCOPY) -O binary $< userland/diag/x86/ring3_fault.raw
	python3 sdk/mkos32x.py userland/diag/x86/ring3_fault.raw $@ --elf $< --api 39 --ring3
	@rm -f userland/diag/x86/ring3_fault.raw

ring3_fault: userland/diag/x86/ring3_fault.bin
.PHONY: ring3_fault

# --- ring3_guard (M3 ハードニング: heap/stack ガードページ検証) ---
# shlib の場合は共有 text に直に書いて RO を確かめるので、GUI を使う印を付ける。
userland/diag/x86/ring3_guard.o: userland/diag/x86/ring3_guard.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/x86/ring3_guard.elf: userland/diag/x86/ring3_guard.o sdk/link/app.ld
	$(LD) -m elf_i386 -T sdk/link/app.ld -nostdlib --nmagic --gc-sections -o $@ userland/diag/x86/ring3_guard.o

userland/diag/x86/ring3_guard.bin: userland/diag/x86/ring3_guard.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	$(OBJCOPY) -O binary $< userland/diag/x86/ring3_guard.raw
	python3 sdk/mkos32x.py userland/diag/x86/ring3_guard.raw $@ --elf $< --api 39
	@rm -f userland/diag/x86/ring3_guard.raw

ring3_guard: userland/diag/x86/ring3_guard.bin
.PHONY: ring3_guard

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


# ---------------------------------------------------------------------------
# DEFINE_TEST — テストプログラム定義テンプレート
# $(1) = テスト名 (tests/ 以下のベース名)
# $(2) = リンク対象 OBJ リスト
# $(3) = 追加コンパイルフラグ
# ---------------------------------------------------------------------------
# $(4) = テストの所在ディレクトリ (userland/tests または game/tests)
define DEFINE_TEST
$(4)/$(1).o: $(4)/$(1).c | $$(ABI_CONTRACT_ORDER)
	$$(CC) $$(PROGRAM_FLAGS) $(3) -c $$< -o $$@

$(4)/$(1).elf: sdk/link/app.ld $$(CRT0_OBJ) $(4)/$(1).o $(2)
	$$(LD) $$(PROGRAM_LDFLAGS) -o $$@ $$(CRT0_OBJ) $(4)/$(1).o $$(LGRP_BEG) $(2) $$(LGRP_END) -lc -lgcc

$(1): $$(CRT0_OBJ) $(4)/$(1).bin

.PHONY: $(1)
endef

DIAG_GUI = $(BUILD_OUT)/gui_stub.o
$(foreach n,$(DIAG_LINK),$(eval $(call DEFINE_TEST,$(n),$(DIAG_LIB_$(n)),$(DIAG_CF_$(n)),$(APP_DIR_$(n)))))


.PHONY: sndl_test gfxdiag gfxmodes
sndl_test: $(CRT0_OBJ) userland/diag/sndl_test.bin
userland/x86/sndl_fault.o: userland/x86/sndl_fault.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

gfxdiag: $(CRT0_OBJ) userland/system/gfxdiag.bin
gfxmodes: $(CRT0_OBJ) userland/system/gfxmodes.bin
userland/system/gfxdiag_legacy.o: userland/system/gfxdiag_legacy.c sdk/include/os32/pc98.h sdk/include/os32/pc98_display_abi.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/system/gfxmodes.o userland/system/gfxdiag.o userland/system/gfxdiag_legacy.o \
$(addprefix userland/diag/,gfx200_test.o gfx_demo200.o gxcur.o gxfull.o in2_test.o): userland/lib/rt/diag_wait.h

# === 標準アプリ ===
# アプリは apps/Makefile が SDK 経由でビルドする。ここでは定義を持たない。
# 標準アプリは別リポジトリ ske-studio/os32-apps (SDK 経由ビルド)。

# === ベースプログラム パターンルール ===
# .o を経ずに .elf を作るので、-MT $@ で .d の依存先を .elf にする (ヘッダ・.inc の変更で .elf を作り直す)。
userland/cmds/%.elf: userland/cmds/%.c sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/cmds/$*.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/$*.o -lc -lgcc

define APP_RULE
$(2)/$(1).o: $(2)/$(1).c $$(APP_DEP_$(1).pc98) build/apps.mk | $$(ABI_CONTRACT_ORDER)
	$$(CC) $$(PROGRAM_FLAGS) $$(APP_CF_$(1).pc98) -c $$< -o $$@
$(2)/$(1).elf: sdk/link/app.ld $$(CRT0_OBJ) $(2)/$(1).o $$(APP_IN_$(1)) $$(APP_GRP_$(1))
	$$(LD) $$(PROGRAM_LDFLAGS) -o $$@ $$(CRT0_OBJ) $(2)/$(1).o $$(APP_IN_$(1)) $$(if $$(strip $$(APP_GRP_$(1))),$$(LGRP_BEG) $$(APP_GRP_$(1)) $$(LGRP_END)) -lc -lgcc
endef
$(foreach n,$(APP_NAMES),$(if $(strip $(APP_IN_$(n))$(APP_GRP_$(n))$(APP_CF_$(n).pc98)),$(eval $(call APP_RULE,$(n),$(APP_DIR_$(n))))))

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

userland/diag/x86/kstr_bench.o: userland/diag/x86/kstr_bench.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/x86/kstr_bench.elf: sdk/link/app.ld $(CRT0_OBJ) userland/diag/x86/kstr_bench.o \
                               userland/diag/x86/kstr_asm_a.o userland/diag/x86/kstr_c_c.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/x86/kstr_bench.o \
	      userland/diag/x86/kstr_asm_a.o userland/diag/x86/kstr_c_c.o -lc -lgcc

kstr_bench: $(CRT0_OBJ) userland/diag/x86/kstr_bench.bin

userland/diag/%.elf: userland/diag/%.c sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/diag/$*.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/$*.o -lc -lgcc

userland/system/%.elf: userland/system/%.c sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/system/$*.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/$*.o -lc -lgcc

# .inc を #include する system プログラムの明示依存 (レシピ無し = 上のパターン規則に前提だけ足す)。
# 2026-09-14: install_recover.inc を直しても install.bin が再ビルドされず古いバイナリを配備した
# (userland の .d は Makefile 末尾の -include の対象外)。
userland/system/install.elf: userland/system/install_recover.inc sdk/include/stat32.h
# install は hd0 の手順を cdinst と共有する (上の INST_OBJ)。パターン規則は
# 自分の .o しか繋がないので、install だけ明示の規則で置き換える。
userland/system/install.elf: userland/system/install.c $(INST_HDRS) $(INST_OBJ) $(LIBMSG_OBJ) sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o userland/system/install.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/install.o $(INST_OBJ) $(LIBMSG_OBJ) -lc -lgcc
userland/system/hsync.elf userland/system/inst_disk.o: userland/system/ext2_need.h
userland/system/hsync.elf: userland/system/hsync_protect.inc userland/system/hsync_fep.inc
userland/system/hsync.elf: userland/system/hsync.c $(HSYNC_OBJ) sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Isys/arch/$(ARCH) -Isys/platform/$(INC_MACHINE) -MT $@ -c userland/system/hsync.c -o userland/system/hsync.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/hsync.o $(filter userland/system/%.o,$^) -lc -lgcc
userland/system/hsync.elf: lib/crc32_core.inc sys/kern/exec/os32x_hdr.c sys/kern/exec/os32x_hdr.h sys/include/endian_le.h sys/arch/$(ARCH)/arch_exec_image.h

# === ELF → RAW → OS32X BIN 変換 ===
# ユーザーランドぶん。ゲームは game/Makefile が自前で持つ。
# build/app.conf のキーはリポジトリルートからの拡張子なしパス
# (例: userland/cmds/grep)。キーが実在するターゲットと
# app.conf との一致を確かめる旧検査は撤去済み。ここを変更する際に tests/ に検査を追加する。
# 列: 名前 APIバージョン ヒープサイズ [gfx|cui|gfx+cui|launcher]
#   4 列目 gfx = 全画面 GFX を使う宣言 (OS32X_FLAG_GFX、mkos32x --gfx)。
#   省略 = 無し。gfx_init / gfx_init_200 を呼ぶプログラムに立てる (票 T8 D1a)。
#   4 列目 cui = CUI 専用の宣言 (OS32X_FLAG_CUI_ONLY、mkos32x --cui-only)。
#   KAPI の向こうで画面と BIOS を丸ごと持っていくもの (v86 / VDM) に立てる。
#   GUI からの exec_start はこれを OS32_ERR_INVAL で断る (票 T8-2)。
#   4 列目 launcher = 起動要求者の宣言 (OS32X_FLAG_LAUNCHER、mkos32x --launcher)。
#   launch_req (KAPI v49) を呼ぶもの (端末 / sh) に立てる。カーネルはこの
#   宣言の無い CPL=3 からの launch_req を断る (票 T9 D3、D1a)。
#   フラグの立て忘れを調べる旧検査は撤去済み。ここを変更する際に tests/ に検査を追加する。
userland/%.raw: userland/%.elf
	$(OBJCOPY) -O binary $< $@

userland/%.bin: userland/%.raw userland/%.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py build/app.conf
	@$(call APP_CONF_SH,userland/$*); \
	if [ "$*" = "shell" ] || [ "$*" = "gshell" ]; then _heap=0; fi; \
	_opts=""; \
	if [ "$*" = "diag/mem_stat_compat_test" ]; then _opts="$$_opts --compat-api"; fi; \
	if [ "$$_heap" != "0" ]; then _opts="$$_opts --heap $$_heap"; fi; \
	python3 sdk/mkos32x.py $< $@ --elf userland/$*.elf --api $$_api $$_opts $$_decl

# === ヘルパーツール ===
unicode_bin: $(BUILD_OUT)/unicode.bin

tools/gen_unicode: tools/gen_unicode.c lib/unicode_jis_table.h sys/kern/console/unicode_file.h sys/include/endian_le.h sys/include/types.h sys/include/callconv.h
	gcc -std=gnu11 -O2 -I. -Isys/include $< -o $@

$(BUILD_OUT)/unicode.bin: tools/gen_unicode
	@mkdir -p $(BUILD_OUT)
	./tools/gen_unicode --pairs $@

# ============================================================================
# Rust プログラム ビルドルール
# ============================================================================
RUST_PROGRAMS_DIR = userland/rust
# target の spec の名前は SDK の profile が持つ (sdk/target_profile.py の rust)。
RUST_TARGET_JSON = $(basename $(notdir $(SDK_TARGET_RUST)))
RUST_TARGET_DIR = $(RUST_PROGRAMS_DIR)/target/$(RUST_TARGET_JSON)/release
RUST_KAPI_RS = sdk/rust/os32api/src/kapi_generated.rs

# Rustバインディング自動再生成 (kapi.json変更時)
$(RUST_KAPI_RS): sdk/kapi.json sdk/kapi_rust_gen.py
	python3 sdk/kapi_rust_gen.py

# ---------------------------------------------------------------------------
# DEFINE_RUST_PROGRAM — Rustプログラム定義テンプレート
# $(1) = Rustクレート名 (Cargoワークスペースメンバー名)
# $(2) = 出力先ディレクトリ (例: userland/tests)
# $(3) = 追加リンクOBJ (例: $(LIBMATH_OBJ))
# ---------------------------------------------------------------------------
define DEFINE_RUST_PROGRAM
$(RUST_TARGET_DIR)/lib$(1).a: FORCE $(RUST_KAPI_RS)
	cd $(RUST_PROGRAMS_DIR) && OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p $(1) $(4)

$(2)/$(1).elf: sdk/link/app.ld $$(CRT0_OBJ) $(RUST_TARGET_DIR)/lib$(1).a $(3)
	$$(LD) $$(PROGRAM_LDFLAGS) --allow-multiple-definition \
		-o $$@ $$(CRT0_OBJ) \
		$$(LGRP_BEG) $(3) $(RUST_TARGET_DIR)/lib$(1).a $$(LGRP_END) \
		-lc -lgcc

$(1)_rust: $$(CRT0_OBJ) $(2)/$(1).bin

.PHONY: $(1)_rust
endef

RUST_FLAGS_gdi_test = $(if $(KDEBUG_MEASURE_FLAG),--features kdebug-measure)
$(foreach n,$(RUST_TESTS),$(eval $(call DEFINE_RUST_PROGRAM,$(n),userland/diag$(if $(filter $(n),$(RUST_ARCH_TESTS)),/$(ARCH)),$(RUST_LIB_$(n)),$(RUST_FLAGS_$(n)))))
programs: $(addsuffix _rust,$(RUST_TESTS)) $(DIAG_LINK)

# === libos32gui.shlib — 共有ライブラリ (番地 0 でリンク、票 C3 / K3) ===
# 先頭 4KB がジャンプ表 (OS32ShlibHeader)。crt0 は付けない (入口は表であって
# _start ではない)。tools/mkshlib.py が ELF のセクション情報からヘッダの
# text_pages / data_vaddr / data_pages を焼き、OS32X_FLAG_SHLIB 付きの OS32X にする。
# shlib.rs と stub.rs の番号表を照合する旧検査は撤去済み。ここを変更する際に tests/ に検査を追加する。
SHLIB_GUI_LIB = $(RUST_TARGET_DIR)/liblibos32gui.a

$(SHLIB_GUI_LIB): FORCE $(RUST_KAPI_RS)
	cd $(RUST_PROGRAMS_DIR) && OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p libos32gui --features shlib

# libos32host.a (票 N4) も静的リンク: 表 105..=110 の host_* が呼ぶ。`kapi` は
# libos32cfg (cfg_backend.c) と共用で SHLIB_GUI_LIB (cfgro.rs) が供給する
# (--allow-multiple-definition 済み。nm で kapi 定義は 1 本を確認)。
# メモリ: libos32host の bss 16KB (print_stream の g_stream_buf) で shlib の
# per-app .data/.bss が 4 → 8 ページ (data_pages=8、K3 がアプリごとに複製)。
# GUI アプリ 1 本あたり +16KB。共有 .text は host_* ぶんだけ増える。
# Select the KAPI allocator before extracting GX members from libos32gfx2.a.
$(BUILD_OUT)/gx_shlib_context.o: userland/lib/gfx/v2/context.c userland/lib/gfx/v2/gx_internal.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32gfx) -Ilib -Isys/kern -DGX_SHLIB -c $< -o $@

userland/libos32gui.elf userland/libos32gui.alt.elf: sdk/link/shlib.ld $(BUILD_OUT)/gx_shlib_context.o $(SHLIB_GUI_LIB) $(LIBMATH_OBJ) $(GFX2_OBJ) $(LIBCFG_OBJ) $(LIBHOST_OBJ)
	$(LD) -m elf_i386 $(SHLIB_LDFLAGS) -T sdk/link/shlib.ld -nostdlib --nmagic --gc-sections -u gfx2_draw_enter \
		--allow-multiple-definition -L$(LIBDIR) -L$(CROSS_DIR)/i386-elf/lib \
		-L$(CROSS_DIR)/lib/gcc/i386-elf/13.2.0 -o $@ \
		$(BUILD_OUT)/gx_shlib_context.o $(LGRP_BEG) $(LIBMATH_OBJ) $(GFX2_OBJ) $(LIBCFG_OBJ) $(LIBHOST_OBJ) $(SHLIB_GUI_LIB) $(LGRP_END) -lc -lgcc

userland/libos32gui.alt.elf: private SHLIB_LDFLAGS = --defsym=__os32_shlib_base=$(SHLIB_ALT_BASE)
userland/libos32gui.raw userland/libos32gui.alt.raw: %.raw: %.elf
	$(OBJCOPY) -O binary $< $@

userland/libos32gui.shlib: userland/libos32gui.raw userland/libos32gui.alt.raw userland/libos32gui.elf tools/mkshlib.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 tools/mkshlib.py $< $@ --elf userland/libos32gui.elf --alt userland/libos32gui.alt.raw --api 51

shlib: userland/libos32gui.shlib

.PHONY: shlib

# Rustクリーン
clean-rust:
	cd $(RUST_PROGRAMS_DIR) && cargo clean 2>/dev/null || true

FORCE:
.PHONY: clean-rust FORCE

# === プログラム集約ターゲット ===
# programs: に足し忘れたターゲットは make all でビルドされないまま
# tools/deploy.yaml が古いバイナリを NHD に残す (deploy.yaml 冒頭の警告を参照)。
# プログラムを追加したらこの一覧にも必ず足すこと。
programs_base: $(CRT0_OBJ) $(BASE_PROGRAMS_BIN) $(BUILD_OUT)/int80.img $(BUILD_OUT)/fmtone.img $(BUILD_OUT)/fmscore.img

$(BUILD_OUT)/fmtone.img: userland/diag/soft86_tone.asm
	@mkdir -p $(@D)
	$(AS) -f bin $< -o $@

$(BUILD_OUT)/fmscore.img: userland/diag/soft86_score.asm
	@mkdir -p $(@D)
	$(AS) -f bin $< -o $@

$(BUILD_OUT)/int80.img: tools/gen_v86_int80.py
	python3 $< --out $@

programs: \
	gfxmodes \
	gfxdiag \
	libs \
	$(DBG_OBJ) \
	programs_base \
	sh \
	$(DIAG_MAIN) \
	cdinst \
	lz4_cmd \
	ring3_fault \
	ring3_guard \
	hello_r3 \
	kstr_bench \
	gshell \
	shlib

# === KAPI ヘッダ依存 ===
userland/%.o: $(SDK_KAPI_HDR)
$(shell find userland -name '*.o' 2>/dev/null): $(SDK_KAPI_HDR)

# === プログラムクリーン ===
clean-programs: clean-rust clean-gshell
	rm -f $(FAULTPROBE_OBJ) userland/x86/sndl_fault.o
	rm -f $(foreach d,cmds cmds/pc98 diag diag/x86 diag/pc98,$(addprefix userland/$(d)/,*.o *.elf *.raw *.bin))
	rm -f $(UTIL_OBJECTS) $(UTIL_OBJECTS:.o=.d)
	rm -f userland/diag/x86/kstr_ren_a.txt userland/diag/x86/kstr_ren_c.txt userland/diag/x86/kstr_c_raw.d
	rm -f userland/system/*.o userland/system/*.elf userland/system/*.raw userland/system/*.bin
	rm -f sdk/crt/*.o sdk/crt/resident/*.o
	rm -f userland/shell/*.o
	rm -rf userland/shell/sh_obj
	rm -f userland/sh.elf userland/sh.raw userland/sh.bin

	rm -f userland/lib/rt/*.o
	rm -f lib/lz4_prog.o lib/utf8_prog.o
	rm -f lib/zlib/*.o
	rm -f $(BUILD_OUT)/unicode.bin tools/gen_unicode

.PHONY: programs programs_base game sh lz4_cmd cdinst faultprobe
.PHONY: gfx200_test gfx_demo200 db_test e2test math_test
.PHONY: kstr_bench

.PHONY: unicode_bin
.PHONY: clean-programs

# T2h h2: same guest, default 256KiB and explicit 512KiB; no public format change.
userland/diag/h2_stack.elf: userland/diag/h2_stack_probe.h userland/diag/h2_stack_probe.inc sys/include/memmap.h sdk/include/os32/os32_gui_shared.h
userland/diag/h2_stack512.elf: userland/diag/h2_stack.c userland/diag/h2_stack_probe.h userland/diag/h2_stack_probe.inc sys/include/memmap.h sdk/include/os32/os32_gui_shared.h sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -DH2_STACK_BYTES=$(H2_STACK512_BYTES) -c $< -o userland/diag/h2_stack512.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/h2_stack512.o -lc -lgcc
userland/diag/h2_stack512.bin: userland/diag/h2_stack512.raw userland/diag/h2_stack512.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --elf userland/diag/h2_stack512.elf --stack $(H2_STACK512_BYTES)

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

SHLIB_GUI2_LIB = $(RUST_TARGET_DIR)/liblibos32gui2.a
$(SHLIB_GUI2_LIB): FORCE $(RUST_KAPI_RS)
	cd $(RUST_PROGRAMS_DIR) && OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p libos32gui2

userland/libos32gui2.elf userland/libos32gui2.alt.elf: sdk/link/shlib.ld $(SHLIB_GUI2_LIB)
	$(LD) -m elf_i386 $(SHLIB_LDFLAGS) -T sdk/link/shlib.ld -nostdlib --nmagic --gc-sections -o $@ $(SHLIB_GUI2_LIB)

userland/libos32gui2.alt.elf: private SHLIB_LDFLAGS = --defsym=__os32_shlib_base=$(SHLIB_ALT_BASE)
userland/libos32gui2.raw userland/libos32gui2.alt.raw: %.raw: %.elf
	$(OBJCOPY) -O binary $< $@

userland/libos32gui2.shlib: userland/libos32gui2.raw userland/libos32gui2.alt.raw userland/libos32gui2.elf tools/mkshlib.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 tools/mkshlib.py $< $@ --elf userland/libos32gui2.elf --alt userland/libos32gui2.alt.raw --api 51

shlib: userland/libos32gui2.shlib
