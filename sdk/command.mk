# Build COMMANDS from individual C files with the selected distribution.
CROSS_DIR ?= /usr/local/cross
PPC_CROSS_DIR ?= /usr/local/cross-ppc
export CROSS_DIR PPC_CROSS_DIR

bin = $(OS32_SDK)/bin
sdk_rules = $(OS32_SDK)/command.mk $(bin)/target_profile.py
profile := $(shell python3 -B $(bin)/target_profile_cli.py --make --root $(OS32_SDK) --target $(OS32_TARGET))
ifneq ($(.SHELLSTATUS),0)
$(error SDK profile unavailable)
endif
comma := ,
sdk_value = $(subst $(comma), ,$(patsubst $(1)=%,%,$(filter $(1)=%,$(profile))))
prefix := $($(call sdk_value,SDK_TARGET_CROSS_DIR))/bin/$(call sdk_value,SDK_TARGET_PREFIX)
abi := $(call sdk_value,SDK_TARGET_CFLAGS)
link := $(call sdk_value,SDK_TARGET_LDFLAGS)
cc = $(prefix)gcc -m32 $(abi)
nano = $(OS32_SDK)/lib/libos32nano.a
mkos32x := $(addprefix $(bin)/,mkos32x.py os32x_hdr.py os32_generations.py)
inc = $(OS32_SDK)/include

.PHONY: all
all: $(addprefix $(OUT)/,$(addsuffix .bin,$(COMMANDS)))

ifneq ($(wildcard assets/i18n/en.po),)
messages := $(OUT)/gen/i18n/msg_common.h
$(messages): assets/i18n/en.po assets/i18n/ja.po $(OS32_SDK)/i18n/en.po $(OS32_SDK)/i18n/ja.po $(bin)/gen_messages.py
	python3 -B $(bin)/gen_messages.py --root . --common $(OS32_SDK)/i18n --out $(OUT)
	touch $@
endif

archives := $(addprefix $(OS32_SDK)/lib/,$(LIBS))
SHARED ?=
cmd_crt = $(call sdk_value,$(if $(filter $(1),$(SHARED)),SDK_TARGET_CRT_SHARED,SDK_TARGET_CRT_USER))
cmd_nano = $(if $(filter $(1),$(SHARED)),,$(nano))
group = --start-group $(1) $(call cmd_nano,$(2)) --end-group
objects = $(addprefix $(OUT)/,$(1).o $(IN_$(1):.c=.o))
apps := $(addprefix $(OUT)/,$(COMMANDS))
ifneq ($(strip $(RUST_APPS)),)
rust_apps := $(addprefix $(OUT)/,$(RUST_APPS))
all: $(addsuffix .bin,$(rust_apps))
rust_json := $(call sdk_value,SDK_TARGET_RUST)
rust_target := $(basename $(notdir $(rust_json)))
rust_lib := $(abspath $(OUT))/cargo/$(rust_target)/release
rust_libs := $(addprefix $(OS32_SDK)/lib/,libos32msg.a libos32gfx2.a)

.PHONY: rust-apps
rust-apps:
	ln -sfnT $(realpath $(OS32_SDK)) sdk
	ln -sfnT ../../sdk/rust/libos32gui_stub userland/rust/libos32gui_stub
	cd userland/rust && PATH="$(abspath $(dir $(prefix))):$$PATH" \
	    RUSTUP_TOOLCHAIN=$(shell sed -n 's/^channel = "\(.*\)"/\1/p' $(OS32_SDK)/rust/rust-toolchain.toml) \
	    OS32_SOURCE_ROOT=$(CURDIR) OS32_SDK_TARGET=$(OS32_TARGET) \
	    RUSTC_WRAPPER=$(abspath $(bin))/rustc_stamp.py \
	    cargo build --release $(addprefix -p ,$(RUST_APPS)) \
	    --target $(abspath $(rust_json)) --target-dir $(abspath $(OUT))/cargo \
	    -Z build-std=core,alloc,compiler_builtins -Z build-std-features=compiler-builtins-mem \
	    -Z json-target-spec -Z trim-paths --config 'profile.release.trim-paths="all"'

$(addprefix $(rust_lib)/lib,$(addsuffix .a,$(RUST_APPS))): rust-apps ;
$(addsuffix .elf,$(rust_apps)): $(OUT)/%.elf: $(rust_lib)/lib%.a $(sdk_rules) $(rust_libs) $(nano) $(call sdk_value,SDK_TARGET_CRT_USER) $(call sdk_value,SDK_TARGET_APP_LINK)
	python3 -B $(bin)/link_guard.py --target $(OS32_TARGET) --ar $(prefix)ar $(prefix)ld \
	    -m $(call sdk_value,SDK_TARGET_ELF_EMULATION) -T $(call sdk_value,SDK_TARGET_APP_LINK) \
	    $(link) --gc-sections \
	    -L$(dir $(shell $(cc) -print-file-name=libc.a)) -L$(dir $(shell $(cc) -print-libgcc-file-name)) \
	    -o $@ $(call sdk_value,SDK_TARGET_CRT_USER) $(call group,$< $(rust_libs)) -lc -lgcc
endif

objs := $(sort $(foreach name,$(COMMANDS),$(call objects,$(name))))
$(objs): $(OUT)/%.o: %.c Makefile $(sdk_rules) $(messages)
	@mkdir -p $(@D)
	$(cc) -std=gnu11 -Werror=implicit-function-declaration -Werror=implicit-int -Werror=vla -Werror=old-style-definition -ffreestanding -fno-pie -fno-stack-protector -nostdlib -fsigned-char \
	    -fno-short-enums -O2 -D__OS32_USERLAND__ \
	    -I$(inc) -I$(inc)/os32 -include $(inc)/os32/os32_unit_stamp.h $(if $(messages),-I$(dir $(messages))) \
	    $(CF_$(notdir $*)) -MMD -MP -c $< -o $@
-include $(objs:.o=.d)

$(foreach name,$(COMMANDS),$(eval $(OUT)/$(name).elf: $(call objects,$(name)) $(call cmd_crt,$(name)) $(call cmd_nano,$(name))))
$(addsuffix .elf,$(apps)): $(OUT)/%.elf: $(archives) $(sdk_rules) $(call sdk_value,SDK_TARGET_APP_LINK)
	python3 -B $(bin)/link_guard.py --target $(OS32_TARGET) --ar $(prefix)ar $(prefix)ld \
	    -m $(call sdk_value,SDK_TARGET_ELF_EMULATION) -T $(call sdk_value,SDK_TARGET_APP_LINK) \
	    $(link) --gc-sections -L$(dir $(shell $(cc) -print-file-name=libc.a)) \
	    -L$(dir $(shell $(cc) -print-libgcc-file-name)) -o $(@D)/$*.elf \
	    $(call cmd_crt,$*) $(call objects,$*) $(call group,$(archives),$*) -lc -lgcc

$(addsuffix .bin,$(apps) $(rust_apps)): $(OUT)/%.bin: $(OUT)/%.elf $(mkos32x)
	$(prefix)objcopy -O binary $(@D)/$*.elf $(@D)/$*.raw
	python3 -B $(bin)/mkos32x.py $(@D)/$*.raw $(@D)/$*.bin --target $(OS32_TARGET) --elf $(@D)/$*.elf $(MK_$*)
