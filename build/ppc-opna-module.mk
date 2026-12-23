OPNA_OUT := $(KB_OUT)/opna
OPNA_GEN := $(addprefix $(OPNA_OUT)/,opna_imports.h opna_imports.json opna_import_slots.c opna_import_stubs.S opna_provider_types.c opna_kexports.c)
$(OPNA_GEN) &: tools/prototypes/opna_imports.def tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/module_schema.py sdk/kapi.json build/ppc-opna-module.mk
	python3 -B tools/gen_sqlite_imports.py --module opna --target ppc-powermac --out-dir $(@D) --depfile $(@D)/opna_imports.d
-include $(wildcard $(OPNA_OUT)/opna_imports.d)

KB_GENERATED_OWNERS += $(OPNA_OUT)/opna_import_slots.c|デバイス固有実装|soft_opna
KB_GENERATED_OWNERS += $(OPNA_OUT)/opna_import_stubs.S|デバイス固有実装|soft_opna
KB_GENERATED_OWNERS += $(OPNA_OUT)/opna_imports.h|デバイス固有実装|soft_opna|module_import|$(OPNA_OUT)/opna.elf
KB_GENERATED_OWNERS += $(OPNA_OUT)/opna_kexports.c|デバイス固有実装|soft_opna|kernel_exports
KB_GENERATED_OWNERS += $(OPNA_OUT)/opna_provider_types.c|デバイス固有実装|soft_opna
KB_EXTRA += $(OPNA_OUT)/opna_kexports.o
$(KB_OUT)/sys/dev/sound/soft_opna/opna_module.o: $(OPNA_GEN)
$(KB_OUT)/sys/dev/sound/soft_opna/opna_module.o: private KB_TU_FLAGS += -I$(OPNA_OUT)
$(OPNA_OUT)/opna_kexports.o: $(OPNA_OUT)/opna_kexports.c $(OPNA_GEN) $(KB_GEN)/stamp
	$(KB_CC) $(KB_FLAGS) -I$(OPNA_OUT) -c $< -o $@
-include $(OPNA_OUT)/opna_kexports.d

PPC_OPNA_BODY := $(addprefix $(OPNA_OUT)/,opna_body.o)
PPC_OPNA_OBJS := $(PPC_OPNA_BODY) $(addprefix $(OPNA_OUT)/,opna_import_slots.o opna_import_stubs.o)
PPC_OPNA_FLAGS := $(KB_FLAGS) -I$(OPNA_OUT)
PPC_OPNA_DEPS := $(OPNA_GEN) $(KB_GEN)/stamp build/ppc-opna-module.mk build/targets/ppc-powermac.mk
$(PPC_OPNA_BODY): $(OPNA_OUT)/%.o: sys/dev/sound/soft_opna/%.c $(PPC_OPNA_DEPS)
	$(KB_CC) $(PPC_OPNA_FLAGS) -c $< -o $@
$(OPNA_OUT)/opna_import_slots.o $(OPNA_OUT)/opna_provider_types.o: $(OPNA_OUT)/%.o: $(OPNA_OUT)/%.c $(PPC_OPNA_DEPS)
	$(KB_CC) $(PPC_OPNA_FLAGS) -c $< -o $@
$(OPNA_OUT)/opna_import_stubs.o: $(OPNA_OUT)/opna_import_stubs.S $(PPC_OPNA_DEPS)
	$(KB_CC) $(KB_MACHINE) -c $< -o $@
$(OPNA_OUT)/opna.elf: $(PPC_OPNA_OBJS) $(PPC_OPNA_ARCHIVE) $(PPC_OPNA_DIR)/layout.ok build/ppc-module.ld sdk/link/generations.ld
	$(PPC_CROSS_DIR)/bin/powerpc-elf-ld --emit-relocs --gc-sections --defsym memcpy=kmemcpy --defsym memset=kmemset -u opna_module_ops -e opna_module_init -T build/ppc-module.ld $(filter %.o %.a,$^) -o $@
$(OPNA_OUT)/opna.mod: $(OPNA_OUT)/opna.elf $(OPNA_OUT)/opna_imports.json $(OPNA_OUT)/opna_provider_types.o tools/mkmod.py tools/ppc/module_rela.py tools/module_schema.py sdk/target_profile.py sdk/kapi.json sdk/include/os32/os32_generations.h
	python3 -B tools/mkmod.py --target ppc-powermac --module-id 17 --elf $< --metadata $(OPNA_OUT)/opna_imports.json --kapi-abi-gen $(shell python3 -c 'import json; print(json.load(open("sdk/kapi.json"))["version"])') --layout-gen $(shell sed -n 's/^\#define OS32_MEMORY_LAYOUT_GENERATION \([0-9]*\).*/\1/p' sdk/include/os32/os32_generations.h) -o $@
-include $(PPC_OPNA_OBJS:.o=.d) $(OPNA_OUT)/opna_provider_types.d
