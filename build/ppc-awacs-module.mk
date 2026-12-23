AWACS_OUT := $(KB_OUT)/awacs
AWACS_GEN := $(addprefix $(AWACS_OUT)/,awacs_imports.h awacs_imports.json awacs_import_slots.c awacs_import_stubs.S awacs_provider_types.c awacs_kexports.c)
$(AWACS_GEN) &: tools/prototypes/awacs_imports.def tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/module_schema.py sdk/kapi.json build/ppc-awacs-module.mk
	python3 -B tools/gen_sqlite_imports.py --module awacs --target ppc-powermac --out-dir $(@D) --depfile $(@D)/awacs_imports.d
-include $(wildcard $(AWACS_OUT)/awacs_imports.d)

KB_GENERATED_OWNERS += $(AWACS_OUT)/awacs_import_slots.c|デバイス固有実装|awacs
KB_GENERATED_OWNERS += $(AWACS_OUT)/awacs_import_stubs.S|デバイス固有実装|awacs
KB_GENERATED_OWNERS += $(AWACS_OUT)/awacs_imports.h|デバイス固有実装|awacs|module_import|$(AWACS_OUT)/awacs.elf
KB_GENERATED_OWNERS += $(AWACS_OUT)/awacs_kexports.c|デバイス固有実装|awacs|kernel_exports
KB_GENERATED_OWNERS += $(AWACS_OUT)/awacs_provider_types.c|デバイス固有実装|awacs
KB_EXTRA += $(AWACS_OUT)/awacs_kexports.o
$(KB_OUT)/sys/platform/powermac/snd_boot.o: $(AWACS_GEN)
$(KB_OUT)/sys/platform/powermac/snd_boot.o: private KB_TU_FLAGS += -I$(AWACS_OUT) $(if $(filter kboot-sh kboot-link-sh,$(IMAGE)),-DPM_SND_LOAD_TEST)
$(AWACS_OUT)/awacs_kexports.o: $(AWACS_OUT)/awacs_kexports.c $(AWACS_GEN) $(KB_GEN)/stamp
	$(KB_CC) $(KB_FLAGS) -I$(AWACS_OUT) -c $< -o $@
-include $(AWACS_OUT)/awacs_kexports.d

PPC_AWACS_BODY := $(addprefix $(AWACS_OUT)/,awacs_body.o awacs_codec.o awacs_hw.o)
PPC_AWACS_OBJS := $(PPC_AWACS_BODY) $(addprefix $(AWACS_OUT)/,awacs_import_slots.o awacs_import_stubs.o)
PPC_AWACS_FLAGS := $(KB_FLAGS) -I$(AWACS_OUT)
PPC_AWACS_DEPS := $(AWACS_GEN) $(KB_GEN)/stamp build/ppc-awacs-module.mk build/targets/ppc-powermac.mk
$(PPC_AWACS_BODY): $(AWACS_OUT)/%.o: sys/dev/sound/awacs/%.c $(PPC_AWACS_DEPS)
	$(KB_CC) $(PPC_AWACS_FLAGS) -c $< -o $@
$(AWACS_OUT)/awacs_import_slots.o $(AWACS_OUT)/awacs_provider_types.o: $(AWACS_OUT)/%.o: $(AWACS_OUT)/%.c $(PPC_AWACS_DEPS)
	$(KB_CC) $(PPC_AWACS_FLAGS) -c $< -o $@
$(AWACS_OUT)/awacs_import_stubs.o: $(AWACS_OUT)/awacs_import_stubs.S $(PPC_AWACS_DEPS)
	$(KB_CC) $(KB_MACHINE) -c $< -o $@
$(AWACS_OUT)/awacs.elf: $(PPC_AWACS_OBJS) build/ppc-module.ld sdk/link/generations.ld
	$(PPC_CROSS_DIR)/bin/powerpc-elf-ld --emit-relocs --gc-sections -u awacs_module_ops -e awacs_module_init -T build/ppc-module.ld $(filter %.o %.a,$^) -o $@
$(KB_ROOT_AWACS): $(AWACS_OUT)/awacs.elf $(AWACS_OUT)/awacs_imports.json $(AWACS_OUT)/awacs_provider_types.o tools/mkmod.py tools/ppc/module_rela.py tools/module_schema.py sdk/target_profile.py sdk/kapi.json sdk/include/os32/os32_generations.h
	python3 -B tools/mkmod.py --target ppc-powermac --module-id 16 --elf $< --metadata $(AWACS_OUT)/awacs_imports.json --kapi-abi-gen $(shell python3 -c 'import json; print(json.load(open("sdk/kapi.json"))["version"])') --layout-gen $(shell sed -n 's/^\#define OS32_MEMORY_LAYOUT_GENERATION \([0-9]*\).*/\1/p' sdk/include/os32/os32_generations.h) -o $@
-include $(PPC_AWACS_OBJS:.o=.d) $(AWACS_OUT)/awacs_provider_types.d
