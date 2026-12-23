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

$(PPC_USER_OUT)/sndl_test.o: userland/diag/sndl_test.c userland/diag/sndl_midi.inc $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -MMD -MP -c $< -o $@

$(PPC_USER_OUT)/sndl_fault.o: userland/ppc/sndl_fault.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -MMD -MP -c $< -o $@

-include $(PPC_USER_OUT)/sndl_test.d $(PPC_USER_OUT)/sndl_fault.d
$(PPC_USER_OUT)/sndl_test.elf: $(PPC_USER_CRT) $(addprefix $(PPC_USER_OUT)/,sndl_test.o sndl_fault.o libos32sndl.a) $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
	$(PPC_USER_LINK) -o $@ $(filter %.o %/libos32sndl.a,$^) $(PPC_USER_LIBS)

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
	$(PPC_GUARDED_LD) -m elf32ppc --no-undefined --gc-sections -z noexecstack -T sdk/link/ppc/shlib.ld \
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

$(PPC_USER_OUT):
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

$(PPC_GUIPROB).elf: $(PPC_CLIENT_OBJ) $(PPC_CLIENT_LIB) $(PPC_GFX2)
$(PPC_GUIPROB).elf: private PPC_USER_LINK += -Map=$(@:.elf=.map)
$(PPC_GUIPROB).o $(addprefix $(PPC_USER_OUT)/,dispprb.o gfx2prob.o in2prob.o mousprob.o portprob.o gfxdiag.o mpegcs.o): userland/lib/rt/diag_wait.h
$(PPC_GUIPROB).o: userland/ppc/guiprob.c userland/ppc/guiprob_exclusive.h build/ppc-user.mk | $(PPC_USER_OUT)
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) $(if $(filter 1,$(PPC_C_GUI)),-DC_GUI_ACCEPT) -c $< -o $@

# ISO 9660 level 1 uses the eight-character guest name snd2test.
$(PPC_USER_OUT)/snd2test.o: userland/diag/snd2_test.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/lanbench.o: userland/diag/lanbench.c userland/diag/lanbench_core.h lib/crc32_core.inc $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/memstat.o: userland/diag/mem_stat_test.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/atadeny.o: userland/diag/ata_deny.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/man.o: userland/cmds/man.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/df.o: userland/cmds/df.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -MMD -MP -c $< -o $@
-include $(PPC_USER_OUT)/df.d

$(PPC_USER_OUT)/ime.o: userland/cmds/ime.c userland/cmds/ime_info.inc $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/fep_meta_test.o: userland/diag/fep_meta_test.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -Iuserland/lib -c $< -o $@

$(PPC_USER_OUT)/osriview.o: userland/cmds/osriview.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/imgconv.o: userland/cmds/imgconv.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -Iuserland/lib/host -c $< -o $@
$(PPC_USER_OUT)/imgconv.elf: $(PPC_CLIENT_OBJ)

$(PPC_USER_OUT)/imgview.o: userland/cmds/imgview.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -Iuserland/lib/host -c $< -o $@
$(PPC_USER_OUT)/imgview.elf: $(PPC_CLIENT_OBJ) $(PPC_GFX2)

$(PPC_USER_OUT)/learnprb.o: userland/diag/learn_probe.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(addprefix $(PPC_USER_OUT)/,gfx2ext.o gxlayer.o gxcur.o gxfull.o paldac.o pcm_test.o pcm_play.o): $(PPC_USER_OUT)/%.o: userland/diag/%.c $(SDK_KAPI_HDR) | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/gxcur.elf: $(PPC_CLIENT_OBJ) $(PPC_CLIENT_LIB) $(PPC_GFX2)
$(addprefix $(PPC_USER_OUT)/, \
	dispprb.elf \
	gfx2prob.elf \
	surfprob.elf \
	v89probe.elf): $(PPC_GFX2)
$(PPC_USER_OUT)/paldac.elf $(PPC_USER_OUT)/gxfull.elf $(PPC_USER_OUT)/gfx2ext.elf $(PPC_USER_OUT)/gxlayer.elf: $(PPC_GFX2)

$(PPC_USER_OUT)/gfxmodes.o: userland/system/gfxmodes.c userland/lib/rt/diag_wait.h $(SDK_KAPI_HDR) sdk/include/os32/os32_gfx2_draw.h | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/gfxmodes.elf: $(PPC_GFX2)

$(PPC_USER_OUT)/gfxdiag.o: userland/system/gfxdiag.c userland/system/gfxdiag_mpeg.h $(SDK_KAPI_HDR) \
        sdk/include/os32/os32_gfx2_video.h sdk/include/os32/os32_gfx2_mpeg.h | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/gfxdiag_legacy_nosys.o: userland/system/gfxdiag_legacy_nosys.c $(SDK_KAPI_HDR) sdk/include/os32/pc98_display_abi.h sdk/include/os32/os32_gfx2_draw.h | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -c $< -o $@

$(PPC_USER_OUT)/gfxdiag.elf: $(PPC_USER_OUT)/gfxdiag_legacy_nosys.o $(PPC_GFX2)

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
	$(PPC_USER_OUT)/gfxmodes \
	$(PPC_USER_OUT)/gfxdiag \
	$(PPC_USER_OUT)/gfx2ext \
	$(PPC_USER_OUT)/gxlayer \
	$(PPC_USER_OUT)/gxcur \
	$(PPC_USER_OUT)/gxfull \
	$(PPC_USER_OUT)/imgconv \
	$(PPC_USER_OUT)/imgview \
	$(PPC_USER_OUT)/df $(PPC_USER_OUT)/ime $(PPC_USER_OUT)/man $(PPC_USER_OUT)/fep_meta_test \
	$(PPC_USER_OUT)/osriview \
	$(PPC_USER_OUT)/snd2test \
	$(PPC_GUIPROB) \
	$(addprefix $(PPC_USER_OUT)/,pcm_test pcm_play) \
	$(PPC_USER_OUT)/lanbench \
	$(PPC_USER_OUT)/memstat \
	$(PPC_USER_OUT)/atadeny \
	$(PPC_USER_OUT)/learnprb
ifeq ($(IMAGE),powermac)
PPC_CMDS := $(addprefix $(PPC_USER_OUT)/,$(filter-out sh,$(PPC_CMD_NAMES)))
PPC_USER_APPS += $(PPC_CMDS)
$(addsuffix .o,$(filter-out $(PPC_USER_OUT)/lz4,$(PPC_CMDS))): $(PPC_USER_OUT)/%.o: userland/cmds/%.c
$(PPC_USER_OUT)/lz4.o: userland/system/lz4.c
$(PPC_USER_OUT)/lz4_lib.o: lib/lz4.c
$(PPC_USER_OUT)/microtar.o: lib/microtar/microtar.c
PPC_CMD_LIBS := $(addprefix $(PPC_USER_OUT)/,lz4_lib.o microtar.o)
$(addsuffix .o,$(PPC_CMDS)) $(PPC_CMD_LIBS): $(SDK_KAPI_HDR) build/ppc-user.mk | $(PPC_USER_OUT)
	$(CC) $(PPC_USER_FLAGS) -Iuserland/lib -Iuserland/lib/host -MMD -MP -c $(filter %.c,$^) -o $@
-include $(PPC_CMD_LIBS:.o=.d)
$(PPC_USER_OUT)/lz4.o $(PPC_USER_OUT)/lz4_lib.o: private PPC_USER_FLAGS += -Ilib -Isys/include -O0
$(PPC_USER_OUT)/lz4.elf: $(PPC_USER_OUT)/lz4_lib.o
$(PPC_USER_OUT)/tar.o $(PPC_USER_OUT)/microtar.o: private PPC_USER_FLAGS += -DMTAR_NO_STDIO -Ilib/microtar
$(PPC_USER_OUT)/tar.elf: $(PPC_USER_OUT)/microtar.o
$(PPC_USER_OUT)/cfg.o: $(MSG_HEADERS)
$(PPC_USER_OUT)/cfg.o: private PPC_USER_FLAGS += -Ibuild/out/gen/i18n
$(PPC_USER_OUT)/cfg.elf: $(filter $(PPC_CLIENT_DIR)/userland/lib/cfg/%,$(PPC_CLIENT_OBJ))
$(addprefix $(PPC_USER_OUT)/,hclip.elf hdate.elf lpr.elf wget.elf): $(filter $(PPC_CLIENT_DIR)/userland/lib/host/%,$(PPC_CLIENT_OBJ))
endif

$(PPC_USER_OUT)/paldac.elf $(addsuffix .elf,$(PPC_USER_APPS)): $(PPC_USER_OUT)/%.elf: $(PPC_USER_CRT) $(PPC_USER_OUT)/%.o $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
	$(PPC_USER_LINK) -o $@ $(filter %.o,$^) $(filter $(PPC_CLIENT_LIB) $(PPC_GFX2),$^) $(PPC_USER_LIBS)

ifeq ($(IMAGE),powermac)
UTIL_DEST := $(PPC_USER_OUT)
UTIL_CFLAGS = $(PPC_USER_FLAGS)
UTIL_CRT := $(PPC_USER_CRT)
UTIL_LINK = $(PPC_USER_LINK)
UTIL_LIBS = $(PPC_USER_LIBS)
include build/utils.mk
$(addsuffix .elf,$(UTIL_APPS)): $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
PPC_USER_APPS += $(UTIL_APPS)
PPC_USER_APPS += $(PPC_USER_OUT)/sndl_test
endif
PPC_USER_APPS += $(PPC_USER_OUT)/mpegrs
$(PPC_USER_OUT)/paldac.raw $(addsuffix .raw,$(PPC_USER_APPS)): $(PPC_USER_OUT)/%.raw: $(PPC_USER_OUT)/%.elf
	$(OBJCOPY) -O binary $< $@

$(PPC_USER_OUT)/gfxmodes.bin: $(PPC_USER_OUT)/gfxmodes.raw $(PPC_USER_OUT)/gfxmodes.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/gfxmodes.elf --gfx

$(PPC_USER_OUT)/gfxdiag.bin: $(PPC_USER_OUT)/gfxdiag.raw $(PPC_USER_OUT)/gfxdiag.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/gfxdiag.elf --gfx

$(addsuffix .bin,$(PPC_MPEG_APPS)): $(PPC_USER_OUT)/%.bin: $(PPC_USER_OUT)/%.raw $(PPC_USER_OUT)/%.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/$*.elf --gfx

$(PPC_USER_OUT)/paldac.bin $(addsuffix .bin,$(filter-out $(PPC_USER_OUT)/gfxdiag $(PPC_USER_OUT)/gfxmodes $(PPC_MPEG_APPS),$(PPC_USER_APPS))): $(PPC_USER_OUT)/%.bin: $(PPC_USER_OUT)/%.raw $(PPC_USER_OUT)/%.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/$*.elf $(if $(filter paldac gxfull osriview imgview,$*),--gfx) $(if $(filter osriview,$*),--cui-only)

$(PPC_USER_OUT)/osriview.bin: build/ppc-user.mk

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
$(PPC_INST_COMMON) $(addprefix $(PPC_INST_DIR)/,$(PPC_INST_EXTRA:.c=.o)): $(PPC_INST_DIR)/%.o: %.c build/ppc-user.mk $(PPC_INST_MUT_FILE)
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -DOS32_FEATURE_IDE=1 -Iplatform/powermac -Isys/platform/powermac -I. -Iinclude -Isys/include -Isys/hal/time -Isys/hal/gfx -Isys/hal/input -Isys/platform/pc98 -Isys/hal/sound -Isys/arch/x86 -Iuserland/lib -Iuserland/lib/rt -Iuserland/system -c $(if $(filter $<,$(PPC_INST_MUT_SRC)),$(PPC_INST_MUT_FILE),$<) -o $@

$(PPC_USER_OUT)/install.elf: $(PPC_INST_DIR)/userland/system/install.o
$(PPC_USER_OUT)/cdinst.elf: $(PPC_INST_DIR)/userland/system/cdinst.o $(PPC_INST_DIR)/userland/lib/rt/pkg.o $(PPC_INST_DIR)/userland/lib/rt/dbgserial.o
$(addprefix $(PPC_USER_OUT)/,install.elf cdinst.elf): $(PPC_USER_CRT) $(PPC_INST_COMMON) $(SDK_TARGET_APP_LINK) $(PPC_USER_NANO)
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
PPC_RES_DIR := $(PPC_USER_OUT)/resident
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

PPC_MSG_OBJ := $(PPC_RES_DIR)/userland/lib/msg/os32_msg.o
$(PPC_USER_OUT)/cfg.elf: $(PPC_MSG_OBJ)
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

$(PPC_USER_OUT)/sh.bin: $(PPC_USER_OUT)/sh.raw $(PPC_USER_OUT)/sh.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/sh.elf --stack 65536 --heap 131072

# C-GUI 受入用。通常の sh.bin には起動権限を付けない。
PPC_TERM_DIR := $(PPC_USER_OUT)/c-gui
PPC_TERM_LIB := $(PPC_TERM_DIR)/cargo/powerpc-os32-none/release/libt5a_display.a
.PHONY: ppc-term-cargo
$(PPC_TERM_LIB): ppc-term-cargo
	cd userland/rust && PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_PPC_RESIDENT=1 OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p t5a_display --target ../../sdk/rust/powerpc-os32-none.json --target-dir $(abspath $(PPC_TERM_DIR)/cargo)

$(PPC_TERM_DIR)/term.elf: $(PPC_USER_CRT) $(PPC_TERM_LIB) $(PPC_GFX2) $(SDK_TARGET_APP_LINK) sdk/link_guard.py sdk/allocator/check_link_target.py $(PPC_USER_NANO) $(PPC_USER_NANO:.a=.json)
	$(PPC_USER_LINK) -o $@ $(PPC_USER_CRT) $(PPC_TERM_LIB) $(PPC_GFX2) $(PPC_USER_LIBS)

$(PPC_TERM_DIR)/term.raw: $(PPC_TERM_DIR)/term.elf
	$(OBJCOPY) -O binary $< $@

$(PPC_TERM_DIR)/term.bin: $(PPC_TERM_DIR)/term.raw $(PPC_TERM_DIR)/term.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_TERM_DIR)/term.elf --launcher

$(PPC_TERM_DIR)/sh.bin: $(PPC_USER_OUT)/sh.raw $(PPC_USER_OUT)/sh.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py
	@mkdir -p $(@D)
	python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PPC_USER_OUT)/sh.elf --stack 65536 --heap 131072 --launcher

-include $(PPC_SH_OBJ:.o=.d) $(PPC_SH_RT:.o=.d)
-include $(PPC_USER_OUT)/paldac.d $(PPC_USER_OUT)/fp_probe.d $(PPC_USER_OUT)/fp_probe_asm.d
-include $(PPC_USER_CRT:.o=.d) $(addsuffix .d,$(PPC_USER_APPS))
# Flag/provider changes must rebuild old shell objects (notably stdout's ABI).
$(PPC_USER_CRT) $(addsuffix .o,$(PPC_USER_APPS)) $(PPC_SH_OBJ) $(PPC_SH_RT) $(PPC_USER_OUT)/fp_probe.o $(PPC_USER_OUT)/paldac.o $(PPC_USER_OUT)/fp_probe_asm.o: build/ppc-user.mk
endif
