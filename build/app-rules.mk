# 共通の USER CRT。常駐用の syscalls と nano_adapter はシェル側で組む。
APP_RULES := build/shell.mk build/app-rules.mk build/apps.mk $(if $(PPC_USER_OUT),build/ppc-user.mk,build/programs.mk) $(PROFILE_MAKEFILES)
define APP_CRT_RULE
$(APP_CRT_DIR)/$(1).o: $(2) $(SDK_KAPI_HDR) $(APP_RULES) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $$(@D)
	$$(CC) $$(APP_CFLAGS_BASE) -c $$< -o $$@
endef
$(eval $(call APP_CRT_RULE,syscalls,sdk/crt/syscalls.c $(CRT_SYSCALLS_DEPS) userland/lib/rt/ls.c sdk/include/os32/ls.h))
cmd_dir := $(if $(PPC_USER_OUT),$(PPC_USER_OUT),$(BUILD_OUT))/cmd-shlib
$(APP_CRT_DIR)/shared.o: private APP_CFLAGS_BASE += -I$(cmd_dir)
$(eval $(call APP_CRT_RULE,shared,sdk/crt/shared.c $(cmd_dir)/cmd_imports.h))
$(eval $(call APP_CRT_RULE,makebuf,sdk/crt/makebuf.c))
$(eval $(call APP_CRT_RULE,help,sdk/crt/help.c sdk/include/os32/help.h))
$(eval $(call APP_CRT_RULE,crt0_c,$(APP_START) sdk/include/os32/help.h sdk/include/os32/os32_kapi_generated.h sdk/include/os32/os32_unit_stamp.h))

ifeq ($(ARCH),ppc)
$(APP_CRT_DIR)/crt0.o: $(APP_CRT0) sdk/os32x_hdr.py sdk/os32_generations.py | $(APP_CRT_DIR)
	python3 -B -c 'import sys; sys.path.insert(0,"sdk"); import os32x_hdr as h; print(".include \"$<\"\n.section .os32_generations,\"\",@progbits\n.long %d,%d,%d,%d" % (h.OS32X_HDR_VERSION,h.OS32_KAPI_ABI_GENERATION,h.OS32_MEMORY_LAYOUT_GENERATION,h.OS32_SHLIB_PROTOCOL))' > $(APP_CRT_DIR)/crt0-stamped.S
	$(CC) $(PPC_USER_MACHINE) -c $(APP_CRT_DIR)/crt0-stamped.S -o $@
else
$(APP_CRT_DIR)/crt0.o: $(APP_CRT0)
	$(AS) -f elf32 $< -o $@
endif
NANO_BUILD := sdk/allocator/build_nano.py
$(NANO_LIB) $(NANO_LIB:.a=.json) &: $(CRT_SYSCALLS_DEPS) $(NANO_BUILD) $(NANO_LIBC) sdk/allocator/check_link.py sdk/target_profile.py sdk/allocator/nano_inputs.json tools/check_nano_inputs.py $(APP_CRT_DIR)/syscalls.o $(SDK_KAPI_HDR)
	python3 -B $(NANO_BUILD) --target $(SDK_TARGET) --cross-dir $($(SDK_TARGET_CROSS_DIR)) $(NANO_DIR) --crt $(APP_CRT_DIR)/syscalls.o
ifeq ($(ARCH),x86)
	cp $(LIBDIR)/nano/libos32nano.a $(LIBDIR)/nano/libos32nano.json $(LIBDIR)/
endif

$(APP_OUT)/lib/rt/out.o: userland/lib/rt/out.c userland/lib/rt/out.h $(SDK_KAPI_HDR) $(APP_RULES) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(APP_CFLAGS_BASE) -c $< -o $@
-include $(APP_OUT)/lib/rt/out.d

$(SNDL_FAULT): userland/$(ARCH)/sndl_fault.c $(SDK_KAPI_HDR) $(APP_RULES) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(APP_CFLAGS_BASE) -c $< -o $@
$(GFX_LEGACY): userland/system/$(notdir $(GFX_LEGACY:.o=.c)) $(SDK_KAPI_HDR) $(APP_RULES) sdk/include/os32/pc98_display_abi.h userland/lib/rt/diag_wait.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(APP_CFLAGS_BASE) -c $< -o $@
-include $(SNDL_FAULT:.o=.d) $(GFX_LEGACY:.o=.d)

# 入口と出力先を分ける。PowerMac の探針と通常の診断には同名のものがある。
app_path = $(APP_OUT)/$(patsubst userland/%,%,$(APP_DIR_$(1)))/$(1)

APP_LINK_INPUTS = $(SDK_TARGET_APP_LINK) $(APP_CRT) $(APP_LINK_DEPS)
define APP_ELF
$(2).elf: $(3) $$(APP_IN_$(1)) $$(APP_GRP_$(1)) $$(APP_LINK_INPUTS)
	$$(APP_LINK) $$(APP_LD_$(1)) -o $$@ $$(APP_CRT) $(3) $$(APP_IN_$(1)) \
		$$(if $$(strip $$(APP_GRP_$(1))),--start-group $$(APP_GRP_$(1)) --end-group) $$(APP_LIBS)
endef

define APP_RULE
$(2).o: $(3).c $$(APP_DEP_$(1)) $$(SDK_KAPI_HDR) $(APP_RULES) | $$(ABI_CONTRACT_ORDER)
	@mkdir -p $$(@D)
	$$(CC) $$(APP_CFLAGS_BASE) $$(APP_CF_$(1)) -c $$< -o $$@
$(call APP_ELF,$(1),$(2),$(2).o)
endef
APP_DIAG := $(filter-out $(APPS_diag) $(DIAG_EXCLUDE),$(DIAG_C)) $(DIAG_MAIN) h2_stack512
APP_C := $(APP_DIAG) $(APP_NAMES)
$(foreach n,$(APP_C),$(eval $(call APP_RULE,$(n),$(call app_path,$(n)),$(APP_DIR_$(n))/$(or $(APP_SRC_$(n)),$(n)))))
APP_BINS := $(foreach n,$(APP_C),$(call app_path,$(n)).bin)
$(addprefix $(APP_OUT)/diag/,gfx200_test.o gfx_demo200.o gxcur.o gxfull.o in2_test.o) $(addprefix $(APP_OUT)/system/,gfxmodes.o gfxdiag.o): userland/lib/rt/diag_wait.h

ifeq ($(ARCH),ppc)
$(foreach path,$(PPC_USER_APPS),$(eval $(call APP_RULE,$(notdir $(path)),$(path),userland/ppc/$(notdir $(path)))))
$(APP_OUT)/fp_probe.o: private APP_CFLAGS_BASE := $(filter-out -mhard-float,$(APP_CFLAGS_BASE)) -msoft-float
APP_IN_fp_probe := $(APP_OUT)/fp_probe_asm.o
$(eval $(call APP_RULE,fp_probe,$(APP_OUT)/fp_probe,userland/ppc/fp_probe_main))
-include $(APP_BINS:.bin=.d)
.SECONDARY: $(addsuffix .raw,$(PPC_USER_APPS)) $(APP_BINS:.bin=.raw)
else
.PHONY: $(DIAG_LINK) $(DIAG_MAIN)
$(foreach n,$(DIAG_LINK) $(DIAG_MAIN),$(eval $(n): $(call app_path,$(n)).bin))
endif

include build/utils.mk
util_objects = $(addprefix $(UTIL_OBJ)/$(1)/,$(APP_SRCS_$(1):.c=.o))
define APP_MULTI_RULE
$(util_objects): $(UTIL_OBJ)/$(1)/%.o: %.c $(APP_RULES) build/utils.mk $$(APP_DEP_$(1)) | $$(ABI_CONTRACT_ORDER)
	@mkdir -p $$(@D)
	$$(CC) $$(APP_INC_$(1)) $$(APP_CFLAGS_BASE) -Os $$(APP_CF_$(1)) $$(UTIL_FLAGS) -c $$< -o $$@
$(call APP_ELF,$(1),$(APP_OUT)/cmds/$(1),$(util_objects))
endef
$(foreach n,$(APP_MULTI),$(eval $(call APP_MULTI_RULE,$(n))))
UTIL_OBJECTS := $(foreach n,$(APP_MULTI),$(call util_objects,$(n)))
-include $(UTIL_OBJECTS:.o=.d)
APP_BINS += $(addprefix $(APP_OUT)/cmds/,$(addsuffix .bin,$(APP_MULTI)))

RUST_PROGRAMS_DIR = userland/rust
# target の spec の名前は SDK の profile が持つ (sdk/target_profile.py の rust)。
RUST_TARGET_JSON = $(basename $(notdir $(SDK_TARGET_RUST)))
RUST_TARGET_DIR = $(APP_CARGO)/$(RUST_TARGET_JSON)/release
RUST_KAPI_RS = sdk/rust/os32api/src/kapi_generated.rs

# Rustバインディング自動再生成 (kapi.json変更時)
$(RUST_KAPI_RS): sdk/kapi.json sdk/kapi_rust_gen.py
	python3 sdk/kapi_rust_gen.py

.PHONY: app-cargo
define RUST_APP
$(RUST_TARGET_DIR)/lib$(1).a: app-cargo $(RUST_KAPI_RS)
	cd $(RUST_PROGRAMS_DIR) && $$(APP_CARGO_ENV) OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p $(1) $$(RUST_FLAGS_$(1)) $$(call APP_CARGO_FLAGS,$$(APP_CARGO))
$(2)/$(1).elf: $(RUST_TARGET_DIR)/lib$(1).a $$(RUST_LIB_$(1)) $$(APP_LINK_INPUTS) $(APP_RULES)
	@mkdir -p $$(@D)
	$$(APP_LINK) --allow-multiple-definition -o $$@ $$(APP_CRT) --start-group $$(RUST_LIB_$(1)) $(RUST_TARGET_DIR)/lib$(1).a --end-group $$(APP_LIBS)
.PHONY: $(1)_rust
$(1)_rust: $(2)/$(1).bin
RUST_BINS += $(2)/$(1).bin
endef
$(foreach n,$(RUST_TESTS),$(eval $(call RUST_APP,$(n),$(APP_OUT)/diag$(if $(filter $(n),$(RUST_ARCH_TESTS)),/$(ARCH)))))

include build/shell.mk

# $* は出力先からの相対名。install と cdinst の設定は両機種とも system にある。
define APP_BIN_RULE
$(1)/%.raw: $(1)/%.elf
	$$(OBJCOPY) -O binary $$< $$@

$(1)/%.bin: $(1)/%.raw $(1)/%.elf sdk/mkos32x.py sdk/os32x_hdr.py sdk/os32_generations.py build/app.conf $(APP_RULES)
	$$(APP_BIN)
endef
define APP_BIN
@$(call APP_CONF_SH,userland/$(if $(filter install cdinst,$*),system/)$*); \
_opts=""; if [ "$$_heap" != "0" ]; then _opts="--heap $$_heap"; fi; \
python3 sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(@:.bin=.elf) --api $(or $(APP_API_$(notdir $*)),$$_api) $$_opts $$_decl $(APP_MK_$(notdir $*))
endef
$(foreach dir,$(sort $(APP_OUT) $(RESIDENT_OUT)),$(eval $(call APP_BIN_RULE,$(dir))))

unicode_bin: $(APP_UNICODE)

tools/gen_unicode: tools/gen_unicode.c lib/unicode_jis_table.h sys/kern/console/unicode_file.h sys/include/endian_le.h sys/include/types.h sys/include/callconv.h
	gcc -std=gnu11 -O2 -I. -Isys/include $< -o $@

$(APP_UNICODE): tools/gen_unicode
	@mkdir -p $(@D)
	./tools/gen_unicode --pairs $@

.PHONY: media-patent-force
$(BUILD_OUT)/config/media-patent.flags: media-patent-force
	@mkdir -p $(@D)
	@echo $(MEDIA_PATENT) > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

$(APP_OUT)/cmds/mplay.elf: $(BUILD_OUT)/config/media-patent.flags
$(BUILD_OUT)/config/media-patent.ok: $(APP_OUT)/cmds/mplay.elf
	@$(AR:%ar=%nm) $< > $@.tmp
	@awk '/PVMP4Audio/ { a++ } /h264bsd/ { h++ } END { exit ($(MEDIA_PATENT) ? !a || !h : a || h) }' $@.tmp
	@rm -f $@.tmp
	@touch $@

programs: $(BUILD_OUT)/config/media-patent.ok
