# Stage C standalone command, linked with the selected USER CRT.
ifeq ($(SDK_TARGET_CALL_ABI),powerpc-sysv)
MUCOM_MSG = $(PPC_MSG_OBJ)
MUCOM_CPU := powerpc
MUCOM_DIR := $(PPC_USER_OUT)/mucom-build
MUCOM_CFLAGS := $(PPC_USER_FLAGS)
MUCOM_CRT := $(PPC_USER_CRT)
MUCOM_LINK = $(PPC_GUARDED_LD) -m $(SDK_TARGET_ELF_EMULATION) --gc-sections -T $(SDK_TARGET_APP_LINK)
MUCOM_LIBS = $(PPC_USER_LIBS)
MUCOM_EXTRA := $(PPC_USER_NANO)
# rustc_stamp.py runs powerpc-elf-ar/objcopy by name; the cross tools are not on the CI PATH.
MUCOM_PATH := PATH="$(PPC_CROSS_DIR)/bin:$$PATH"
else
MUCOM_MSG = $(LIBMSG_OBJ)
MUCOM_CPU := i686
MUCOM_DIR := $(BUILD_OUT)/mucom-build
MUCOM_CFLAGS := $(PROGRAM_FLAGS)
MUCOM_CRT := $(CRT0_OBJ)
MUCOM_LINK = $(LD) $(PROGRAM_LDFLAGS)
MUCOM_LIBS := -lc -lgcc
endif
MUCOM_TARGET := $(MUCOM_CPU)-os32-none
MUCOM_LIB := $(MUCOM_DIR)/$(MUCOM_TARGET)/release/libmucom88.a
$(MUCOM_LIB): $(wildcard lib/mucom88/src/*.rs lib/mucom88/*.dat) lib/mucom88/Cargo.toml lib/mucom88/Cargo.lock sdk/rust/$(MUCOM_TARGET).json rust-toolchain.toml sdk/rustc_stamp.py .cargo/config.toml build/mucom.mk
	$(MUCOM_PATH) OS32_SDK_TARGET=$(SDK_TARGET) OS32_PPC_RESIDENT=1 RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py RUSTFLAGS="-Crelocation-model=static $(if $(filter i686,$(MUCOM_CPU)),-Ctarget-cpu=i386)" cargo rustc --release --locked --features guest --manifest-path lib/mucom88/Cargo.toml --target-dir $(MUCOM_DIR) --target sdk/rust/$(MUCOM_TARGET).json --crate-type staticlib -Zjson-target-spec -Zbuild-std=core,compiler_builtins -Zbuild-std-features=compiler-builtins-mem

$(MUCOM_DIR)/compile.o: userland/cmds/mucom/compile.c userland/cmds/mucom/compile.h userland/cmds/mucom/voice17.dat lib/mucom88/mucom.h $(SDK_KAPI_HDR) $(MSG_HEADERS) userland/lib/msg/os32_msg.h build/mucom.mk | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(MUCOM_CFLAGS) -Iuserland/lib -Ibuild/out/gen/i18n -ffunction-sections -DMUCOM_COMMAND -c $< -o $@

$(MUCOM_DIR)/mucom.elf: $(MUCOM_CRT) $(MUCOM_DIR)/compile.o $(MUCOM_LIB) $(MUCOM_MSG) $(SDK_TARGET_APP_LINK) $(MUCOM_EXTRA)
	$(MUCOM_LINK) -o $@ $(MUCOM_CRT) $(MUCOM_DIR)/compile.o $(MUCOM_LIB) $(MUCOM_MSG) $(MUCOM_LIBS)

$(MUCOM_DIR)/mucom.bin: $(MUCOM_DIR)/mucom.elf sdk/mkos32x.py
	$(OBJCOPY) -O binary $< $(@:.bin=.raw)
	python3 sdk/mkos32x.py $(@:.bin=.raw) $@ --elf $< --api 105 --launcher --target $(SDK_TARGET)

.PHONY: mucom
mucom: $(MUCOM_DIR)/mucom.bin

$(MUCOM_DIR)/player_input.o: userland/cmds/mucom/compile.c userland/cmds/mucom/compile.h userland/cmds/mucom/voice17.dat lib/mucom88/mucom.h $(SDK_KAPI_HDR) $(MSG_HEADERS) userland/lib/msg/os32_msg.h build/mucom.mk | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(MUCOM_CFLAGS) -Iuserland/lib -Ibuild/out/gen/i18n -ffunction-sections -DMUCOM_COMMAND -DMUCOM_PLAYER -c $< -o $@

$(MUCOM_DIR)/play.o: userland/cmds/mucom/play.c userland/cmds/mucom/compile.h lib/mucom88/mucom.h sdk/include/os32/sndl.h $(SDK_KAPI_HDR) $(MSG_HEADERS) userland/lib/msg/os32_msg.h build/mucom.mk | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(MUCOM_CFLAGS) -Iuserland/lib -Ibuild/out/gen/i18n -ffunction-sections -DMUCOM_PLAYER -c $< -o $@

$(MUCOM_DIR)/mucomplay.elf: $(MUCOM_CRT) $(MUCOM_DIR)/play.o $(MUCOM_DIR)/player_input.o $(MUCOM_LIB) $(if $(filter powerpc,$(MUCOM_CPU)),$(PPC_USER_OUT),$(LIBDIR))/libos32sndl.a $(MUCOM_MSG) $(SDK_TARGET_APP_LINK) $(MUCOM_EXTRA)
	$(MUCOM_LINK) -o $@ $(filter-out $(MUCOM_EXTRA),$(filter %.o %.a,$^)) $(MUCOM_LIBS)

$(MUCOM_DIR)/mucomplay.bin: $(MUCOM_DIR)/mucomplay.elf sdk/mkos32x.py
	$(OBJCOPY) -O binary $< $(@:.bin=.raw)
	python3 sdk/mkos32x.py $(@:.bin=.raw) $@ --elf $< --api 105 --target $(SDK_TARGET)

ifeq ($(MUCOM_CPU),i686)
programs: mucom $(MUCOM_DIR)/mucomplay.bin
endif
