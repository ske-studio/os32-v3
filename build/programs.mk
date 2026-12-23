# ============================================================================
# programs.mk — 外部プログラム (OS32X) ビルドルール
# ============================================================================

# === ベースプログラム (単体ソースファイル → 自動ビルド) ===
C_CMDS = $(wildcard userland/cmds/*.c)
C_TESTS = \
	$(filter-out \
	userland/diag/mpegc.c \
	userland/diag/tickprobe.c \
	userland/diag/ata_deny.c \
	userland/diag/learn_probe.c \
	userland/diag/gfx2_i2.c \
	userland/diag/gfx2ext.c \
	userland/diag/gxlayer.c \
	userland/diag/gxcur.c \
	userland/diag/gxfull.c \
	userland/diag/paldac.c \
	userland/diag/hwscroll_probe.c \
	userland/diag/gfx200_test.c \
	userland/diag/gfx_demo200.c \
	userland/diag/blit_test.c \
	userland/diag/blit_test2.c \
	userland/diag/demo_tile.c \
	userland/diag/tile_bench.c \
	userland/diag/rotate_test.c \
	userland/diag/db_test.c \
	userland/diag/dbq.c \
	userland/diag/e2test.c \
	userland/diag/math_test.c \
	userland/diag/input_test.c \
	userland/diag/asset_test.c \
	userland/diag/asset_demo.c \
	userland/diag/ecs_test.c \
	userland/diag/save_test.c \
	userland/diag/mgx_test.c \
	userland/diag/kbd_echo.c \
	userland/diag/ring3_hello.c \
	userland/diag/ring3_fault.c \
	userland/diag/ring3_guard.c \
	userland/diag/kstr_bench.c, \
	$(wildcard userland/diag/*.c))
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
include build/utils-list.mk
UTIL_DEST := userland/cmds
UTIL_CFLAGS = $(PROGRAM_FLAGS)
UTIL_CRT := $(CRT0_OBJ)
UTIL_LINK = $(LD) $(PROGRAM_LDFLAGS)
UTIL_LIBS := -lc -lgcc
include build/utils.mk
C_BASE_PROGRAMS = $(C_CMDS) $(C_TESTS) $(C_SYSTEM)
BASE_PROGRAMS_BIN = $(addsuffix .bin,$(UTIL_APPS)) $(C_BASE_PROGRAMS:.c=.bin) userland/shell.bin userland/diag/h2_stack512.bin

# Pattern-rule intermediates must survive so the next build can reuse them.
.SECONDARY: $(BASE_PROGRAMS_BIN:.bin=.elf) $(BASE_PROGRAMS_BIN:.bin=.raw)

# T2g in-tree fixtures use the private SDK allocator inspection/serve seam.
userland/diag/trim_back.elf userland/diag/trim_front.elf: PROGRAM_FLAGS += -Isdk/allocator
userland/diag/trim_back.elf userland/diag/trim_front.elf: sdk/allocator/nano_adapter.h

userland/diag/hal_test.o: private PROGRAM_FLAGS += $(KDEBUG_MEASURE_FLAG)
userland/diag/hal_test.o userland/diag/gdi_test.elf: FORCE

userland/diag/lanbench.elf: userland/diag/lanbench_core.h lib/crc32_core.inc

userland/diag/pcm_play.elf: userland/diag/pcm_wav.h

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
userland/shell/cmd_file.o userland/shell/bootcfg.o $(SH_OBJDIR)/cmd_file.o $(SH_OBJDIR)/bootcfg.o userland/cmds/cfg.o: $(MSG_HEADERS) userland/lib/msg/os32_msg.h
userland/shell/cmd_file.o userland/shell/bootcfg.o $(SH_OBJDIR)/cmd_file.o $(SH_OBJDIR)/bootcfg.o userland/cmds/cfg.o: private PROGRAM_FLAGS += -Ibuild/out/gen/i18n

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

# === 共有 C ソースのユーザー空間ビルド ===
# lib/ のいくつかはカーネルと外部プログラムの双方から使う。カーネル側の
# sys/kern/%.o は KERNEL_CFLAGS でビルドされる (build/kernel.mk) ため、
# そのオブジェクトを外部プログラムにリンクすると 1 つの .o が 2 つの
# リンクドメインに跨ることになる。ユーザー空間用は _prog.o として
# PROGRAM_FLAGS で別途ビルドする。
lib/utf8_prog.o: lib/utf8.c lib/utf8.h $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Ilib -Isys/kern -c $< -o $@

# === LZ4 Command ===
lib/lz4_prog.o: lib/lz4.c lib/lz4.h lib/lz4_decode_core.inc | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Ilib -Isys/kern -c $< -o $@

userland/system/lz4.o: userland/system/lz4.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Ilib -Isys/kern -c $< -o $@

userland/system/lz4.elf: sdk/link/app.ld $(CRT0_OBJ) userland/system/lz4.o lib/lz4_prog.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/lz4.o lib/lz4_prog.o -lc -lgcc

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
userland/system/cdinst.o: $(INST_HDRS)
$(INST_OBJ) userland/system/install.elf userland/system/cdinst.o \
userland/shell/cmd_hdprep.o userland/shell/hdprep_plan.o userland/shell/install_hdprep.o \
$(addprefix $(SH_OBJDIR)/,cmd_hdprep.o hdprep_plan.o $(SHELL_INSTALL_OBJ)): private PROGRAM_FLAGS += -Isys/platform/$(INC_MACHINE)
userland/shell/cmd_hdprep.o userland/shell/hdprep_plan.o \
$(addprefix $(SH_OBJDIR)/,cmd_hdprep.o hdprep_plan.o): $(INST_HDRS)
userland/system/cdinst.elf: sdk/link/app.ld $(CRT0_OBJ) userland/system/cdinst.o userland/lib/rt/pkg.o $(DBG_OBJ) $(INST_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/cdinst.o userland/lib/rt/pkg.o $(DBG_OBJ) $(INST_OBJ) -lc -lgcc

cdinst: $(CRT0_OBJ) userland/system/cdinst.bin

# === Bench Module ===
BENCH_SRC = userland/diag/bench/main.c
BENCH_OBJ = $(BENCH_SRC:.c=.o)

userland/diag/bench/%.o: userland/diag/bench/%.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32gfx2) -c $< -o $@

userland/diag/bench.elf: sdk/link/app.ld $(CRT0_OBJ) $(BENCH_OBJ) $(GFX2_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(BENCH_OBJ) $(LGRP_BEG) $(GFX2_OBJ) $(LGRP_END) -lc -lgcc

bench: $(CRT0_OBJ) userland/diag/bench.bin

# === Bench Scale2x Module ===
BENCH_S2X_SRC = userland/diag/bench_scale2x/main.c
BENCH_S2X_OBJ = $(BENCH_S2X_SRC:.c=.o)

userland/diag/bench_scale2x/%.o: userland/diag/bench_scale2x/%.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32gfx) -c $< -o $@

userland/diag/bench_scale2x.elf: sdk/link/app.ld $(CRT0_OBJ) $(BENCH_S2X_OBJ) $(GFX2_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(BENCH_S2X_OBJ) $(LGRP_BEG) $(GFX2_OBJ) $(LGRP_END) -lc -lgcc

bench_scale2x: $(CRT0_OBJ) userland/diag/bench_scale2x.bin

# --- faultprobe (リング3 フォールト注入テスト, M3) ---
FAULTPROBE_SRC = userland/diag/faultprobe/main.c
FAULTPROBE_OBJ = $(FAULTPROBE_SRC:.c=.o)

userland/diag/faultprobe/%.o: userland/diag/faultprobe/%.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/faultprobe.elf: sdk/link/app.ld $(CRT0_OBJ) $(FAULTPROBE_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(FAULTPROBE_OBJ) $(LGRP_BEG) $(LGRP_END) -lc -lgcc

faultprobe: $(CRT0_OBJ) userland/diag/faultprobe.bin

# --- ring3_hello / ring3_fault / ring3_guard (CPL=3 検証用) ---
# マーカーは自分で確保した SHM。GUI fault 隔離の観測にも使うので
# --cui-only は立てない。公開 KAPI の追加・意味変更なし。
userland/diag/nop.o userland/diag/ring3_hello.o userland/diag/ring3_fault.o userland/diag/ring3_guard.o: userland/diag/ring3_marker.h
# --- ring3_hello (CPL=3 検証用最小プログラム, v2 M1) ---
# crt0 を link しない自己完結バイナリ (独自 _start)。標準 crt0 は
# kapi->sys_exit() 等カーネル関数ポインタを呼ぶが、M2 トランポリン前は CPL=3
# から呼べないため。mkos32x に --ring3 を付け OS32X_FLAG_RING3 を立てる。
# KAPI テーブルは使わず sys_shm_alloc/sys_exit を int 0x80 で呼ぶ。explicit ルールは
# %.elf / %.bin / %.raw パターンより優先される (crt0 リンクを回避)。
# ヘッダ v3 (票 TASK_KAPI_DATA_FIELDS): crt0 を付けない 3 本 (ring3_hello /
# ring3_fault / ring3_guard) は KAPI データ欄の配置の刻印を持たないので、
# ソースに OS32_KAPI_LAYOUT_STAMP(); を明示して置く (mkos32x は刻印の無い ELF を
# 断る)。--api 39 は mkos32x が v3 の最低版 63 へ引き上げる (旧カーネルでは
# 走らない = v3 の照合を持たないカーネルに載せない)。hello_r3 は
# crt0 をリンクした ELF の流用なので crt0 の刻印をそのまま持つ。
userland/diag/ring3_hello.o: userland/diag/ring3_hello.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/ring3_hello.elf: userland/diag/ring3_hello.o sdk/link/app.ld
	$(LD) -m elf_i386 -T sdk/link/app.ld -nostdlib --nmagic --gc-sections -o $@ userland/diag/ring3_hello.o

userland/diag/ring3_hello.bin: userland/diag/ring3_hello.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	$(OBJCOPY) -O binary $< userland/diag/ring3_hello.raw
	python3 sdk/mkos32x.py userland/diag/ring3_hello.raw $@ --elf $< --api 39 --ring3
	@rm -f userland/diag/ring3_hello.raw

ring3_hello: userland/diag/ring3_hello.bin
.PHONY: ring3_hello

# --- ring3_fault (CPL=3 フォールト kill 検証, v2 M1e) ---
# ring3_hello と同形の crt0 非依存・--ring3 バイナリ。わざとカーネル帯域へ
# 書き込み #PF させ、M1e の kill + fault_kill_count を検証する。
userland/diag/ring3_fault.o: userland/diag/ring3_fault.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/ring3_fault.elf: userland/diag/ring3_fault.o sdk/link/app.ld
	$(LD) -m elf_i386 -T sdk/link/app.ld -nostdlib --nmagic --gc-sections -o $@ userland/diag/ring3_fault.o

userland/diag/ring3_fault.bin: userland/diag/ring3_fault.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	$(OBJCOPY) -O binary $< userland/diag/ring3_fault.raw
	python3 sdk/mkos32x.py userland/diag/ring3_fault.raw $@ --elf $< --api 39 --ring3
	@rm -f userland/diag/ring3_fault.raw

ring3_fault: userland/diag/ring3_fault.bin
.PHONY: ring3_fault

# --- ring3_guard (M3 ハードニング: heap/stack ガードページ検証) ---
# shlib の場合は共有 text に直に書いて RO を確かめるので、GUI を使う印を付ける。
userland/diag/ring3_guard.o: userland/diag/ring3_guard.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/ring3_guard.elf: userland/diag/ring3_guard.o sdk/link/app.ld
	$(LD) -m elf_i386 -T sdk/link/app.ld -nostdlib --nmagic --gc-sections --defsym=__os32_shlib_dependency=1 -o $@ userland/diag/ring3_guard.o

userland/diag/ring3_guard.bin: userland/diag/ring3_guard.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	$(OBJCOPY) -O binary $< userland/diag/ring3_guard.raw
	python3 sdk/mkos32x.py userland/diag/ring3_guard.raw $@ --elf $< --api 39
	@rm -f userland/diag/ring3_guard.raw

ring3_guard: userland/diag/ring3_guard.bin
.PHONY: ring3_guard

# --- hello_r3 (M2 KAPI トランポリン検証: 既存 hello.c をソース無変更で CPL=3) ---
# hello.elf (crt0 リンク済み, 通常ビルド) をそのまま使い、--ring3 を付けた
# 別名 .bin にする。api->kprintf(%d/%s) / api->magic / api->version /
# crt0 の sys_exit 往復を CPL=3 で網羅する (T1-T5)。ソースは一切変えない。
userland/diag/hello_r3.bin: userland/diag/hello.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	$(OBJCOPY) -O binary $< userland/diag/hello_r3.raw
	python3 sdk/mkos32x.py userland/diag/hello_r3.raw $@ --elf $< --api 39 --ring3
	@rm -f userland/diag/hello_r3.raw

hello_r3: userland/diag/hello_r3.bin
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

# --- テストプログラム登録 ---

$(eval $(call DEFINE_TEST,sndl_test,userland/x86/sndl_fault.o $$(LIBDIR)/libos32sndl.a,,userland/diag))
userland/x86/sndl_fault.o: userland/x86/sndl_fault.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@
userland/diag/sndl_test.o: userland/diag/sndl_midi.inc
$(eval $(call DEFINE_TEST,mmtimetest,$$(LIBMMTIME_OBJ),$$(INC_libmmtime),userland/diag))

$(eval $(call DEFINE_TEST,gfxdiag,userland/system/gfxdiag_legacy.o $$(LIBDIR)/libos32pc98.a $$(GFX2_OBJ),,userland/system))
$(eval $(call DEFINE_TEST,gfxmodes,$$(GFX2_OBJ),,userland/system))
userland/system/gfxdiag_legacy.o: userland/system/gfxdiag_legacy.c sdk/include/os32/pc98.h sdk/include/os32/pc98_display_abi.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/system/gfxdiag.o: sdk/include/os32/os32_gfx2_video.h userland/system/gfxdiag_mpeg.h
userland/system/gfxmodes.o userland/system/gfxdiag.o userland/system/gfxdiag_legacy.o \
$(addprefix userland/diag/,asset_demo.o blit_test.o blit_test2.o demo_tile.o gfx200_test.o \
    gfx2draw.o gfx2ext.o gfx_demo200.o gxcur.o gxfull.o gxlayer.o hwscroll_probe.o \
    in2_test.o kbd_echo.o mouse_test.o mpegcs.o pegcchk.o rotate_test.o tile_bench.o): userland/lib/rt/diag_wait.h
$(eval $(call DEFINE_TEST,gxcur,$$(BUILD_OUT)/gui_stub.o $$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gxfull,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gfx2ext,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gxlayer,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gfx2_i1,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gfx2_i3,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gfx2_rh,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gfx2_ge,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,hal_test,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,pegcchk,$$(GFX2_OBJ),,userland/diag))
$(eval $(call DEFINE_TEST,gfx2_i2,$$(GFX2_OBJ),$$(INC_libos32gfx),userland/diag))

$(eval $(call DEFINE_TEST,hwscroll_probe,$$(GFX2_OBJ),$$(INC_libos32gfx),userland/diag))

$(eval $(call DEFINE_TEST,gfx200_test,$$(GFX2_OBJ),$$(INC_libos32gfx),userland/diag))
$(eval $(call DEFINE_TEST,gfx_demo200,$$(GFX2_OBJ),$$(INC_libos32gfx),userland/diag))
$(eval $(call DEFINE_TEST,blit_test,$$(GFX2_OBJ),$$(INC_libos32gfx),userland/diag))
$(eval $(call DEFINE_TEST,blit_test2,$$(GFX2_OBJ),$$(INC_libos32gfx),userland/diag))
$(eval $(call DEFINE_TEST,rotate_test,$$(GFX2_OBJ),$$(INC_libos32gfx),userland/diag))
$(eval $(call DEFINE_TEST,demo_tile,$$(TILEMAP_OBJ) $$(LIBASSET_OBJ),$$(INC_libos32tilemap),userland/diag))
$(eval $(call DEFINE_TEST,tile_bench,$$(TILEMAP_OBJ) $$(LIBASSET_OBJ),$$(INC_libos32tilemap),userland/diag))
$(eval $(call DEFINE_TEST,db_test,$$(LIBOS32DB_OBJ),$$(INC_libos32db),userland/diag))
$(eval $(call DEFINE_TEST,dbq,$$(LIBOS32DB_OBJ),$$(INC_libos32db),userland/diag))
$(eval $(call DEFINE_TEST,e2test,,,userland/diag))
$(eval $(call DEFINE_TEST,math_test,$$(LIBMATH_OBJ),$$(INC_libos32math),userland/diag))
$(eval $(call DEFINE_TEST,in2_test,lib/utf8_prog.o,-Ilib,userland/diag))
$(eval $(call DEFINE_TEST,input_test,$$(LIBINPUT_OBJ) $$(LIBMATH_OBJ),$$(INC_libos32input),userland/diag))
$(eval $(call DEFINE_TEST,asset_test,$$(LIBASSET_OBJ),$$(INC_libos32asset),userland/diag))
$(eval $(call DEFINE_TEST,asset_demo,$$(LIBASSET_OBJ),$$(INC_libos32asset),userland/diag))
$(eval $(call DEFINE_TEST,ecs_test,$$(LIBECS_OBJ) $$(LIBMATH_OBJ),$$(INC_libos32ecs),userland/diag))
$(eval $(call DEFINE_TEST,save_test,$$(LIBSAVE_OBJ),$$(INC_libos32save),userland/diag))
$(eval $(call DEFINE_TEST,mgx_test,$$(LIBMGX_OBJ),$$(INC_libos32mgx),userland/diag))
# kbd_echo — KAPI だけで動く CUI キー入力エコー (票 K7 の I1/I2/I3 観測手段)
$(eval $(call DEFINE_TEST,kbd_echo,,,userland/diag))

# === 標準アプリ ===
# アプリは apps/Makefile が SDK 経由でビルドする。ここでは定義を持たない。
# 標準アプリは別リポジトリ ske-studio/os32-apps (SDK 経由ビルド)。

# === SQLite Standalone Test ===
SQLITE_SA_DIR = userland/diag/sqlite_standalone
SQLITE_SA_CFLAGS = \
	$(C_STD_SQLITE) \
	-m32 \
	-march=i386 \
	-ffreestanding \
	-fno-pie \
	-fno-stack-protector \
	-nostdlib \
	-mno-red-zone \
	-O1 \
	-fcommon \
	-Wno-long-long \
	$(C_DIALECT_ERRORS) \
	-I. \
	-Isys/include \
	$(SDK_INC) \
	-Iuserland/lib \
	-Ilib/sqlite3 \
	-include lib/sqlite3/os32_sqlite_config.h \
	-I$(CROSS_DIR)/i386-elf/include
SQLITE_SA_CFLAGS += -include sdk/include/os32/os32_unit_stamp.h

$(SQLITE_SA_DIR)/sqlite3_user.o: lib/sqlite3/sqlite3.c lib/sqlite3/os32_sqlite_config.h | $(ABI_CONTRACT_ORDER)
	$(SQLITE_CC) $(SQLITE_SA_CFLAGS) -w -c $< -o $@

$(SQLITE_SA_DIR)/sqlite_user_vfs.o: $(SQLITE_SA_DIR)/sqlite_user_vfs.c lib/sqlite3/os32_sqlite_config.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(SQLITE_SA_CFLAGS) -c $< -o $@

$(SQLITE_SA_DIR)/sqlite_standalone.o: $(SQLITE_SA_DIR)/sqlite_standalone.c lib/sqlite3/os32_sqlite_config.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(SQLITE_SA_CFLAGS) -c $< -o $@

SQLITE_SA_OBJ = \
	$(CRT0_OBJ) \
	$(DBG_OBJ) \
	$(SQLITE_SA_DIR)/sqlite_standalone.o \
	$(SQLITE_SA_DIR)/sqlite_user_vfs.o \
	$(SQLITE_SA_DIR)/sqlite3_user.o

$(SQLITE_SA_DIR)/sqlite_standalone.elf: sdk/link/app.ld $(SQLITE_SA_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(SQLITE_SA_OBJ) -lc -lgcc

sqlite_standalone: $(CRT0_OBJ) $(SQLITE_SA_DIR)/sqlite_standalone.bin

# === ベースプログラム パターンルール ===
# .o を経ずに .elf を作るので、-MT $@ で .d の依存先を .elf にする (ヘッダ・.inc の変更で .elf を作り直す)。
userland/cmds/%.elf: userland/cmds/%.c sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/cmds/$*.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/$*.o -lc -lgcc

userland/cmds/v86.elf: userland/cmds/v86.c userland/lib/snd/sndreset.h sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/cmds/v86.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/v86.o -lc -lgcc

# cfg — 設定レジストリの CUI (libos32cfg を静的リンク、票 S2-C)。既定の
# cmds/%.elf パターンはライブラリを引けないので明示規則。
userland/cmds/cfg.o: userland/cmds/cfg.c userland/lib/cfg/libos32cfg.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32cfg) -c $< -o $@

userland/cmds/cfg.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/cfg.o $(LIBCFG_OBJ) $(LIBMSG_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/cfg.o \
	      $(LGRP_BEG) $(LIBCFG_OBJ) $(LIBMSG_OBJ) $(LGRP_END) -lc -lgcc

# cfg_bench — 設定レジストリの計測 (票 S5-C、libos32cfg を静的リンク)。明示規則は
# 既定の tests/%.elf パターンに優先する。
userland/diag/cfg_bench.o: userland/diag/cfg_bench.c userland/lib/cfg/libos32cfg.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32cfg) -c $< -o $@

userland/diag/cfg_bench.elf: sdk/link/app.ld $(CRT0_OBJ) userland/diag/cfg_bench.o $(LIBCFG_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/cfg_bench.o \
	      $(LGRP_BEG) $(LIBCFG_OBJ) $(LGRP_END) -lc -lgcc

# kstr_bench — kstring のアセンブリ版と C 版を実機で測る
# (票 docs/archive/portability/TASK_KSTRING_BENCH.md)。
#
# **出荷するソースそのもの**を測る。写しは作らない。sys/kern/kstring_asm.asm と
# sys/kern/kstring_c.c は 13 本すべてが同名なので 1 つの実行ファイルに入らない。
# objcopy --redefine-syms に
# 接頭辞を付けさせ、アセンブリ版を a_*、C 版を c_* にして同居させる
# (libc の memcpy / strlen 等とも衝突しなくなる副産物つき)。
#
# 名前の表はここが管理元。sys/kern/kstring_asm.asm の global が増減したら
# ここと userland/diag/kstr_bench.c の kb_build_table を直す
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

userland/diag/kstr_asm_a.o: sys/kern/kstring_asm.asm
	$(AS) -p sdk/crt/generations.inc -f elf32 $< -o userland/diag/kstr_asm_raw.o
	@for f in $(KSTR_BENCH_FUNCS); do echo "$$f a_$$f"; done > userland/diag/kstr_ren_a.txt
	$(OBJCOPY) --redefine-syms=userland/diag/kstr_ren_a.txt userland/diag/kstr_asm_raw.o $@
	@rm -f userland/diag/kstr_asm_raw.o userland/diag/kstr_ren_a.txt

userland/diag/kstr_c_c.o: sys/kern/kstring_c.c sys/kern/kstring.h sys/include/types.h sys/include/callconv.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -Ilib -Isys/kern -c $< -o userland/diag/kstr_c_raw.o
	@for f in $(KSTR_BENCH_FUNCS); do echo "$$f c_$$f"; done > userland/diag/kstr_ren_c.txt
	$(OBJCOPY) --redefine-syms=userland/diag/kstr_ren_c.txt userland/diag/kstr_c_raw.o $@
	@rm -f userland/diag/kstr_c_raw.o userland/diag/kstr_c_raw.d userland/diag/kstr_ren_c.txt

userland/diag/kstr_bench.o: userland/diag/kstr_bench.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/kstr_bench.elf: sdk/link/app.ld $(CRT0_OBJ) userland/diag/kstr_bench.o \
                               userland/diag/kstr_asm_a.o userland/diag/kstr_c_c.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/kstr_bench.o \
	      userland/diag/kstr_asm_a.o userland/diag/kstr_c_c.o -lc -lgcc

kstr_bench: $(CRT0_OBJ) userland/diag/kstr_bench.bin

# tar — ustar の作成 / 展開 / 一覧 (票 S6)。ustar の読み書きは vendor した
# lib/microtar (rxi、MIT)。lib/lz4_prog.o と同じく、カーネル側とは別に
# PROGRAM_FLAGS でビルドした _prog.o を明示規則でリンクする
# (cmds/%.elf パターンはライブラリを引けない)。
lib/microtar/microtar_prog.o: lib/microtar/microtar.c lib/microtar/microtar.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -DMTAR_NO_STDIO -Ilib/microtar -c $< -o $@

userland/cmds/tar.o: userland/cmds/tar.c lib/microtar/microtar.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -DMTAR_NO_STDIO -Ilib/microtar -c $< -o $@

userland/cmds/tar.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/tar.o lib/microtar/microtar_prog.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/tar.o \
	      lib/microtar/microtar_prog.o -lc -lgcc

# Host Services のコマンド (票 N3) — libos32host を静的リンク。既定の
# cmds/%.elf パターンはライブラリを引けないので明示規則 (cfg.elf と同じ形)。
userland/cmds/wget.o: userland/cmds/wget.c userland/lib/host/libos32host.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32host) -c $< -o $@
userland/cmds/wget.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/wget.o $(LIBHOST_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/wget.o \
	      $(LGRP_BEG) $(LIBHOST_OBJ) $(LGRP_END) -lc -lgcc

userland/cmds/imgconv.o: userland/cmds/imgconv.c userland/lib/host/libos32host.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32host) -c $< -o $@
userland/cmds/imgconv.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/imgconv.o $(LIBHOST_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/imgconv.o \
	      $(LGRP_BEG) $(LIBHOST_OBJ) $(LGRP_END) -lc -lgcc

userland/cmds/imgview.o: userland/cmds/imgview.c userland/lib/host/libos32host.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32host) $(INC_libos32gfx2) -c $< -o $@
userland/cmds/imgview.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/imgview.o $(LIBHOST_OBJ) $(GFX2_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/imgview.o \
	      $(LGRP_BEG) $(LIBHOST_OBJ) $(GFX2_OBJ) $(LGRP_END) -lc -lgcc

userland/cmds/lpr.o: userland/cmds/lpr.c userland/lib/host/libos32host.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32host) -c $< -o $@
userland/cmds/lpr.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/lpr.o $(LIBHOST_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/lpr.o \
	      $(LGRP_BEG) $(LIBHOST_OBJ) $(LGRP_END) -lc -lgcc

userland/cmds/hclip.o: userland/cmds/hclip.c userland/lib/host/libos32host.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32host) -c $< -o $@
userland/cmds/hclip.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/hclip.o $(LIBHOST_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/hclip.o \
	      $(LGRP_BEG) $(LIBHOST_OBJ) $(LGRP_END) -lc -lgcc

userland/cmds/hdate.o: userland/cmds/hdate.c userland/lib/host/libos32host.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32host) -c $< -o $@
userland/cmds/hdate.elf: sdk/link/app.ld $(CRT0_OBJ) userland/cmds/hdate.o $(LIBHOST_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/cmds/hdate.o \
	      $(LGRP_BEG) $(LIBHOST_OBJ) $(LGRP_END) -lc -lgcc

userland/diag/%.elf: userland/diag/%.c sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/diag/$*.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/$*.o -lc -lgcc

userland/diag/bench/%.elf: userland/diag/bench/%.c sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/diag/bench/$*.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/bench/$*.o -lc -lgcc

userland/system/%.elf: userland/system/%.c sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -MT $@ -c $< -o userland/system/$*.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/$*.o -lc -lgcc

# .inc を #include する system プログラムの明示依存 (レシピ無し = 上のパターン規則に前提だけ足す)。
# 2026-09-14: install_recover.inc を直しても install.bin が再ビルドされず古いバイナリを配備した
# (userland の .d は Makefile 末尾の -include の対象外)。
userland/system/install.elf: userland/system/install_recover.inc
# install は hd0 の手順を cdinst と共有する (上の INST_OBJ)。パターン規則は
# 自分の .o しか繋がないので、install だけ明示の規則で置き換える。
userland/system/install.elf: userland/system/install.c $(INST_HDRS) $(INST_OBJ) sdk/link/app.ld $(CRT0_OBJ) | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o userland/system/install.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/system/install.o $(INST_OBJ) -lc -lgcc
userland/system/hsync.elf userland/system/inst_disk.o: userland/system/ext2_need.h
userland/system/hsync.elf: userland/system/hsync_protect.inc userland/system/hsync_fep.inc
userland/system/hsync.elf: PROGRAM_FLAGS += -Isys/arch/$(ARCH)
userland/system/hsync.elf: lib/crc32_core.inc sys/kern/exec/os32x_hdr.c sys/kern/exec/os32x_hdr.h sys/include/endian_le.h sys/arch/$(ARCH)/arch_exec_image.h

# === ELF → RAW → OS32X BIN 変換 ===
# ユーザーランドぶん。ゲームは game/Makefile が自前で持つ。
# build/app.conf のキーはリポジトリルートからの拡張子なしパス
# (例: userland/cmds/wc)。キーが実在するターゲットと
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
	@_api=$$(awk '$$1 == "userland/$*" { print $$2 }' build/app.conf); \
	_heap=$$(awk '$$1 == "userland/$*" { print $$3 }' build/app.conf); \
	_decl=$$(awk '$$1 == "userland/$*" { print $$4 }' build/app.conf); \
	_api=$${_api:-7}; \
	_heap=$${_heap:-0}; \
	if [ "$*" = "shell" ] || [ "$*" = "gshell" ]; then _heap=0; fi; \
	_opts=""; \
	if [ "$*" = "diag/mem_stat_compat_test" ]; then _opts="$$_opts --compat-api"; fi; \
	if [ "$$_heap" != "0" ]; then _opts="$$_opts --heap $$_heap"; fi; \
	if [ "$$_decl" = "gfx+cui" ]; then _opts="$$_opts --gfx --cui-only"; fi; \
	if [ "$$_decl" = "gfx" ]; then _opts="$$_opts --gfx"; fi; \
	if [ "$$_decl" = "cui" ]; then _opts="$$_opts --cui-only"; fi; \
	if [ "$$_decl" = "launcher" ]; then _opts="$$_opts --launcher"; fi; \
	python3 sdk/mkos32x.py $< $@ --elf userland/$*.elf --api $$_api $$_opts

# === ヘルパーツール ===
unicode_bin: $(BUILD_OUT)/unicode.bin

tools/gen_unicode: tools/gen_unicode.c lib/unicode_jis_table.h sys/kern/console/unicode_file.h sys/include/endian_le.h sys/include/types.h sys/include/callconv.h
	gcc -std=gnu11 -O2 -I. -Isys/include $< -o $@

$(BUILD_OUT)/unicode.bin: tools/gen_unicode
	@mkdir -p $(BUILD_OUT)
	./tools/gen_unicode --pairs $@

fep_dic: assets/fep.db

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

# --- Rustプログラム登録 ---
userland/diag/mpegcs.o: userland/diag/mpegc.c userland/system/gfxdiag_mpeg.h | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/diag/mpegcs.elf: sdk/link/app.ld $(CRT0_OBJ) userland/diag/mpegcs.o $(GFX2_OBJ)
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/diag/mpegcs.o $(LGRP_BEG) $(GFX2_OBJ) $(LGRP_END) -lc -lgcc

$(eval $(call DEFINE_RUST_PROGRAM,mpegrs,userland/diag,$$(GFX2_OBJ)))
userland/diag/mpegcs.elf userland/diag/mpegrs.elf: private PROGRAM_LDFLAGS += -Map=$(@:.elf=.map)

.PHONY: gfxdiag-mpeg
programs: gfxdiag-mpeg
gfxdiag-mpeg: userland/diag/mpegcs.bin userland/diag/mpegrs.bin

$(eval $(call DEFINE_RUST_PROGRAM,hello_gfx,userland/diag,$$(GFX2_OBJ)))
$(eval $(call DEFINE_RUST_PROGRAM,alloc_demo,userland/diag,))
$(eval $(call DEFINE_RUST_PROGRAM,trim_back_rs,userland/diag,))
programs: trim_back_rs_rust
$(eval $(call DEFINE_RUST_PROGRAM,math_test_rs,userland/diag,))
$(eval $(call DEFINE_RUST_PROGRAM,font_test,userland/diag,$$(GFX2_OBJ)))
# gshell 配下の GUI アプリは libos32gui_stub をリンクし、描画とウィジェットの本体は
# 共有ライブラリ /sys/lib/libos32gui.shlib (下) にある。
# 全画面の gdi_test は所有 GX を直接扱う。
$(eval $(call DEFINE_RUST_PROGRAM,gui_demo,userland/diag,))
# v1.2 の client API 試験 (C4): MessageBox/File/Input の modal_result、session_launch、icon16。stub のみ
$(eval $(call DEFINE_RUST_PROGRAM,v12_api_test,userland/diag,))
# T5a: 静的 Unicode consumer も gfx の v76 KAPI stub を使う。
$(eval $(call DEFINE_RUST_PROGRAM,t5a_display,userland/diag,))
programs: t5a_display_rust
# v1.2 File Manager (C5): Win3.1 風 2 ペイン、SESSION_REQUEST で起動依頼。stub のみ
$(eval $(call DEFINE_RUST_PROGRAM,filer,userland/system,$$(LIBMSG_OBJ)))
# 票 TASK_EDIT_GUI: テキストエディタの GUI 版 (v1.4 の最後の受入試験)。
# CUI 版 apps/edit とは別物なので名前を分ける (/usr/bin/edit_gui.bin)。
$(eval $(call DEFINE_RUST_PROGRAM,edit_gui,userland/system,$$(LIBMSG_OBJ)))
# ROADMAP v1.4 About dialog (/usr/bin/about.bin)。Start → Programs の about.bin から起動する。
$(eval $(call DEFINE_RUST_PROGRAM,about,userland/system,$$(LIBMSG_OBJ)))
$(eval $(call DEFINE_RUST_PROGRAM,gdi_test,userland/diag,$$(GFX2_OBJ),$(if $(KDEBUG_MEASURE_FLAG),--features kdebug-measure)))
$(eval $(call DEFINE_RUST_PROGRAM,lease_test,userland/diag,))
$(eval $(call DEFINE_RUST_PROGRAM,gui_bench,userland/diag,))

# === libos32gui.shlib — 共有ライブラリ (0x400000 常駐、票 C3 / K3) ===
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

userland/libos32gui.elf: sdk/link/shlib.ld $(BUILD_OUT)/gx_shlib_context.o $(SHLIB_GUI_LIB) $(LIBMATH_OBJ) $(GFX2_OBJ) $(LIBCFG_OBJ) $(LIBHOST_OBJ)
	$(LD) -m elf_i386 -T sdk/link/shlib.ld -nostdlib --nmagic --gc-sections \
		--allow-multiple-definition -L$(LIBDIR) -L$(CROSS_DIR)/i386-elf/lib \
		-L$(CROSS_DIR)/lib/gcc/i386-elf/13.2.0 -o $@ \
		$(BUILD_OUT)/gx_shlib_context.o $(LGRP_BEG) $(LIBMATH_OBJ) $(GFX2_OBJ) $(LIBCFG_OBJ) $(LIBHOST_OBJ) $(SHLIB_GUI_LIB) $(LGRP_END) -lc -lgcc

userland/libos32gui.raw: userland/libos32gui.elf
	$(OBJCOPY) -O binary $< $@

userland/libos32gui.shlib: userland/libos32gui.raw userland/libos32gui.elf tools/mkshlib.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 tools/mkshlib.py $< $@ --elf userland/libos32gui.elf --api 51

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
	mmtimetest \
	gfx2_i2 \
	gfx2ext \
	gxlayer \
	gxcur \
	gxfull \
	hwscroll_probe \
	libs \
	$(DBG_OBJ) \
	programs_base \
	sh \
	bench \
	cdinst \
	lz4_cmd \
	bench_scale2x \
	faultprobe \
	ring3_hello \
	ring3_fault \
	ring3_guard \
	hello_r3 \
	gfx200_test \
	gfx_demo200 \
	blit_test \
	blit_test2 \
	demo_tile \
	tile_bench \
	rotate_test \
	db_test \
	dbq \
	e2test \
	sqlite_standalone \
	math_test \
	input_test \
	kbd_echo \
	asset_test \
	asset_demo \
	ecs_test \
	save_test \
	mgx_test \
	kstr_bench \
	hello_gfx_rust \
	alloc_demo_rust \
	math_test_rs_rust \
	font_test_rust \
	gui_demo_rust \
	gdi_test_rust \
	lease_test_rust \
	gui_bench_rust \
	v12_api_test_rust \
	filer_rust \
	edit_gui_rust \
	about_rust \
	gshell \
	shlib

# === KAPI ヘッダ依存 ===
userland/%.o: $(SDK_KAPI_HDR)
$(shell find userland -name '*.o' 2>/dev/null): $(SDK_KAPI_HDR)

# === プログラムクリーン ===
clean-programs: clean-rust clean-gshell
	rm -f $(FAULTPROBE_OBJ) userland/x86/sndl_fault.o
	rm -f userland/diag/mmtimetest.o userland/diag/mmtimetest.elf userland/diag/mmtimetest.raw userland/diag/mmtimetest.bin
	rm -f userland/cmds/*.o userland/cmds/*.elf userland/cmds/*.raw userland/cmds/*.bin
	rm -f $(UTIL_OBJECTS) $(UTIL_OBJECTS:.o=.d)
	rm -f userland/diag/*.o userland/diag/*.elf userland/diag/*.raw userland/diag/*.bin
	rm -f userland/diag/kstr_ren_a.txt userland/diag/kstr_ren_c.txt userland/diag/kstr_c_raw.d
	rm -f userland/diag/bench/*.o userland/diag/bench/*.elf userland/diag/bench/*.raw userland/diag/bench/*.bin
	rm -f userland/diag/bench_scale2x/*.o userland/diag/bench_scale2x/*.elf userland/diag/bench_scale2x/*.raw userland/diag/bench_scale2x/*.bin
	rm -f userland/system/*.o userland/system/*.elf userland/system/*.raw userland/system/*.bin
	rm -f sdk/crt/*.o sdk/crt/resident/*.o
	rm -f userland/shell/*.o
	rm -rf userland/shell/sh_obj
	rm -f userland/sh.elf userland/sh.raw userland/sh.bin

	rm -f userland/lib/rt/*.o
	rm -f userland/diag/sqlite_standalone/*.o userland/diag/sqlite_standalone/*.elf userland/diag/sqlite_standalone/*.raw userland/diag/sqlite_standalone/*.bin
	rm -f lib/lz4_prog.o lib/utf8_prog.o
	rm -f lib/zlib/*.o
	rm -f lib/microtar/*.o
	rm -f $(BUILD_OUT)/unicode.bin tools/gen_unicode

.PHONY: programs programs_base game sh lz4_cmd cdinst bench bench_scale2x faultprobe
.PHONY: gfx200_test gfx_demo200 blit_test blit_test2 rotate_test
.PHONY: demo_tile tile_bench db_test e2test sqlite_standalone math_test
.PHONY: input_test kbd_echo kstr_bench
.PHONY: asset_test asset_demo ecs_test text_demo
.PHONY: inv_test
.PHONY: save_test

.PHONY: unicode_bin fep_dic
.PHONY: clean-programs

# T2h: 8MB code/stack/LARGE shapes, keyboard stdin stops, CUI-only headers.
H5_SHAPE_BINS := $(addprefix userland/diag/,h5_shape_i.bin h5_shape_ii.bin h5_shape_iii.bin)
userland/diag/h5_shape_i.elf userland/diag/h5_shape_ii.elf userland/diag/h5_shape_iii.elf: userland/diag/h5_shape.inc sys/include/memmap.h
userland/diag/h5_shape_i.bin userland/diag/h5_shape_iii.bin: userland/diag/%.bin: userland/diag/%.raw userland/diag/%.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --elf userland/diag/$*.elf --cui-only
userland/diag/h5_shape_ii.bin: userland/diag/h5_shape_ii.raw userland/diag/h5_shape_ii.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --elf userland/diag/h5_shape_ii.elf --stack $(H2_STACK512_BYTES) --cui-only
.PHONY: h5-shapes
h5-shapes: $(H5_SHAPE_BINS)

# T2h h2: same guest, default 256KiB and explicit 512KiB; no public format change.
H2_STACK512_BYTES := 524288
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

# T2h/h3 shared fixture code (the generic rule does not include userland .d).
userland/diag/h3a.o: userland/diag/h3a.c userland/diag/h3/fixture.inc userland/diag/h3/state.inc userland/diag/h3/protocol.h
userland/diag/h3b.o: userland/diag/h3b.c userland/diag/h3/fixture.inc userland/diag/h3/state.inc userland/diag/h3/protocol.h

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

check-guest:
	python3 tools/guest_tests.py

.PHONY: check-guest
include build/mucom.mk
