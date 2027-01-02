# Shared library inputs. Keep context.o ahead of libos32gfx2.a for the KAPI allocator.
sh_dir = $(SHLIB_OBJDIR)/$(1)$(if $(filter-out snd,$(1)),-shlib)
sh_base = $(if $(PPC_USER_OUT),$(sh_dir),$(SHLIB_OUT))/libos32$(1)
sh_archive = $(SHLIB_CARGO)/$(basename $(notdir $(SHLIB_RUST)))/release/liblibos32$(1).a
sh_objs = $(addprefix $(sh_dir)/,$(notdir $(SHLIB_$(1)_SRCS:.c=.o)))
sh_inputs = $(sh_objs) $(SHLIB_$(1)_LIBS) $(if $(SHLIB_$(1)_RUST),$(sh_archive))
sh_rules := build/shlib.mk $(if $(PPC_USER_OUT),build/ppc-user.mk,build/targets/x86-pc98.mk)
sh_stamp := sdk/os32x_hdr.py sdk/os32_generations.py
sh_snd := $(SHLIB_OBJDIR)/snd
sh_entries := userland/lib/snd/entries.inc
SHLIBS := snd gui gui2 g3d cmd
SHLIB_cmd_SRCS := userland/lib/cmd/cmdlib.c
SHLIB_cmd_LIBS := $(APP_CRT_DIR)/syscalls.o $(APP_CRT_DIR)/makebuf.o $(APP_CRT_DIR)/help.o $(NANO_LIB)
SHLIB_cmd_NAMES := __assert_func __errno __getline __os32_libc_exit _close _exit _fstat _lseek _open _read _sbrk _stat _write \
    abort atexit atoi bsearch calloc close exit fclose fflush fgetc fgets fileno fopen fprintf fputc fputs fread \
    free freopen fstat fwrite getc getchar isblank iscntrl isdigit isspace isxdigit lseek malloc memchr memcmp \
    memcpy memmove memset nl_langinfo open os32_help_exists os32_help_show os32_ls os32_nano_trim os32_yield_tick \
    perror printf putc putchar puts qsort read realloc sbrk setbuf setlocale setvbuf snprintf sprintf strcasecmp \
    strchr strcmp strcpy strcspn strdup strerror strlcpy strlen strncasecmp strncmp strndup strpbrk strrchr strspn \
    strstr strtod strtol strtoll strtoul time unlink vfprintf vprintf vsnprintf write
SHLIB_cmd_ROOTS := os32_cmd_init $(SHLIB_cmd_NAMES) _printf_float
SHLIB_cmd_PACK := --names "$(SHLIB_cmd_NAMES)" --imports $(SHLIB_OBJDIR)/cmd-shlib/cmd_imports.h

SHLIB_g3d_SRCS := $(addprefix userland/lib/g3d/,g3d_table.c g3d_list.c g3d_tl.c g3d_vs.c g3d_sw.c g3d_sw_tex.c g3d_sw_env.c g3d_asm.c g3d_asm_fp.c)
SHLIB_g3d_CFLAGS := -Iuserland/lib/g3d
SHLIB_g3d_ROOTS := __os32_shlib_header g3d_data_anchor
SHLIB_g3d_PACK := --c-table sdk/include/os32/os32_g3d_table.h
SHLIB_g3d_DEPS := sdk/include/os32/os32_g3d.h sdk/include/os32/os32_g3d_table.h userland/lib/g3d/g3d_int.h

SHLIB_snd_SRCS := $(addprefix userland/lib/snd/,mix.c render.c pump.c chip.c midi.c midi_host.c) lib/divdi3.c
SHLIB_snd_CFLAGS := $(SHLIB_SND_FLAGS)
SHLIB_snd_LIBS := $(sh_snd)/header.o
SHLIB_snd_ROOTS := sndl_mix_render sndl_mix_finish sndl_mix_played sndl_mix_position
SHLIB_snd_PACK := --entries $(sh_entries)
SHLIB_snd_DEPS := $(sh_entries) sdk/include/os32/os32_sndl_table.h

SHLIB_gui_SRCS := userland/lib/gfx/v2/context.c
SHLIB_gui_CFLAGS := -DGX_SHLIB
SHLIB_gui_RUST := userland/rust/libos32gui/src/shlib.rs
SHLIB_gui_CARGO := --features shlib
SHLIB_gui_LIBS := $(GFX2_OBJ) $(LIBMATH_OBJ) $(LIBCFG_OBJ) $(LIBHOST_OBJ)
SHLIB_gui_ROOTS := gfx2_draw_enter
SHLIB_gui_PACK := --api 51
SHLIB_gui_DEPS := sdk/rust/os32api/src/gui/stub.rs

SHLIB_gui2_RUST := userland/rust/libos32gui2/src/lib.rs
SHLIB_gui2_PACK := --api 51 --table $(SHLIB_gui2_RUST)

$(sh_snd)/header.o: $(SHLIB_HEADER_SRC) $(sh_entries) $(sh_rules)
	@mkdir -p $(@D)
ifeq ($(suffix $(SHLIB_HEADER_SRC)),.asm)
	nasm -f elf32 $< -o $@
$(sh_snd)/header.o: sdk/crt/generations.inc
else
	python3 -B -c 'import sys; sys.path.insert(0,"sdk"); import os32x_hdr as h; print(".include \"$<\"\n.section .os32_generations,\"\",@progbits\n.long %d,%d,%d,%d" % (h.OS32X_HDR_VERSION,h.OS32_KAPI_ABI_GENERATION,h.OS32_MEMORY_LAYOUT_GENERATION,h.OS32_SHLIB_PROTOCOL))' > $(@D)/header-stamped.S
	$(CC) $(PPC_USER_MACHINE) -c $(@D)/header-stamped.S -o $@
$(sh_snd)/header.o: $(sh_stamp)
endif

define sh_compile
$(sh_dir)/$(notdir $(2:.c=.o)): $(2) $(sh_rules) $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $$(@D)
	$$(CC) $(SHLIB_CFLAGS) -I. -Isys/include -ffunction-sections -fdata-sections $(3) -MMD -MP -c $$< -o $$@

endef

# $(1) is the full stem, including .alt for the second link.
define sh_link
$(1).elf $(1).inputs.json $(1).map &: $(2) $(SHLIB_LDSCRIPT) sdk/link_guard.py sdk/allocator/check_link.py sdk/target_profile.py $(sh_rules)
	$$(SHLIB_LD) -m $(SDK_TARGET_ELF_EMULATION) --no-undefined --gc-sections -z noexecstack \
	    $(if $(filter %.alt,$(1)),--defsym=__os32_shlib_base=$(SHLIB_ALT_BASE)) -T $(SHLIB_LDSCRIPT) \
	    -Map=$(1).map -o $(1).elf $(addprefix -u ,$(3)) --start-group $(2) --end-group \
	    -L$$(dir $$(SHLIB_LIBC)) -lc -L$$(dir $$(SHLIB_LIBGCC)) -lgcc

endef

.PHONY: shlib shlib-cargo
define DEFINE_SHLIB
SHLIB_OBJS += $(sh_objs)
$(foreach src,$(SHLIB_$(1)_SRCS),$(call sh_compile,$(1),$(src),$(SHLIB_$(1)_CFLAGS)))
-include $(sh_objs:.o=.d)
ifneq ($(SHLIB_$(1)_RUST),)
$(sh_archive): shlib-cargo $(SHLIB_$(1)_RUST) $(RUST_KAPI_RS)
	cd userland/rust && $$(SHLIB_CARGO_ENV) OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release -p libos32$(1) $(SHLIB_$(1)_CARGO) --target ../../$(SHLIB_RUST) --target-dir $(abspath $(SHLIB_CARGO))
endif
$(foreach stem,$(sh_base) $(sh_base).alt,$(call sh_link,$(stem),$(sh_inputs),$(SHLIB_$(1)_ROOTS)))
$(sh_base).raw $(sh_base).alt.raw: %.raw: %.elf
	$$(OBJCOPY) -O binary $$< $$@

$(sh_base).shlib $(if $(filter cmd,$(1)),$(SHLIB_OBJDIR)/cmd-shlib/cmd_imports.h) &: $(addprefix $(sh_base).,raw alt.raw elf inputs.json map) tools/mkshlib.py $(sh_stamp) $(SHLIB_$(1)_RUST) $(SHLIB_$(1)_DEPS)
	python3 -B tools/mkshlib.py $$< $(sh_base).shlib --elf $(sh_base).elf --alt $(sh_base).alt.raw $(SHLIB_$(1)_PACK) --target $(SDK_TARGET)

shlib: $(sh_base).shlib
ifneq ($(PPC_USER_OUT),)
SHLIB_FILES += $(SHLIB_OUT)/libos32$(1).shlib
.PHONY: ppc-$(1)-shlib
ppc-$(1)-shlib: $(sh_base).shlib
$(SHLIB_OUT)/libos32$(1).shlib: $(sh_base).shlib
	cp $$< $$@
else
SHLIB_CLEAN += $(sh_objs) $(sh_objs:.o=.d) $(addprefix $(sh_base).,elf raw inputs.json map alt.elf alt.raw alt.inputs.json alt.map shlib)
endif
endef

$(foreach n,$(SHLIBS),$(eval $(call DEFINE_SHLIB,$(n))))

ifeq ($(IMAGE),powermac)
all: $(sh_snd)/libos32snd.shlib
endif
ifndef PPC_USER_OUT
.PHONY: clean-shlib
clean-programs: clean-shlib
clean-shlib:
	rm -f $(SHLIB_OBJDIR)/cmd-shlib/cmd_imports.h $(APP_CRT_DIR)/shared.o $(SHLIB_CLEAN) $(sh_snd)/header.o
endif
