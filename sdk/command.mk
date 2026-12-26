# Build COMMANDS from individual C files with the selected distribution.
CROSS_DIR ?= /usr/local/cross
PPC_CROSS_DIR ?= /usr/local/cross-ppc
export CROSS_DIR PPC_CROSS_DIR

ifeq ($(OS32_TARGET),ppc-powermac)
prefix = $(PPC_CROSS_DIR)/bin/powerpc-elf-
abi = -mbig-endian -mno-altivec -msdata=none -mcpu=750 -mhard-float -mcall-sysv -mno-eabi -fno-common
link = -z noexecstack
extra = $(OS32_SDK)/crt/ppc/syscalls.o $(OS32_SDK)/crt/ppc/help.o
inputs = $(@D)/$*.o $(nano)
else ifeq ($(OS32_TARGET),x86-pc98)
prefix = $(CROSS_DIR)/bin/i386-elf-
abi = -march=i386 -mno-red-zone -fcommon -ffunction-sections -fdata-sections
link = -nostdlib --nmagic
inputs = $(nano) $(@D)/$*.o
else
$(error unsupported OS32_TARGET $(OS32_TARGET))
endif

bin = $(OS32_SDK)/bin
profile := $(shell python3 -B $(bin)/target_profile_cli.py --make-user --root $(OS32_SDK) --target $(OS32_TARGET))
ifneq ($(.SHELLSTATUS),0)
$(error SDK profile unavailable)
endif
comma := ,
sdk_value = $(subst $(comma), ,$(patsubst $(1)=%,%,$(filter $(1)=%,$(profile))))
cc = $(prefix)gcc -m32 $(abi)
nano = $(OS32_SDK)/lib/libos32nano.a
inc = $(OS32_SDK)/include

.PHONY: all FORCE
all: $(addprefix $(OUT)/,$(addsuffix .bin,$(COMMANDS)))

$(OUT)/%.bin: %.c FORCE
	@mkdir -p $(@D)
	$(cc) -std=gnu11 -Werror=implicit-function-declaration -Werror=implicit-int -Werror=vla -Werror=old-style-definition -ffreestanding -fno-pie -fno-stack-protector -nostdlib -fsigned-char \
	    -fno-short-enums -O2 -D__OS32_USERLAND__ \
	    -I$(inc) -I$(inc)/os32 -include $(inc)/os32/os32_unit_stamp.h -c $< -o $(@D)/$*.o
	python3 -B $(bin)/link_guard.py --target $(OS32_TARGET) --ar $(prefix)ar $(prefix)ld \
	    -m $(call sdk_value,SDK_TARGET_ELF_EMULATION) -T $(call sdk_value,SDK_TARGET_APP_LINK) \
	    $(link) --gc-sections -L$(dir $(shell $(cc) -print-file-name=libc.a)) \
	    -L$(dir $(shell $(cc) -print-libgcc-file-name)) -o $(@D)/$*.elf \
	    $(call sdk_value,SDK_TARGET_CRT_USER) $(extra) $(inputs) -lc -lgcc
	$(prefix)objcopy -O binary $(@D)/$*.elf $(@D)/$*.raw
	python3 -B $(bin)/mkos32x.py $(@D)/$*.raw $(@D)/$*.bin --target $(OS32_TARGET) --elf $(@D)/$*.elf
