OPNA_OUT := $(BUILD_OUT)/opna
OPNA_GEN := $(addprefix $(OPNA_OUT)/,opna_imports.h opna_imports.json opna_import_slots.c opna_import_stubs.S opna_provider_types.c opna_kexports.c)
OPNA_DEF_SOURCES := sys/kern/kstring.h sys/include/opna_module_contract.h
$(OPNA_GEN) &: tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/prototypes/opna_imports.def $(OPNA_DEF_SOURCES)
	python3 tools/gen_sqlite_imports.py --module opna --out-dir $(OPNA_OUT)

OPNA_OBJS := $(addprefix $(OPNA_OUT)/,opna_body.o opna_import_slots.o opna_import_stubs.o)
OPNA_INC := $(INC_KERNEL) -I. -I$(OPNA_OUT)
$(OPNA_OUT)/opna_body.o: sys/dev/sound/soft_opna/opna_body.c $(OPNA_GEN) build/config.mk build/opna-module.mk
	$(CC) $(CFLAGS_BASE) -Os $(OPNA_INC) -c $< -o $@
$(OPNA_OUT)/opna_import_slots.o $(OPNA_OUT)/opna_provider_types.o $(OPNA_OUT)/opna_kexports.o: $(OPNA_OUT)/%.o: $(OPNA_OUT)/%.c $(OPNA_GEN) build/config.mk build/opna-module.mk
	$(CC) $(CFLAGS_BASE) -Os -Werror $(OPNA_INC) -c $< -o $@
$(OPNA_OUT)/opna_import_stubs.o: $(OPNA_OUT)/opna_import_stubs.S build/config.mk build/opna-module.mk
	$(CC) $(CFLAGS_MACHINE) -c $< -o $@
$(OPNA_OUT)/opna.elf: $(OPNA_OBJS) build/opna-module.ld sdk/link/generations.ld
	$(MODULE_LD) $(MODULE_LDFLAGS) --gc-sections -u opna_module_ops --emit-relocs --defsym memcpy=kmemcpy --defsym memset=kmemset -T build/opna-module.ld -Map=$(OPNA_OUT)/opna.map $(OPNA_OBJS) $(OPNA_KERNEL_ARCHIVE) -o $@

# Kernel and R1 both publish exactly the generated function contracts.
C_KERNEL_OBJ += $(OPNA_OUT)/opna_kexports.o
R1_OBJECTS += $(OPNA_OUT)/opna_kexports.o
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(OPNA_OUT)/opna_kexports.o
$(KERNEL_OBJ_PREFIX)sys/dev/sound/soft_opna/opna_module.o $(R1_OBJ)/sys/dev/sound/soft_opna/opna_module.o: $(OPNA_GEN)
$(KERNEL_OBJ_PREFIX)sys/dev/sound/soft_opna/opna_module.o $(R1_OBJ)/sys/dev/sound/soft_opna/opna_module.o: private CFLAGS_BASE += -I$(OPNA_OUT)

define pack_opna
	python3 tools/mkmod.py --target $(ARCH)-$(PLATFORM) --module-id 17 --elf $(OPNA_OUT)/opna.elf --metadata $(OPNA_OUT)/opna_imports.json --vmkernel $(1) --kapi-abi-gen $(KDEBUG_KAPI_GEN) --layout-gen $(KDEBUG_LAYOUT_GEN) -o $@
endef
$(BUILD_OUT)/opna.mod: $(OPNA_OUT)/opna.elf $(OPNA_OUT)/opna_imports.json $(OPNA_OUT)/opna_provider_types.o $(BUILD_OUT)/vmkernel.lz4 tools/mkmod.py sdk/target_profile.py tools/module_schema.py sdk/kapi.json build/opna-module.mk
	$(call pack_opna,$(BUILD_OUT)/vmkernel.lz4)
$(R1_OUT)/opna.mod: $(OPNA_OUT)/opna.elf $(OPNA_OUT)/opna_imports.json $(OPNA_OUT)/opna_provider_types.o $(R1_OUT)/vmkernel.lz4 tools/mkmod.py sdk/target_profile.py tools/module_schema.py sdk/kapi.json build/opna-module.mk
	$(call pack_opna,$(R1_OUT)/vmkernel.lz4)
-include $(OPNA_OBJS:.o=.d) $(OPNA_OUT)/opna_kexports.d $(OPNA_OUT)/opna_provider_types.d
