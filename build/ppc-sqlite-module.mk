SQLITE_HARD_C := lib/sqlite3/sqlite3.c lib/sqlite3/os32_sqlite_module.c lib/kmath.c \
    lib/softfloat_abi.c $(SOFTFLOAT_CONV_SOURCES)
PSQ := $(KB_OUT)/sqlite
KB_EXTRA += $(PSQ)/sqlite_kexports.o
$(PSQ)/sqlite_kexports.o: $(SQLITE_GEN)/sqlite_kexports.c $(SQLITE_GENERATED) $(MOD_STAMP)
	@mkdir -p $(@D)
	$(CC) $(KB_FLAGS) -I$(SQLITE_GEN) -Ilib/sqlite3 -Isys/fs -c $< -o $@
-include $(PSQ)/sqlite_kexports.d

ifneq ($(PPC_C_GUI),1)
PSQ_GEN := $(addprefix $(PSQ)/,sqlite_imports.h sqlite_imports.json sqlite_import_slots.c sqlite_import_stubs.S sqlite_provider_types.c os32_sqlite_vfs.c sqlite_facade.h sqlite_outer_calls.inc sqlite_facade_bind.inc sqlite_kexports.c)
$(PSQ_GEN) &: tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/prototypes/sqlite_imports.def lib/sqlite3/os32_sqlite_vfs.c $(SQLITE_PROTO_DEF_SOURCES)
	python3 -B $< --target ppc-powermac --out-dir $(PSQ)

KB_GENERATED_OWNERS += $(PSQ)/sqlite_import_slots.c|デバイス固有実装|sqlite-proto
KB_GENERATED_OWNERS += $(PSQ)/sqlite_import_stubs.S|デバイス固有実装|sqlite-proto
KB_GENERATED_OWNERS += $(PSQ)/sqlite_imports.h|デバイス固有実装|sqlite-proto|module_import|$(PSQ)/sqlite.elf
KB_GENERATED_OWNERS += $(PSQ)/sqlite_provider_types.c|デバイス固有実装|sqlite-proto

PSQ_C := $(SQLITE_HARD_C) $(SOFTFLOAT_RESIDENT_SOURCES) lib/divdi3.c lib/shift_di.c sys/kern/kstring.c sys/kern/kstring_c.c
PSQ_BODY := $(addprefix $(PSQ)/,$(PSQ_C:.c=.o))
PSQ_OBJS := $(PSQ_BODY) $(addprefix $(PSQ)/,sqlite_restore.o os32_sqlite_vfs.o sqlite_import_slots.o sqlite_import_stubs.o)
PSQ_DEPS := $(PSQ_GEN) $(SQLITE_GENERATED) $(KB_GEN)/stamp build/ppc-sqlite-module.mk build/targets/ppc-powermac.mk build/softfloat.mk $(KB_OUT)/config/source-date.flags build/module.mk sys/conf/modules.mk
PSQ_FLAGS = $(call MOD_CFLAGS,-mhard-float -I$(PSQ) -Ilib/sqlite3 -Ilib/softfloat -Ifs -Isys/fs)
$(PSQ_OBJS) $(PSQ)/sqlite_provider_types.o: private KB_FLAGS += -Os
$(filter $(PSQ)/lib/softfloat%,$(PSQ_BODY)): $(KB_SF_HEADERS)
$(filter $(PSQ)/lib/softfloat%,$(PSQ_BODY)): private KB_QUOTE_FLAGS := -I- -iquote $(KB_SF_INC) -iquote lib/softfloat
$(PSQ)/lib/softfloat/s_roundPackToF64.o: private KB_FLAGS += -Wno-unused-label
# Avoid out-of-line register restores in common sources.
$(addprefix $(PSQ)/,os32_sqlite_vfs.o lib/sqlite3/os32_sqlite_module.o lib/softfloat_abi.o lib/divdi3.o \
    lib/softfloat/f64_to_i64.o lib/softfloat/f64_to_ui64.o lib/softfloat/s_roundPackToF64.o lib/softfloat/s_normRoundPackToF64.o): private KB_FLAGS += -O2
$(PSQ)/os32_sqlite_vfs.o $(PSQ)/lib/sqlite3/sqlite3.o: private KB_FLAGS += -std=gnu89 -DNDEBUG -Wno-long-long -include lib/sqlite3/os32_sqlite_config.h
$(PSQ)/lib/sqlite3/sqlite3.o: private KB_FLAGS += -w
$(PSQ_BODY): $(PSQ)/%.o: %.c $(PSQ_DEPS)
	@mkdir -p $(@D)
	$(CC) $(KB_QUOTE_FLAGS) $(PSQ_FLAGS) -c $< -o $@
$(PSQ)/os32_sqlite_vfs.o $(PSQ)/sqlite_import_slots.o $(PSQ)/sqlite_provider_types.o: $(PSQ)/%.o: $(PSQ)/%.c $(PSQ_DEPS)
	$(CC) $(PSQ_FLAGS) -c $< -o $@
$(PSQ)/sqlite_restore.o: sys/arch/ppc/sqlite_restore.S $(PSQ_DEPS)
	$(CC) $(PSQ_FLAGS) -c $< -o $@
$(PSQ)/sqlite_import_stubs.o: $(PSQ)/sqlite_import_stubs.S $(PSQ_DEPS)
	$(CC) $(PSQ_FLAGS) -c $< -o $@
$(PSQ)/sqlite.elf: $(PSQ_OBJS) build/ppc-module.ld sdk/link/generations.ld
	$(PPC_CROSS_DIR)/bin/powerpc-elf-ld --emit-relocs --gc-sections -z noexecstack -u sqlite_module_ops -e sqlite_module_init -T build/ppc-module.ld $(PSQ_OBJS) -o $@
$(KB_OUT)/sqlite.mod: $(PSQ)/sqlite.elf $(PSQ)/sqlite_imports.json $(PSQ)/sqlite_provider_types.o tools/mkmod.py tools/ppc/module_rela.py tools/module_schema.py sdk/target_profile.py sdk/kapi.json sdk/include/os32/os32_generations.h
	python3 -B tools/mkmod.py --target ppc-powermac --module-id 2 --elf $< --metadata $(PSQ)/sqlite_imports.json --kapi-abi-gen $(shell python3 -c 'import json; print(json.load(open("sdk/kapi.json"))["version"])') --layout-gen $(shell sed -n 's/^\#define OS32_MEMORY_LAYOUT_GENERATION \([0-9]*\).*/\1/p' sdk/include/os32/os32_generations.h) -o $@
kernel: $(KB_OUT)/sqlite.mod
-include $(PSQ_OBJS:.o=.d) $(PSQ)/sqlite_provider_types.d
endif
