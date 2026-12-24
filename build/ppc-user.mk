# USER-only PowerPC applications use the selected SDK CRT and linker script.
ifeq ($(SDK_TARGET_CALL_ABI),powerpc-sysv)
PPC_USER_OUT ?= build/out/ppc-user
PPC_USER_CRT := $(addprefix $(PPC_USER_OUT)/,$(notdir $(SDK_TARGET_CRT_USER)))
PPC_USER_FLAGS := \
	$(filter-out -mcpu=7450 -msoft-float,$(USER_CFLAGS)) \
	$(PPC_USER_ABI) \
	-fno-common \
	-I sdk/include \
	-I sdk/include/os32 \
	-Wno-attributes

PPC_GFX2_SRC := \
	$(wildcard userland/lib/gfx/v2/*.c) \
	sys/hal/gfx/v2/format.c \
	userland/lib/math/trig.c \
	lib/utf8.c
PPC_GFX2_OBJ := $(addprefix $(PPC_USER_OUT)/gfx2/,$(PPC_GFX2_SRC:.c=.o))
PPC_GFX2 := $(PPC_USER_OUT)/libos32gfx2.a
ifeq ($(IMAGE),powermac)
# Compile the shared diagnostic in the product set. KB_ROOT_BINS selects it for acceptance.
all: $(PPC_USER_OUT)/snd2test.bin
all: $(PPC_GFX2) $(PPC_USER_OUT)/gfx2ext.o $(PPC_USER_OUT)/gxlayer.o $(PPC_USER_OUT)/gxcur.o $(PPC_USER_OUT)/gxfull.o
endif
$(PPC_GFX2_OBJ): $(PPC_USER_OUT)/gfx2/%.o: %.c
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -I. -Isys/include -MMD -MP -c $< -o $@

-include $(PPC_GFX2_OBJ:.o=.d)
$(PPC_GFX2): $(PPC_GFX2_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

# All USER links share one validated CRT/allocator closure.
PPC_USER_CRT += $(PPC_USER_OUT)/syscalls.o $(PPC_USER_OUT)/help.o
PPC_USER_NANO := $(PPC_USER_OUT)/nano/libos32nano.a
# Recursive: parse must not run the compiler (unsupported targets reject with zero calls, test_sep5_boot).
PPC_USER_LIBC = $(shell $(CC) $(PPC_USER_ABI) -print-file-name=libc.a)
PPC_USER_LIBGCC = $(shell $(CC) $(PPC_USER_ABI) -print-libgcc-file-name)
PPC_USER_LIBS = -L$(dir $(PPC_USER_LIBC)) -L$(dir $(PPC_USER_LIBGCC)) $(PPC_USER_NANO) -lc -lgcc
PPC_USER_FLOAT ?=
$(PPC_USER_OUT)/nlprobe.elf: private PPC_USER_FLOAT := -u _printf_float
PPC_GUARDED_LD = python3 sdk/link_guard.py --target $(SDK_TARGET) --ar $(LD:%-ld=%-ar) $(LD)
PPC_USER_LINK = $(PPC_GUARDED_LD) -m $(SDK_TARGET_ELF_EMULATION) --gc-sections -z noexecstack -T $(SDK_TARGET_APP_LINK) $(PPC_USER_FLOAT)
ifeq ($(IMAGE),powermac)
PPC_SND := $(PPC_USER_OUT)/snd
PPC_SND_LIB := $(PPC_SND)/libos32snd
PPC_SND_OBJ := \
	$(addprefix $(PPC_SND)/, \
	header.o \
	mix.o \
	render.o \
	pump.o \
	chip.o \
	midi.o \
	midi_host.o \
	divdi3.o)
PPC_SND_INTERNAL := sndl_mix_render sndl_mix_finish sndl_mix_played sndl_mix_position

$(PPC_USER_OUT)/libos32snd.shlib: $(PPC_SND_LIB).shlib
	cp $< $@

$(PPC_USER_OUT)/sndl_fault.o: userland/ppc/sndl_fault.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -MMD -MP -c $< -o $@

-include $(PPC_USER_OUT)/sndl_fault.d
all: $(PPC_USER_OUT)/libos32sndl.a $(PPC_SND_LIB).shlib

$(PPC_USER_OUT)/libos32sndl.a: $(PPC_USER_OUT)/sndl/stub.o
	@rm -f $@
	$(AR) rcsD $@ $<

$(PPC_USER_OUT)/sndl/stub.o: sdk/sndl/stub.c
$(PPC_SND)/divdi3.o: lib/divdi3.c
$(filter-out $(PPC_SND)/header.o $(PPC_SND)/divdi3.o,$(PPC_SND_OBJ)): $(PPC_SND)/%.o: userland/lib/snd/%.c
$(filter-out $(PPC_SND)/header.o,$(PPC_SND_OBJ)) $(PPC_USER_OUT)/sndl/stub.o: build/ppc-user.mk $(SDK_KAPI_HDR)
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -Isys/include -ffunction-sections -MMD -MP -c $(filter %.c,$^) -o $@

-include $(PPC_SND_OBJ:.o=.d) $(PPC_USER_OUT)/sndl/stub.d

$(PPC_SND)/header.o: userland/lib/snd/header_ppc.S userland/lib/snd/entries.inc sdk/os32x_hdr.py sdk/os32_generations.py build/ppc-user.mk
	@mkdir -p $(@D)
	python3 -B -c 'import sys; sys.path.insert(0,"sdk"); import os32x_hdr as h; print(".include \"$<\"\n.section .os32_generations,\"\",@progbits\n.long %d,%d,%d,%d" % (h.OS32X_HDR_VERSION,h.OS32_KAPI_ABI_GENERATION,h.OS32_MEMORY_LAYOUT_GENERATION,h.OS32_SHLIB_PROTOCOL))' > $(@D)/header-stamped.S
	$(CC) $(PPC_USER_MACHINE) -c $(@D)/header-stamped.S -o $@

$(PPC_SND)/%.elf $(PPC_SND)/%.inputs.json $(PPC_SND)/%.map &: $(PPC_SND_OBJ) $(PPC_USER_LIBC) sdk/link/ppc/shlib.ld sdk/link_guard.py sdk/allocator/check_link_target.py sdk/target_profile.py build/ppc-user.mk
	$(PPC_GUARDED_LD) -m elf32ppc --no-undefined --gc-sections -z noexecstack --defsym=__os32_sound_image=1 -T sdk/link/ppc/shlib.ld \
	    -Map=$(PPC_SND)/$*.map -o $(PPC_SND)/$*.elf $(addprefix -u ,$(PPC_SND_INTERNAL)) $(PPC_SND_OBJ) -L$(dir $(PPC_USER_LIBC)) -lc

$(PPC_SND_LIB).raw: $(PPC_SND_LIB).elf
	$(OBJCOPY) -O binary $< $@

$(PPC_SND_LIB).shlib: $(PPC_SND_LIB).raw $(PPC_SND_LIB).elf $(PPC_SND_LIB).inputs.json $(PPC_SND_LIB).map tools/mkshlib.py sdk/os32x_hdr.py sdk/os32_generations.py userland/lib/snd/entries.inc sdk/include/os32/os32_sndl_table.h
	python3 -B tools/mkshlib.py $< $@ --elf $(PPC_SND_LIB).elf --entries userland/lib/snd/entries.inc --target $(SDK_TARGET)
endif


$(PPC_USER_OUT)/syscalls.o: sdk/crt/syscalls.c sdk/allocator/nano_adapter.h userland/lib/rt/ls.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/help.o: sdk/crt/help.c sdk/include/os32/help.h $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json) &: sdk/allocator/build_nano_target.py sdk/allocator/nano_adapter.c sdk/allocator/nano_adapter.h sdk/allocator/nano_inputs.json tools/check_nano_inputs_target.py tools/check_nano_inputs.py $(PPC_USER_OUT)/syscalls.o
	python3 -B sdk/allocator/build_nano_target.py --cross-dir $(PPC_CROSS_DIR) $(@D) --crt $(PPC_USER_OUT)/syscalls.o

PPC_USER_APPS := \
	$(addprefix $(PPC_USER_OUT)/, \
	hello \
	fault \
	nest \
	outprobe \
	nlprobe \
	celltest \
	shmprobe \
	infoprob \
	pciprob \
	pathprob \
	dbprob \
	kcgprob \
	bootprob \
	fontprob \
	surfprob \
	sysiprob \
	verprob \
	portprob \
	rtcprob \
	loopprb \
	gfx2prob \
	dispprb \
	in2prob \
	mousprob \
	sfsprob \
	v89probe)

.PHONY: hello ppc-fault ppc-nest
hello: $(PPC_USER_OUT)/hello.bin
ppc-fault: $(PPC_USER_OUT)/fault.bin
ppc-nest: $(PPC_USER_OUT)/nest.bin

$(PPC_USER_OUT) $(addprefix $(PPC_USER_OUT)/,cmds system diag):
	mkdir -p $@

# Assembly has no C unit stamp; emit the same generation note alongside it.
$(PPC_USER_OUT)/crt0.o: sdk/crt/ppc/crt0.S sdk/os32x_hdr.py sdk/os32_generations.py | $(PPC_USER_OUT)
	python3 -B -c 'import sys; sys.path.insert(0,"sdk"); import os32x_hdr as h; print(".include \"sdk/crt/ppc/crt0.S\"\n.section .os32_generations,\"\",@progbits\n.long %d,%d,%d,%d" % (h.OS32X_HDR_VERSION,h.OS32_KAPI_ABI_GENERATION,h.OS32_MEMORY_LAYOUT_GENERATION,h.OS32_SHLIB_PROTOCOL))' > $(PPC_USER_OUT)/crt0-stamped.S
	$(CC) $(PPC_USER_MACHINE) -c $(PPC_USER_OUT)/crt0-stamped.S -o $@

PPC_USER_START_SRC ?= sdk/crt/ppc/start.c
$(PPC_USER_OUT)/crt0_c.o: $(PPC_USER_START_SRC) $(SDK_KAPI_HDR) sdk/include/os32/os32_kapi_generated.h sdk/include/os32/os32_unit_stamp.h | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/pathprob.o: lib/path.h
$(PPC_USER_OUT)/pciprob.o: sys/include/pci_dev_contract.h sys/include/pci_bind_contract.h
$(PPC_USER_OUT)/dispprb.o: sys/include/app_ids.h
$(PPC_USER_OUT)/dispprb.o $(PPC_USER_OUT)/gfx2prob.o: userland/ppc/display_probe_stats.h $(if $(KB_EXEC),$(KB_OUT)/config/source-date.flags)
$(PPC_USER_OUT)/dispprb.o $(PPC_USER_OUT)/gfx2prob.o: private PPC_USER_FLAGS += $(KB_MEASURE)
$(PPC_USER_OUT)/fontprob.o: sys/include/config.h

$(addsuffix .o,$(PPC_USER_APPS)): $(PPC_USER_OUT)/%.o: userland/ppc/%.c | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

PPC_GUIPROB := $(PPC_USER_OUT)/$(if $(filter 1,$(PPC_C_GUI)),c-gui/)guiprob
ifeq ($(IMAGE),powermac)
all: $(PPC_GUIPROB).bin
ifneq ($(PPC_USER_OUT),$(KB_SH_OUT))
KB_GENERATED_OWNERS += $(PPC_USER_OUT)/crt0-stamped.S|CPU固有実装|ppc
endif
KB_GENERATED_OWNERS += $(foreach dir,$(sort $(PPC_USER_OUT) $(KB_SH_OUT)),$(dir)/snd/header-stamped.S|共通実装|-)
endif
PPC_CLIENT_DIR := $(PPC_USER_OUT)/gui-client
PPC_CLIENT_LIB := $(PPC_CLIENT_DIR)/cargo/powerpc-os32-none/release/liblibos32gui.a
PPC_CLIENT_SRC := $(wildcard userland/lib/cfg/*.c userland/lib/host/*.c) lib/utf8.c
PPC_CLIENT_OBJ := $(addprefix $(PPC_CLIENT_DIR)/,$(PPC_CLIENT_SRC:.c=.o))

.PHONY: ppc-client-cargo
$(PPC_CLIENT_LIB): ppc-client-cargo
	cd userland/rust && PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p libos32gui --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_CLIENT_DIR)/cargo)

$(PPC_CLIENT_OBJ): $(PPC_CLIENT_DIR)/%.o: %.c build/ppc-user.mk
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -ffunction-sections -fdata-sections -I. -Iinclude -Isys/include -Iuserland/lib -Iuserland/lib/cfg -Iuserland/lib/host -c $< -o $@
-include $(PPC_CLIENT_OBJ:.o=.d)

# Build separately from product images and packages.
PPC_GUISH := $(PPC_USER_OUT)/gui-shlib
PPC_GUISH_IMAGE := $(PPC_GUISH)/libos32gui
PPC_GUISH_LIB := $(PPC_GUISH)/cargo/powerpc-os32-none/release/liblibos32gui.a

.PHONY: ppc-guish-cargo ppc-gui-shlib
ppc-gui-shlib: $(PPC_GUISH_IMAGE).shlib

$(PPC_GUISH_LIB): ppc-guish-cargo
	cd userland/rust && PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p libos32gui --features shlib --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_GUISH)/cargo)

$(PPC_GUISH)/context.o: userland/lib/gfx/v2/context.c build/ppc-user.mk
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -I. -Isys/include -DGX_SHLIB -MMD -MP -c $< -o $@
-include $(PPC_GUISH)/context.d

$(PPC_GUISH)/%.elf $(PPC_GUISH)/%.inputs.json $(PPC_GUISH)/%.map &: $(PPC_GUISH)/context.o $(PPC_GFX2) $(PPC_CLIENT_OBJ) $(PPC_GUISH_LIB) $(PPC_USER_LIBC) $(PPC_USER_LIBGCC) sdk/link/ppc/shlib.ld sdk/link_guard.py sdk/allocator/check_link_target.py sdk/target_profile.py build/ppc-user.mk
	$(PPC_GUARDED_LD) -m elf32ppc --no-undefined --gc-sections -z noexecstack -T sdk/link/ppc/shlib.ld -Map=$(PPC_GUISH)/$*.map -o $(PPC_GUISH)/$*.elf \
	  $(PPC_GUISH)/context.o --start-group $(PPC_GFX2) $(PPC_CLIENT_OBJ) $(PPC_GUISH_LIB) --end-group -L$(dir $(PPC_USER_LIBC)) -L$(dir $(PPC_USER_LIBGCC)) -lc -lgcc

$(PPC_GUISH_IMAGE).raw: $(PPC_GUISH_IMAGE).elf
	$(OBJCOPY) -O binary $< $@

$(PPC_GUISH_IMAGE).shlib: $(PPC_GUISH_IMAGE).raw $(PPC_GUISH_IMAGE).elf $(PPC_GUISH_IMAGE).inputs.json $(PPC_GUISH_IMAGE).map tools/mkshlib.py sdk/os32x_hdr.py sdk/os32_generations.py userland/rust/libos32gui/src/shlib.rs sdk/rust/os32api/src/gui/stub.rs
	python3 -B tools/mkshlib.py $< $@ --elf $(PPC_GUISH_IMAGE).elf --api 51 --target $(SDK_TARGET)

$(PPC_GUIPROB).elf: $(PPC_CLIENT_OBJ) $(PPC_CLIENT_LIB) $(PPC_GFX2)
$(PPC_GUIPROB).elf: private PPC_USER_LINK += -Map=$(@:.elf=.map)
$(PPC_GUIPROB).o $(addprefix $(PPC_USER_OUT)/,dispprb.o gfx2prob.o in2prob.o mousprob.o portprob.o system/gfxdiag.o mpegcs.o): userland/lib/rt/diag_wait.h
$(PPC_GUIPROB).o: userland/ppc/guiprob.c userland/ppc/guiprob_exclusive.h build/ppc-user.mk | $(PPC_USER_OUT)
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) $(if $(filter 1,$(PPC_C_GUI)),-DC_GUI_ACCEPT) -c $< -o $@

$(PPC_USER_OUT)/diag/in2_test.o: userland/diag/in2_test.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)/diag
	$(CC) $(PPC_USER_FLAGS) -Ilib -c $< -o $@

$(PPC_USER_OUT)/diag/in2_test.elf: $(PPC_CLIENT_DIR)/lib/utf8.o

# ISO 9660 level 1 uses the eight-character guest name snd2test.
$(PPC_USER_OUT)/snd2test.o: userland/diag/snd2_test.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/memstat.o: userland/diag/mem_stat_test.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/atadeny.o: userland/diag/ata_deny.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/learnprb.o: userland/diag/learn_probe.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(addprefix $(PPC_USER_OUT)/,gfx2ext.o gxlayer.o gxcur.o gxfull.o paldac.o): $(PPC_USER_OUT)/%.o: userland/diag/%.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/gxcur.elf: $(PPC_CLIENT_OBJ) $(PPC_CLIENT_LIB) $(PPC_GFX2)
$(addprefix $(PPC_USER_OUT)/, \
	dispprb.elf \
	gfx2prob.elf \
	surfprob.elf \
	v89probe.elf): $(PPC_GFX2)
$(PPC_USER_OUT)/paldac.elf $(PPC_USER_OUT)/gxfull.elf $(PPC_USER_OUT)/gfx2ext.elf $(PPC_USER_OUT)/gxlayer.elf: $(PPC_GFX2)

$(PPC_USER_OUT)/gfxdiag_legacy_nosys.o: userland/system/gfxdiag_legacy_nosys.c $(SDK_KAPI_HDR) sdk/include/os32/pc98_display_abi.h sdk/include/os32/os32_gfx2_draw.h | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

PPC_MPEG_APPS := $(addprefix $(PPC_USER_OUT)/,mpegcs mpegrs)
PPC_MPEG_CARGO := $(PPC_USER_OUT)/mpegrs-cargo
PPC_MPEG_LIB := $(PPC_MPEG_CARGO)/powerpc-os32-none/release/libmpegrs.a

.PHONY: gfxdiag-mpeg ppc-mpegrs-cargo
gfxdiag-mpeg: $(addsuffix .bin,$(PPC_MPEG_APPS))

$(PPC_USER_OUT)/mpegcs.o: userland/diag/mpegc.c userland/system/gfxdiag_mpeg.h $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/mpegcs.elf: $(PPC_GFX2)
$(addsuffix .elf,$(PPC_MPEG_APPS)): private PPC_USER_LINK += -Map=$(@:.elf=.map)

$(PPC_MPEG_LIB): ppc-mpegrs-cargo
	cd userland/rust && PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p mpegrs --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_MPEG_CARGO))

$(PPC_USER_OUT)/mpegrs.elf: $(PPC_USER_CRT) $(PPC_MPEG_LIB) $(PPC_GFX2) $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
	$(PPC_USER_LINK) -o $@ $(PPC_USER_CRT) $(PPC_MPEG_LIB) $(PPC_GFX2) $(PPC_USER_LIBS)

PPC_USER_APPS += $(PPC_USER_OUT)/mpegcs
PPC_USER_APPS += \
	$(PPC_USER_OUT)/gfx2ext \
	$(PPC_USER_OUT)/gxlayer \
	$(PPC_USER_OUT)/gxcur \
	$(PPC_USER_OUT)/gxfull \
	$(PPC_USER_OUT)/diag/in2_test \
	$(PPC_USER_OUT)/snd2test \
	$(PPC_GUIPROB) \
	$(PPC_USER_OUT)/memstat \
	$(PPC_USER_OUT)/atadeny \
	$(PPC_USER_OUT)/learnprb

PPC_RES_DIR := $(PPC_USER_OUT)/resident
PPC_MSG_OBJ := $(PPC_RES_DIR)/userland/lib/msg/os32_msg.o
ifeq ($(IMAGE),powermac)
PPC_HSYNC_OBJ := $(addprefix $(PPC_USER_OUT)/hsync/,lib/bootjson.o lib/corejson/core_json.o sys/kern/kstring_c.o)
APP_ODIR = $(PPC_USER_OUT)/$(notdir $(2))
define APP_RULE
$(APP_ODIR)/$(1).o: $(2)/$(1).c $$(APP_DEP_$(1).powermac) $$(SDK_KAPI_HDR) build/ppc-user.mk build/apps.mk | $(APP_ODIR)
	$$(CC) $$(PPC_USER_FLAGS) $$(APP_CF_$(1).powermac) -Iuserland/lib -Iuserland/lib/host -MMD -MP -c $$< -o $$@
$(APP_ODIR)/$(1).elf: $$(APP_IN_$(1).powermac)
PPC_USER_APPS += $(APP_ODIR)/$(1)
endef
$(foreach n,$(APP_NAMES),$(eval $(call APP_RULE,$(n),$(APP_DIR_$(n)))))

$(PPC_USER_OUT)/lz4_lib.o: lib/lz4.c
$(PPC_USER_OUT)/microtar.o: lib/microtar/microtar.c
PPC_CMD_LIBS := $(addprefix $(PPC_USER_OUT)/,lz4_lib.o microtar.o)
$(PPC_CMD_LIBS): $(SDK_KAPI_HDR) build/ppc-user.mk | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -Iuserland/lib -Iuserland/lib/host -MMD -MP -c $(filter %.c,$^) -o $@
-include $(PPC_CMD_LIBS:.o=.d)
$(PPC_USER_OUT)/lz4_lib.o: private PPC_USER_FLAGS += -Ilib -Isys/include -O0
$(PPC_USER_OUT)/microtar.o: private PPC_USER_FLAGS += -DMTAR_NO_STDIO -Ilib/microtar

$(PPC_USER_OUT)/hsync/lib/corejson/core_json.o: private PPC_USER_FLAGS += -DNDEBUG
$(PPC_HSYNC_OBJ): $(PPC_USER_OUT)/hsync/%.o: %.c $(SDK_KAPI_HDR) build/ppc-user.mk
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -Isys/kern -Isys/include -MMD -MP -c $< -o $@
-include $(PPC_HSYNC_OBJ:.o=.d)
endif

$(PPC_USER_OUT)/paldac.elf $(addsuffix .elf,$(PPC_USER_APPS)): $(PPC_USER_OUT)/%.elf: $(PPC_USER_CRT) $(PPC_USER_OUT)/%.o $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
	$(PPC_USER_LINK) -o $@ $(filter %.o,$^) $(filter $(PPC_CLIENT_LIB) $(PPC_GFX2) %/libos32sndl.a,$^) $(PPC_USER_LIBS)

ifeq ($(IMAGE),powermac)
UTIL_DEST := $(PPC_USER_OUT)/cmds
UTIL_CFLAGS = $(PPC_USER_FLAGS)
UTIL_CRT := $(PPC_USER_CRT)
UTIL_LINK = $(PPC_USER_LINK)
UTIL_LIBS = $(PPC_USER_LIBS)
include build/utils.mk
include build/fsck.mk
APP_DIR_fdisk := userland/cmds
UTIL_APPS += $(UTIL_DEST)/fdisk
FDISK_DIR := $(UTIL_OBJ)/fdisk
FDISK_SRC := lib/pdisk/partition_map.c sys/platform/powermac/fdisk_backend.c sys/platform/powermac/install_target.c userland/lib/msg/os32_msg_printf.c $(wildcard userland/cmds/fdisk/*.c)
FDISK_OBJ := $(addprefix $(FDISK_DIR)/,$(FDISK_SRC:.c=.o))
UTIL_OBJECTS += $(FDISK_OBJ)
$(FDISK_DIR)/sys/platform/%.o: private FDISK_FLAGS := -Isys/platform/powermac
$(FDISK_DIR)/lib/pdisk/partition_map.o: private FDISK_FLAGS += -include userland/cmds/fdisk/pdisk_compat.h
$(FDISK_OBJ): $(FDISK_DIR)/%.o: %.c build/ppc-user.mk build/out/gen/i18n/msg_inst.h build/out/gen/i18n/msg_fdisk.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(UTIL_CFLAGS) $(UTIL_FLAGS) -Ilib/pdisk -Iuserland/cmds/fdisk -Iuserland/cmds/fdisk/compat -Iuserland/lib -Ibuild/out/gen/i18n -Isys/include $(FDISK_FLAGS) -c $< -o $@
-include $(FDISK_OBJ:.o=.d)
$(UTIL_DEST)/fdisk.elf: $(FDISK_OBJ) $(UTIL_CRT) $(SDK_TARGET_APP_LINK) $(PPC_MSG_OBJ)
	$(UTIL_LINK) -o $@ $(UTIL_CRT) $(FDISK_OBJ) $(PPC_MSG_OBJ) $(UTIL_LIBS)
$(addsuffix .elf,$(UTIL_APPS)): $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
PPC_USER_APPS += $(UTIL_APPS)
endif
PPC_USER_APPS += $(PPC_USER_OUT)/mpegrs
$(PPC_USER_OUT)/paldac.raw $(addsuffix .raw,$(PPC_USER_APPS)): $(PPC_USER_OUT)/%.raw: $(PPC_USER_OUT)/%.elf
	$(OBJCOPY) -O binary $< $@

$(addsuffix .bin,$(PPC_MPEG_APPS)): $(PPC_USER_OUT)/%.bin: $(PPC_USER_OUT)/%.raw $(PPC_USER_OUT)/%.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/$*.elf --gfx

$(PPC_USER_OUT)/paldac.bin $(addsuffix .bin,$(filter-out $(PPC_MPEG_APPS),$(PPC_USER_APPS))): $(PPC_USER_OUT)/%.bin: $(PPC_USER_OUT)/%.raw $(PPC_USER_OUT)/%.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py build/app.conf
	@$(call APP_CONF_SH,$(APP_DIR_$(notdir $*))/$(notdir $*)); \
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/$*.elf $$_decl $(if $(filter paldac gxfull,$*),--gfx)

PPC_INST_DIR := $(PPC_USER_OUT)/installer
PPC_INST_SRC := \
	sys/platform/powermac/install_target.c \
	userland/system/inst_hdd.c \
	userland/system/inst_disk.c \
	userland/shell/hdprep_plan.c \
	sys/fs/ext2/ext2_layout.c
PPC_INST_COMMON := $(addprefix $(PPC_INST_DIR)/,$(PPC_INST_SRC:.c=.o))
PPC_INST_EXTRA := \
	userland/system/install.c \
	userland/system/cdinst.c \
	userland/lib/rt/pkg.c \
	userland/lib/rt/dbgserial.c
$(PPC_INST_DIR)/userland/system/install.o $(PPC_INST_DIR)/userland/lib/rt/pkg.o: private PPC_USER_FLAGS += -DOS32_VERIFY_INSTALLED_FILES
$(PPC_INST_COMMON) $(addprefix $(PPC_INST_DIR)/,$(PPC_INST_EXTRA:.c=.o)): $(PPC_INST_DIR)/%.o: %.c build/ppc-user.mk $(PPC_INST_MUT_FILE) $(MSG_HEADERS)
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -ffunction-sections -fdata-sections -Ibuild/out/gen/i18n -DOS32_FEATURE_IDE=1 -Iplatform/powermac -Isys/platform/powermac -I. -Iinclude -Isys/include -Isys/hal/time -Isys/hal/gfx -Isys/hal/input -Isys/platform/pc98 -Isys/hal/sound -Isys/arch/x86 -Iuserland/lib -Iuserland/lib/rt -Iuserland/system -c $(if $(filter $<,$(PPC_INST_MUT_SRC)),$(PPC_INST_MUT_FILE),$<) -o $@

$(PPC_USER_OUT)/install.elf: $(PPC_INST_DIR)/userland/system/install.o
$(PPC_USER_OUT)/cdinst.elf: $(PPC_INST_DIR)/userland/system/cdinst.o $(PPC_INST_DIR)/userland/lib/rt/pkg.o $(PPC_INST_DIR)/userland/lib/rt/dbgserial.o
$(addprefix $(PPC_USER_OUT)/,install.elf cdinst.elf): $(PPC_USER_CRT) $(PPC_INST_COMMON) $(PPC_MSG_OBJ) $(SDK_TARGET_APP_LINK) $(PPC_USER_NANO)
	$(PPC_USER_LINK) -o $@ $(filter %.o,$^) $(PPC_USER_LIBS)

$(addprefix $(PPC_USER_OUT)/,install.raw cdinst.raw): $(PPC_USER_OUT)/%.raw: $(PPC_USER_OUT)/%.elf
	$(OBJCOPY) -O binary $< $@

$(addprefix $(PPC_USER_OUT)/,install.bin cdinst.bin): $(PPC_USER_OUT)/%.bin: $(PPC_USER_OUT)/%.raw $(PPC_USER_OUT)/%.elf
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/$*.elf

-include $(wildcard $(PPC_INST_DIR)/*/*/*.d $(PPC_INST_DIR)/*/*/*/*.d)

# ISO 9660 level 1 root: bin names must be 8.3 (tools/mkroot_image.py). Acceptance-only target: no addition to PPC_USER_APPS or default ROOT_BINS.
$(PPC_USER_OUT)/fp_probe.o: userland/ppc/fp_probe_main.c | $(PPC_USER_OUT)
	$(CC) $(filter-out -mhard-float,$(PPC_USER_FLAGS)) -msoft-float -c $< -o $@

$(PPC_USER_OUT)/fp_probe_asm.o: userland/ppc/fp_probe.S sdk/os32x_hdr.py sdk/os32_generations.py | $(PPC_USER_OUT)
	python3 -B -c 'import sys; sys.path.insert(0,"sdk"); import os32x_hdr as h; print(".include \"userland/ppc/fp_probe.S\"\n.section .os32_generations,\"\",@progbits\n.long %d,%d,%d,%d" % (h.OS32X_HDR_VERSION,h.OS32_KAPI_ABI_GENERATION,h.OS32_MEMORY_LAYOUT_GENERATION,h.OS32_SHLIB_PROTOCOL))' > $(PPC_USER_OUT)/fp-probe-stamped.S
	$(CC) $(PPC_USER_MACHINE) -c $(PPC_USER_OUT)/fp-probe-stamped.S -o $@

$(PPC_USER_OUT)/fp_probe.elf: $(PPC_USER_CRT) $(PPC_USER_OUT)/fp_probe.o $(PPC_USER_OUT)/fp_probe_asm.o $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
	$(PPC_USER_LINK) -o $@ $(filter %.o,$^) $(PPC_USER_LIBS)

$(PPC_USER_OUT)/fp_probe.raw: $(PPC_USER_OUT)/fp_probe.elf
	$(OBJCOPY) -O binary $< $@

$(PPC_USER_OUT)/fp_probe.bin: $(PPC_USER_OUT)/fp_probe.raw $(PPC_USER_OUT)/fp_probe.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/fp_probe.elf

# The resident shell uses the fixed break backend and the complete command set.
PPC_SHELL_LIB_SRC := \
	$(wildcard userland/lib/save/*.c) \
	sys/dev/pci/pci_decode.c \
	sys/fs/pc98pt.c \
	userland/lib/filer/filer_draw.c \
	userland/lib/filer/filer_core.c
PPC_SHELL_PLATFORM_SRC := sys/platform/powermac/hd_drive.c
PPC_SHELL_PLATFORM_SRC += $(if $(filter 1,$(FEATURE_IDE)),sys/platform/powermac/install_target.c)
PPC_RES_SRC := $(SHELL_SRC) $(PPC_SHELL_LIB_SRC) \
	sdk/crt/syscalls.c sdk/allocator/nano_adapter.c $(PPC_SHELL_PLATFORM_SRC)
PPC_RES_OBJ := $(addprefix $(PPC_RES_DIR)/,$(PPC_RES_SRC:.c=.o))
$(PPC_RES_OBJ): $(PPC_RES_DIR)/%.o: %.c build/ppc-user.mk $(SDK_KAPI_HDR) $(PPC_SH_MUT_FILE) $(PPC_RES_MUT_FILE)
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -DOS32_CRT_RESIDENT -DOS32_FEATURE_IDE=$(FEATURE_IDE) -Iplatform/powermac -Isys/platform/powermac -I. -Iinclude -Isys/include -Isys/hal/time -Isys/hal/gfx -Isys/hal/input -Isys/platform/pc98 -Isys/hal/sound -Isys/arch/x86 -Iuserland/lib -Iuserland/shell -Iuserland/lib/filer -Iuserland/lib/gfx -Iuserland/lib/save -Idrivers -c $(if $(filter $<,$(PPC_RES_MUT_SRC)),$(PPC_RES_MUT_FILE),$(if $(filter $<,$(PPC_SH_MUT_SRC)),$(PPC_SH_MUT_FILE),$<)) -o $@

$(PPC_RES_DIR)/memmap_layout.h: sys/include/memmap.h tools/gen_memmap.py
	@mkdir -p $(@D)
	python3 -B tools/gen_memmap.py --layout-header $@

$(PPC_RES_DIR)/app_sys.ld: sdk/link/ppc/app_sys.ld $(PPC_RES_DIR)/memmap_layout.h
	$(CC) -E -P -x c -I$(@D) $< -o $@

.PHONY: shell
shell: $(PPC_USER_OUT)/shell.bin

$(PPC_USER_OUT)/shell.elf: $(PPC_MSG_OBJ) $(filter-out $(PPC_USER_OUT)/syscalls.o,$(PPC_USER_CRT)) $(PPC_RES_OBJ) $(PPC_RES_DIR)/app_sys.ld sdk/link_guard.py
	$(PPC_GUARDED_LD) -m $(SDK_TARGET_ELF_EMULATION) --no-undefined --gc-sections -z noexecstack -T $(PPC_RES_DIR)/app_sys.ld -Map=$(@:.elf=.map) -o $@ $(filter %.o,$^) -L$(dir $(PPC_USER_LIBC)) -L$(dir $(PPC_USER_LIBGCC)) -lc -lgcc

$(PPC_USER_OUT)/shell.raw: $(PPC_USER_OUT)/shell.elf
	$(OBJCOPY) -O binary $< $@

$(PPC_USER_OUT)/shell.bin: $(PPC_USER_OUT)/shell.raw $(PPC_USER_OUT)/shell.elf sdk/mkos32x.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/shell.elf --heap 0

# The acceptance GUI uses the same resident CRT and fixed heap as the C shell.
PPC_GUI_SRC := \
	userland/lib/msg/os32_msg.c \
	$(wildcard userland/lib/cfg/*.c) \
	lib/utf8.c
PPC_GUI_OBJ := $(addprefix $(PPC_RES_DIR)/,$(PPC_GUI_SRC:.c=.o))
$(PPC_GUI_OBJ): $(PPC_RES_DIR)/%.o: %.c build/ppc-user.mk $(SDK_KAPI_HDR)
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -ffunction-sections -fdata-sections -DOS32_CRT_RESIDENT -DOS32_GFX_PACKED_ONLY -I. -Iinclude -Isys/include -Isys/hal/time -Isys/hal/gfx -Isys/hal/input -Isys/platform/pc98 -Isys/hal/sound -Isys/arch/x86 -Iuserland/lib -Iuserland/lib/gfx -Iuserland/lib/cfg -Iuserland/lib/math -c $< -o $@

PPC_GUI_LIB := $(PPC_RES_DIR)/cargo/powerpc-os32-none/release/libgshell.a
.PHONY: ppc-gshell-cargo
PPC_GSHELL_DIR ?= userland/gshell
PPC_GUI_TRIAL ?= d-input
$(PPC_GUI_LIB): ppc-gshell-cargo
	cd $(PPC_GSHELL_DIR) && PPC_GUI_TRIAL="$(PPC_GUI_TRIAL)" PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release $(if $(filter 1,$(PPC_C_GUI)),--features c_gui_accept) $(if $(LANSTIM),--features lanstim) --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_RES_DIR)/cargo)

	@if ! test -f $(@D)/.c-gui-mode || [ "$$(cat $(@D)/.c-gui-mode)" != "[$(PPC_C_GUI) $(PPC_GUI_TRIAL) $(LANSTIM)]" ]; then \
		echo "[$(PPC_C_GUI) $(PPC_GUI_TRIAL) $(LANSTIM)]" > $(@D)/.c-gui-mode; touch "$@"; fi

$(PPC_USER_OUT)/gshell.elf: $(if $(LANSTIM),$(PPC_RES_DIR)/userland/shell/lanbench_session.o) $(PPC_RES_DIR)/userland/shell/bootcfg.o $(filter-out $(PPC_USER_OUT)/syscalls.o,$(PPC_USER_CRT)) $(PPC_RES_DIR)/sdk/crt/syscalls.o $(PPC_RES_DIR)/sdk/allocator/nano_adapter.o $(PPC_GUI_OBJ) $(PPC_GUI_LIB) $(PPC_GFX2) $(PPC_RES_DIR)/app_sys.ld
	$(PPC_GUARDED_LD) -m $(SDK_TARGET_ELF_EMULATION) --no-undefined --gc-sections -z noexecstack -T $(PPC_RES_DIR)/app_sys.ld -Map=$(@:.elf=.map) -o $@ $(filter %.o %.a,$^) -L$(dir $(PPC_USER_LIBC)) -L$(dir $(PPC_USER_LIBGCC)) -lc -lgcc

$(PPC_USER_OUT)/gshell.raw: $(PPC_USER_OUT)/gshell.elf
	$(OBJCOPY) -O binary $< $@

$(PPC_USER_OUT)/gshell.bin: $(PPC_USER_OUT)/gshell.raw $(PPC_USER_OUT)/gshell.elf sdk/mkos32x.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/gshell.elf --heap 0 --gfx

-include $(PPC_GUI_OBJ:.o=.d)
-include $(PPC_RES_OBJ:.o=.d)

# The shell uses a private profile and object tree, isolated from x86 artifacts.
PPC_SH_DIR := $(PPC_USER_OUT)/sh
PPC_SH_SRC := $(filter-out userland/shell/lanbench_session.c,$(SHELL_SRC))
PPC_SH_OBJ := $(patsubst userland/shell/%.c,$(PPC_SH_DIR)/shell/%.o,$(PPC_SH_SRC))
PPC_SH_LIB_OBJ := $(addprefix $(PPC_SH_DIR)/,$(patsubst %.c,%.o,$(PPC_SHELL_LIB_SRC) $(PPC_SHELL_PLATFORM_SRC)))
PPC_SH_OBJ += $(PPC_SH_LIB_OBJ)
$(PPC_SH_LIB_OBJ): $(PPC_SH_DIR)/%.o: %.c $(PPC_SH_PROFILE) userland/ppc/sh/profile.h
	@mkdir -p $(@D)
	$(CC) $(PPC_SH_FLAGS) -c $< -o $@

# Acceptance may rebuild only the USER UTF-8 adapter from a reverted source.
# Test copies keep USER mutations out of the product tree.
PPC_SH_MUT_SRC ?=
PPC_SH_MUT_FILE ?=
PPC_SH_RUNTIME_SRC ?= userland/ppc/sh/newlib_runtime.c
PPC_SH_RT := $(addprefix $(PPC_SH_DIR)/,runtime.o)
PPC_SH_PROFILE ?= userland/ppc/sh/profile.h
PPC_SH_FLAGS := -DOS32_FEATURE_IDE=$(FEATURE_IDE) -Iuserland/lib/save \
	-Iplatform/powermac \
	-Isys/platform/powermac \
	-include $(PPC_SH_PROFILE) \
	$(PPC_USER_FLAGS) \
	-I. \
	-Iinclude \
	-Isys/include \
	-Isys/hal/time \
	-Isys/hal/gfx \
	-Isys/hal/input \
	-Isys/platform/pc98 \
	-Isys/hal/sound \
	-Isys/arch/x86 \
	-Isdk/include \
	-Iuserland/lib \
	-Iuserland/shell \
	-Iuserland/lib/filer \
	-Iuserland/lib/gfx \
	-Idrivers

$(PPC_RES_DIR)/userland/shell/ui.o $(PPC_SH_DIR)/shell/ui.o: userland/lib/input/libos32input_policy.h userland/lib/input/libos32input_prompt.h sys/platform/powermac/platform_input_caps.h
$(PPC_RES_DIR)/userland/shell/main.o $(PPC_SH_DIR)/shell/main.o: userland/shell/sh_exec.inc userland/shell/sh_policy.inc userland/lib/input/libos32input_policy.h

.PHONY: sh
sh: $(PPC_USER_OUT)/sh.bin

PPC_RSH := rshell.o rshell_lan.o
$(addprefix $(PPC_RES_DIR)/userland/shell/,$(PPC_RSH)): private PPC_USER_FLAGS += $(if $(LANSTIM),-DLANSTIM)
$(addprefix $(PPC_RES_DIR)/userland/shell/,$(PPC_RSH)): $(KB_OUT)/config/input-measure.flags

# Discard installer-only code and its jump tables in shell and sh.
$(PPC_RES_DIR)/sys/platform/powermac/install_target.o $(PPC_SH_DIR)/sys/platform/powermac/install_target.o: $(MSG_HEADERS)
$(PPC_RES_DIR)/sys/platform/powermac/install_target.o: private PPC_USER_FLAGS += -ffunction-sections -fdata-sections -Ibuild/out/gen/i18n -Iuserland/lib
$(PPC_SH_DIR)/sys/platform/powermac/install_target.o: private PPC_SH_FLAGS += -ffunction-sections -fdata-sections -Ibuild/out/gen/i18n -Iuserland/lib

$(addprefix $(PPC_RES_DIR)/userland/shell/,$(SHELL_MSG_OBJ)) $(addprefix $(PPC_SH_DIR)/shell/,$(SHELL_MSG_OBJ)): $(MSG_HEADERS)
$(addprefix $(PPC_RES_DIR)/userland/shell/,$(SHELL_MSG_OBJ)): private PPC_USER_FLAGS += -Ibuild/out/gen/i18n
$(addprefix $(PPC_SH_DIR)/shell/,$(SHELL_MSG_OBJ)): private PPC_SH_FLAGS += -Ibuild/out/gen/i18n

$(PPC_SH_DIR)/shell/%.o: userland/shell/%.c $(PPC_SH_MUT_FILE) $(PPC_SH_PROFILE) userland/ppc/sh/profile.h
	@mkdir -p $(@D)
	$(CC) $(PPC_SH_FLAGS) -c $(if $(filter $<,$(PPC_SH_MUT_SRC)),$(PPC_SH_MUT_FILE),$<) -o $@

$(PPC_SH_DIR)/runtime.o: $(PPC_SH_RUNTIME_SRC) $(PPC_SH_PROFILE) userland/ppc/sh/profile.h
	@mkdir -p $(@D)
	$(CC) $(PPC_SH_FLAGS) -Iuserland/ppc/sh -c $< -o $@

$(PPC_USER_OUT)/sh.elf: $(PPC_MSG_OBJ) $(PPC_USER_CRT) $(PPC_SH_OBJ) $(PPC_SH_RT) $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
	$(PPC_USER_LINK) -o $@ $(filter %.o,$^) $(PPC_USER_LIBS)

$(PPC_USER_OUT)/sh.raw: $(PPC_USER_OUT)/sh.elf
	$(OBJCOPY) -O binary $< $@

$(PPC_USER_OUT)/sh.bin: $(PPC_USER_OUT)/sh.raw $(PPC_USER_OUT)/sh.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py build/apps.mk
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/sh.elf $(APP_MK_sh.powermac)

$(PPC_USER_OUT)/libos32gui.shlib: $(PPC_GUISH_IMAGE).shlib
	@cmp -s $< $@ || cp $< $@

PPC_GUI_CARGO := $(PPC_USER_OUT)/gui-apps
PPC_GUI_NAMES := filer edit_gui about t5a_display
.PHONY: ppc-gui-apps
ppc-gui-apps:
	cd userland/rust && PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release $(addprefix -p ,$(PPC_GUI_NAMES)) --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_GUI_CARGO))

define PPC_RUST_APP
PPC_GUI_BINS += $(PPC_USER_OUT)/$(2)/$(1).bin
$(PPC_GUI_CARGO)/powerpc-os32-none/release/lib$(1).a: ppc-gui-apps ;
$(PPC_USER_OUT)/$(2)/$(1).elf: $(PPC_USER_CRT) $(PPC_GUI_CARGO)/powerpc-os32-none/release/lib$(1).a $(PPC_MSG_OBJ) $(PPC_GFX2) $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json) build/ppc-user.mk
	@mkdir -p $$(@D)
	$$(PPC_USER_LINK) -o $$@ $$(PPC_USER_CRT) $(PPC_GUI_CARGO)/powerpc-os32-none/release/lib$(1).a $$(PPC_MSG_OBJ) $$(PPC_GFX2) $$(PPC_USER_LIBS)
$(PPC_USER_OUT)/$(2)/$(1).raw: $(PPC_USER_OUT)/$(2)/$(1).elf
	$$(OBJCOPY) -O binary $$< $$@
$(PPC_USER_OUT)/$(2)/$(1).bin: $(PPC_USER_OUT)/$(2)/$(1).raw $(PPC_USER_OUT)/$(2)/$(1).elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py build/app.conf build/apps.mk
	@$$(call APP_CONF_SH,userland/$(2)/$(1)); \
	python3 sdk/mkos32x.py $$< $$@ --target $$(SDK_TARGET) --elf $$(@:.bin=.elf) $$$$_decl
endef
$(foreach n,$(PPC_GUI_NAMES),$(eval $(call PPC_RUST_APP,$(n),$(if $(filter t5a_display,$(n)),diag,system))))

-include $(PPC_SH_OBJ:.o=.d) $(PPC_SH_RT:.o=.d)
-include $(PPC_USER_OUT)/paldac.d $(PPC_USER_OUT)/fp_probe.d $(PPC_USER_OUT)/fp_probe_asm.d
-include $(PPC_USER_CRT:.o=.d) $(addsuffix .d,$(PPC_USER_APPS))
# Flag/provider changes must rebuild old shell objects (notably stdout's ABI).
$(PPC_USER_CRT) $(addsuffix .o,$(PPC_USER_APPS)) $(PPC_SH_OBJ) $(PPC_SH_RT) $(PPC_USER_OUT)/fp_probe.o $(PPC_USER_OUT)/paldac.o $(PPC_USER_OUT)/fp_probe_asm.o: build/ppc-user.mk
endif
