PCM86_OUT := $(BUILD_OUT)/pcm86
PCM86_GEN := $(addprefix $(PCM86_OUT)/,pcm86_imports.h pcm86_imports.json pcm86_import_slots.c pcm86_import_stubs.S pcm86_provider_types.c pcm86_kexports.c)
PCM86_DEF_SOURCES := sys/dev/sound/fm/fm_module.h sys/kern/mm/pgalloc.h sys/hal/sound/snd2_int.h sys/dev/sound/pcm86/pcm86.h sdk/include/os32/os32_snd2.h
$(PCM86_GEN) &: tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/prototypes/pcm86_imports.def $(PCM86_DEF_SOURCES)
	python3 tools/gen_sqlite_imports.py --module pcm86 --out-dir $(PCM86_OUT)

PCM86_OBJS := $(addprefix $(PCM86_OUT)/,pcm86_body.o pcm86_hw.o pcm86_io.o pcm86_import_slots.o pcm86_import_stubs.o)
PCM86_INC := $(INC_KERNEL) -I. -I$(PCM86_OUT)
$(PCM86_OUT)/pcm86_%.o: sys/dev/sound/pcm86/pcm86_%.c $(PCM86_GEN) build/config.mk build/pcm86-module.mk
	$(CC) $(CFLAGS_BASE) -Os $(PCM86_INC) -c $< -o $@
$(PCM86_OUT)/pcm86_import_slots.o $(PCM86_OUT)/pcm86_provider_types.o $(PCM86_OUT)/pcm86_kexports.o: $(PCM86_OUT)/%.o: $(PCM86_OUT)/%.c $(PCM86_GEN) build/config.mk build/pcm86-module.mk
	$(CC) $(CFLAGS_BASE) -Os -Werror $(PCM86_INC) -c $< -o $@
$(PCM86_OUT)/pcm86_import_stubs.o: $(PCM86_OUT)/pcm86_import_stubs.S build/config.mk build/pcm86-module.mk
	$(CC) $(CFLAGS_MACHINE) -c $< -o $@
$(PCM86_OUT)/pcm86.elf: $(PCM86_OBJS) build/pcm86-module.ld sdk/link/generations.ld
	$(MODULE_LD) $(MODULE_LDFLAGS) --emit-relocs -T build/pcm86-module.ld -Map=$(PCM86_OUT)/pcm86.map $(PCM86_OBJS) -o $@

# Kernel and R1 both publish exactly the generated function contracts.
C_KERNEL_OBJ += $(PCM86_OUT)/pcm86_kexports.o
R1_OBJECTS += $(PCM86_OUT)/pcm86_kexports.o
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(PCM86_OUT)/pcm86_kexports.o
$(KERNEL_OBJ_PREFIX)sys/dev/sound/pcm86/pcm86_module.o $(R1_OBJ)/sys/dev/sound/pcm86/pcm86_module.o: $(PCM86_GEN)
$(KERNEL_OBJ_PREFIX)sys/dev/sound/pcm86/pcm86_module.o $(R1_OBJ)/sys/dev/sound/pcm86/pcm86_module.o: private CFLAGS_BASE += -I$(PCM86_OUT)

define pack_pcm86
	python3 tools/mkmod.py --target $(ARCH)-$(PLATFORM) --module-id 15 --elf $(PCM86_OUT)/pcm86.elf --metadata $(PCM86_OUT)/pcm86_imports.json --vmkernel $(1) --kapi-abi-gen $(KDEBUG_KAPI_GEN) --layout-gen $(KDEBUG_LAYOUT_GEN) -o $@
endef
$(BUILD_OUT)/pcm86.mod: $(PCM86_OUT)/pcm86.elf $(PCM86_OUT)/pcm86_imports.json $(PCM86_OUT)/pcm86_provider_types.o $(BUILD_OUT)/vmkernel.lz4 tools/mkmod.py sdk/target_profile.py tools/module_schema.py sdk/kapi.json build/pcm86-module.mk
	$(call pack_pcm86,$(BUILD_OUT)/vmkernel.lz4)
$(R1_OUT)/pcm86.mod: $(PCM86_OUT)/pcm86.elf $(PCM86_OUT)/pcm86_imports.json $(PCM86_OUT)/pcm86_provider_types.o $(R1_OUT)/vmkernel.lz4 tools/mkmod.py sdk/target_profile.py tools/module_schema.py sdk/kapi.json build/pcm86-module.mk
	$(call pack_pcm86,$(R1_OUT)/vmkernel.lz4)
-include $(PCM86_OBJS:.o=.d) $(PCM86_OUT)/pcm86_kexports.d $(PCM86_OUT)/pcm86_provider_types.d
