# USER-only PowerPC applications use the selected SDK CRT and linker script.
ifeq ($(SDK_TARGET_CALL_ABI),powerpc-sysv)
PPC_USER_CRT := $(addprefix $(PPC_USER_OUT)/,$(notdir $(SDK_TARGET_CRT_USER)))
PPC_USER_FLAGS := \
	$(filter-out -mcpu=7450 -msoft-float,$(USER_CFLAGS)) \
	$(PPC_USER_ABI) \
	-fno-common \
	-I sdk/include \
	-I sdk/include/os32 \
	-Wno-attributes

LIBDIR := $(PPC_USER_OUT)
LIB_PREFIX := $(PPC_USER_OUT)/obj/
LIB_FLAGS = $(PPC_USER_FLAGS) -I. -Isys/include -Iuserland/lib -ffunction-sections -fdata-sections -MMD -MP
include build/libs.mk
SNDL_FAULT = $(PPC_USER_OUT)/sndl_fault.o
GFX_LEGACY = $(PPC_USER_OUT)/gfxdiag_legacy_nosys.o

# All USER links share one validated CRT/allocator closure.
PPC_USER_CRT += $(PPC_USER_OUT)/syscalls.o $(PPC_USER_OUT)/help.o
PPC_USER_NANO := $(PPC_USER_OUT)/nano/libos32nano.a
# Recursive: parse must not run the compiler (unsupported targets reject with zero calls, test_sep5_boot).
PPC_USER_LIBC = $(shell $(CC) $(PPC_USER_ABI) -print-file-name=libc.a)
PPC_USER_LIBGCC = $(shell $(CC) $(PPC_USER_ABI) -print-libgcc-file-name)
PPC_USER_LIBS = -L$(dir $(PPC_USER_LIBC)) -L$(dir $(PPC_USER_LIBGCC)) $(PPC_USER_NANO) -lc -lgcc
PPC_GUARDED_LD = python3 sdk/link_guard.py --target $(SDK_TARGET) --ar $(LD:%-ld=%-ar) $(LD)
PPC_USER_LINK = $(PPC_GUARDED_LD) -m $(SDK_TARGET_ELF_EMULATION) --gc-sections -z noexecstack -T $(SDK_TARGET_APP_LINK)
APP_OUT := $(PPC_USER_OUT)
APP_CFLAGS_BASE = $(filter-out -mcpu=7450 -msoft-float -I$(CROSS_DIR)/i386-elf/include,$(PROGRAM_FLAGS)) $(PPC_USER_ABI) -Wno-attributes
APP_LINK = $(PPC_USER_LINK) -nostdlib --nmagic
APP_CRT := $(PPC_USER_CRT)
APP_LIBS = $(PPC_USER_LIBS)
APP_CRT_DIR := $(APP_OUT)
PPC_USER_START_SRC ?= sdk/crt/ppc/start.c
APP_START = $(PPC_USER_START_SRC)
APP_CRT0 := sdk/crt/ppc/crt0.S
APP_UNICODE := $(PPC_UNICODE)
APP_CARGO := $(APP_OUT)/gui-apps
APP_CARGO_ENV = PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1
APP_CARGO_FLAGS = --target ../../$(SHLIB_RUST) --target-dir $(abspath $(1))
APP_LINK_DEPS := sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)

PPC_USER_APPS := \
	$(addprefix $(PPC_USER_OUT)/, \
	hello \
	fault)

.PHONY: hello ppc-fault
hello: $(PPC_USER_OUT)/hello.bin
ppc-fault: $(PPC_USER_OUT)/fault.bin

$(PPC_USER_OUT):
	mkdir -p $@

PPC_GUIPROB := $(PPC_USER_OUT)/$(if $(filter 1,$(PPC_C_GUI)),c-gui/)guiprob
ifeq ($(IMAGE),powermac)
all: $(PPC_GUIPROB).bin
KB_GENERATED_OWNERS += $(PPC_USER_OUT)/snd/header-stamped.S|共通実装|-
endif
PPC_CLIENT_DIR := $(PPC_USER_OUT)/gui-client
PPC_CLIENT_LIB := $(PPC_CLIENT_DIR)/cargo/powerpc-os32-none/release/liblibos32gui.a
PPC_CLIENT_OBJ := $(libos32cfg_OBJ) $(libos32host_OBJ) $(UTF8_OBJ)

.PHONY: ppc-client-cargo
$(PPC_CLIENT_LIB): ppc-client-cargo
	cd userland/rust && PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p libos32gui --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_CLIENT_DIR)/cargo)

SHLIB_OUT := $(PPC_USER_OUT)
SHLIB_OBJDIR := $(PPC_USER_OUT)
SHLIB_CFLAGS = $(PPC_USER_FLAGS)
SHLIB_LD = $(PPC_GUARDED_LD)
SHLIB_LDSCRIPT := sdk/link/ppc/shlib.ld
SHLIB_HEADER_SRC := userland/lib/snd/header_ppc.S
SHLIB_RUST := sdk/rust/powerpc-os32-none.json
SHLIB_CARGO = $(sh_dir)/cargo
SHLIB_CARGO_ENV = PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1
SHLIB_LIBC = $(PPC_USER_LIBC)
SHLIB_LIBGCC = $(PPC_USER_LIBGCC)
include build/shlib.mk

$(PPC_GUIPROB).o: userland/lib/rt/diag_wait.h
APP_CF_guiprob = $(if $(filter 1,$(PPC_C_GUI)),-DC_GUI_ACCEPT)
APP_CF_hal_test += $(KB_MEASURE)
APP_DEP_hal_test = $(if $(KB_EXEC),$(KB_OUT)/config/source-date.flags)
APP_DEP_guiprob := userland/ppc/guiprob_exclusive.h
APP_GRP_guiprob = $(PPC_CLIENT_OBJ) $(PPC_CLIENT_LIB) $(GFX2_OBJ)
APP_LD_guiprob = -Map=$(@:.elf=.map)
PPC_USER_APPS += $(PPC_GUIPROB)
DIAG_GUI = $(PPC_CLIENT_OBJ) $(PPC_CLIENT_LIB)
APP_NANO := $(PPC_USER_NANO)
NANO_BUILD := sdk/allocator/build_nano_target.py
NANO_ARGS := --cross-dir $(PPC_CROSS_DIR) $(APP_OUT)/nano
NANO_DEPS := tools/check_nano_inputs_target.py
FDISK_SRC := lib/pdisk/partition_map.c sys/platform/powermac/install_target.c $(wildcard userland/cmds/fdisk/*.c)
# pdisk の io.h を sys/include/io.h より先に引く。
APP_INC_fdisk := -Ilib/pdisk -Iuserland/cmds/fdisk -Iuserland/cmds/fdisk/compat
DIAG_EXCLUDE :=
PPC_DIAG_DIR := $(PPC_USER_OUT)/diag
# 受入側の既存のパスと ISO 9660 の短縮名だけを写す。
define DIAG_COPY
$(PPC_USER_OUT)/$(1).bin: $(PPC_DIAG_DIR)/$(2).bin
	cp $$< $$@
endef
$(eval $(call DIAG_COPY,memstat,mem_stat_test))
$(eval $(call DIAG_COPY,atadeny,ata_deny))
$(eval $(call DIAG_COPY,learnprb,learn_probe))
$(eval $(call DIAG_COPY,paldac,powermac/paldac))
$(foreach n,gxcur gxfull,$(eval $(call DIAG_COPY,$(n),$(n))))

DBG_OBJ := $(APP_OUT)/dbgserial.o
INST_DIR := $(APP_OUT)
INST_PLATFORM := install_target.c
SHELL_PLATFORM := hd_drive.c $(if $(filter 1,$(FEATURE_IDE)),install_target.c)
RESIDENT_OUT := $(APP_OUT)
SHELL_BUILD := $(APP_OUT)
SHELL_LAYOUT := $(KB_OUT)/memmap_layout.h
RES_CRT := $(filter-out $(APP_OUT)/syscalls.o,$(APP_CRT)) $(addprefix $(APP_CRT_DIR)/resident/,syscalls.o nano_adapter.o)
RES_SCRIPT := sdk/link/ppc/app_sys.ld
RES_LINK = $(PPC_GUARDED_LD) -m $(SDK_TARGET_ELF_EMULATION) -z noexecstack --gc-sections -nostdlib --nmagic -T $(SHELL_BUILD)/app_sys.ld -Map=$(@:.elf=.map) -L$(dir $(PPC_USER_LIBC)) -L$(dir $(PPC_USER_LIBGCC))
GSHELL_CARGO := $(APP_OUT)/resident/cargo
PPC_GUI_TRIAL ?= d-input
GSHELL_ENV = PPC_GUI_TRIAL="$(PPC_GUI_TRIAL)"
GSHELL_FEATURES = $(if $(filter 1,$(PPC_C_GUI)),c_gui_accept)
SHELL_MEASURE_DEP := $(KB_OUT)/config/input-measure.flags
include build/app-rules.mk

$(PPC_USER_OUT)/fp_probe_asm.o: userland/ppc/fp_probe.S sdk/os32x_hdr.py sdk/os32_generations.py | $(PPC_USER_OUT)
	python3 -B -c 'import sys; sys.path.insert(0,"sdk"); import os32x_hdr as h; print(".include \"userland/ppc/fp_probe.S\"\n.section .os32_generations,\"\",@progbits\n.long %d,%d,%d,%d" % (h.OS32X_HDR_VERSION,h.OS32_KAPI_ABI_GENERATION,h.OS32_MEMORY_LAYOUT_GENERATION,h.OS32_SHLIB_PROTOCOL))' > $(PPC_USER_OUT)/fp-probe-stamped.S
	$(CC) $(PPC_USER_MACHINE) -c $(PPC_USER_OUT)/fp-probe-stamped.S -o $@

ifeq ($(IMAGE),powermac)
all: libs programs
programs: $(RUST_BINS) $(APP_BINS) $(SHELL_APPS) $(INSTALL_APPS:%=$(INST_DIR)/%.bin)
endif

-include $(PPC_USER_OUT)/fp_probe.d $(PPC_USER_OUT)/fp_probe_asm.d
-include $(PPC_USER_CRT:.o=.d) $(addsuffix .d,$(PPC_USER_APPS))
$(PPC_USER_CRT) $(PPC_USER_OUT)/fp_probe_asm.o: build/ppc-user.mk
endif
