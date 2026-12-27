include sys/conf/modules.mk
$(foreach v,MOD_BUILT MOD_OBJS MOD_COMPILED MOD_INCS MOD_OWN_GENERATED MOD_OWN_IMPORT_PROVIDER,$(eval $(v) :=))
MOD_GENS = --kapi-abi-gen $(shell python3 -c 'import json; print(json.load(open("sdk/kapi.json"))["version"])') --layout-gen $(shell sed -n 's/^\#define OS32_MEMORY_LAYOUT_GENERATION \([0-9]*\).*/\1/p' sdk/include/os32/os32_generations.h)
.PHONY: mod-missing-depfile
mo = $(MOD_OUT)/$(1)
mn = $(mo)/$(1)
mod_w = $(or $(MOD_$(1)_OWNER),デバイス固有実装|$(1))
mod_gen = $(addprefix $(mn)_,imports.h imports.json import_slots.c import_stubs.S provider_types.c kexports.c) $(addprefix $(mo)/,$(MOD_$(1)_GEN_EXTRA))
mod_tree_objs = $(addprefix $(mo)/,$(MOD_$(1)_TREE_SRCS:.c=.o))
mod_objs = $(MOD_$(1)_PRE_OBJS) $(addprefix $(mo)/,$(addsuffix .o,$(basename $(notdir $(MOD_$(1)_SRCS))))) $(mod_tree_objs) $(mn)_import_slots.o $(mn)_import_stubs.o
mod_deps = $(mod_gen) $(MOD_STAMP) sys/conf/modules.mk build/module.mk
mod_on = $(and $(filter $(PLATFORM),$(MOD_$(1)_ON)),$(if $(strip $(foreach f,$(MOD_$(1)_NEED),$(if $(filter 1,$(FEATURE_$(f))),,x))),,1))
mod_asflags = $(CFLAGS_MACHINE) -Wa,-I$(@D)
define mod_cc      # $(1) 名前、$(2) ソース、$(3) 階層を残す場合のパス。endef の前の空行は要る (foreach が規則をつなぐ)
$(mo)/$(basename $(or $(3),$(notdir $(2)))).o: $(2) $(mod_deps)
$(if $(3),	@mkdir -p $$(@D))
	$$(CC) $(if $(filter %.S,$(2)),$$(mod_asflags),$$(call MOD_CFLAGS,$$(MOD_$(1)_CFLAGS)) $$(call module_inc,$(mo))) -c $$< -o $$@

endef
define mod_pack    # $(1) 名前、$(2) 出力の置き場
$(2)/$(1).mod: $(mn).elf $(mn)_imports.json $(mn)_provider_types.o $(call MOD_PACK_DEPS,$(2)) tools/mkmod.py tools/module_schema.py sdk/target_profile.py sdk/kapi.json sdk/include/os32/os32_generations.h build/module.mk
	@mkdir -p $$(@D)
	python3 -B tools/mkmod.py --target $(ARCH)-$(PLATFORM) --module $(1) --elf $$< --metadata $(mn)_imports.json $(call MOD_PACK_ARGS,$(2)) $$(MOD_GENS) -o $$@

endef
define mod_rule    # $(1) 名前
$(mod_gen) &: tools/prototypes/$(1)_imports.def $(wildcard tools/prototypes/$(1)_imports.$(PLATFORM).def) tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/module_schema.py sdk/kapi.json $(if $(wildcard $(mn)_imports.d),,mod-missing-depfile)
	@mkdir -p $$(@D)
	python3 -B tools/gen_sqlite_imports.py --module $(1) --target $(ARCH)-$(PLATFORM) --out-dir $$(@D) --depfile $(mn)_imports.d
$(foreach s,$(MOD_$(1)_SRCS),$(call mod_cc,$(1),$(s)))
$(foreach s,$(MOD_$(1)_TREE_SRCS),$(call mod_cc,$(1),$(s),$(s)))
$(mn)_import_slots.o $(mn)_provider_types.o $(mn)_kexports.o: $(mo)/%.o: $(mo)/%.c $(mod_deps)
	$$(CC) $$(call MOD_CFLAGS,-Werror) -I$$(@D) -c $$< -o $$@
$(mn)_import_stubs.o: $(mn)_import_stubs.S $(mod_deps)
	$$(CC) $$(CFLAGS_MACHINE) -c $$< -o $$@
$(mn).elf: $(mod_objs) $(MOD_LDSCRIPT) sdk/link/generations.ld
	$$(MODULE_LD) $$(MODULE_LDFLAGS) -Map=$$(@:.elf=.map) --emit-relocs $$(MOD_$(1)_LDFLAGS) -e $(1)_module_init -T $(MOD_LDSCRIPT) $(mod_objs) $$(MOD_$(1)_LIBS) -o $$@
$(foreach d,$(MOD_DEST),$(call mod_pack,$(1),$(d)))
$(call mod_register,$(1),$(mn)_kexports.o)
MOD_OBJS += $(mod_objs) $(mn)_provider_types.o $(mn)_kexports.o
MOD_INCS += -I$(mo)
MOD_COMPILED += $(MOD_$(1)_SRCS) $(MOD_$(1)_TREE_SRCS) $(filter %.c %.S,$(filter-out $(MOD_$(1)_SRCS),$(mod_gen)))
MOD_OWN_GENERATED += $(foreach f,import_slots.c import_stubs.S provider_types.c,$(mn)_$(f)|$(mod_w)) $(mn)_imports.h|$(mod_w)|module_import|$(mn).elf $(mn)_kexports.c|$(or $(MOD_$(1)_EXPORT_OWNER),$(mod_w))|kernel_exports
MOD_OWN_GENERATED += $(foreach f,$(MOD_$(1)_GEN_EXTRA),$(mo)/$(f)|共通実装|-|ordinary)
MOD_OWN_IMPORT_PROVIDER += $(mn)_import_stubs.S|$(mn)_imports.json
-include $(patsubst %.o,%.d,$(mod_objs) $(mn)_provider_types.o $(mn)_kexports.o) $(wildcard $(mn)_imports.d)
endef
$(foreach m,$(MODULES),$(if $(call mod_on,$(m)),$(eval MOD_BUILT += $(m))$(if $(MOD_$(m)_MK),$(eval include $(MOD_$(m)_MK)),$(eval $(call mod_rule,$(m))))))
include build/kkc.mk
ifneq ($(filter hidpad,$(MOD_BUILT)),)
$(MOD_OUT)/hidpad/padmap.bin: assets/padmap/devices.txt tools/gen_padmap.py
	@mkdir -p $(@D)
	python3 -B tools/gen_padmap.py $< $@
$(MOD_OUT)/hidpad/pad2_table.o: $(MOD_OUT)/hidpad/padmap.bin
endif
# Bind library prerequisites after the target has defined its archives.
mod_libs_deps = $(foreach m,$(MOD_BUILT),$(if $(MOD_$(m)_MK),,$(if $(value MOD_$(m)_LIBS),$(if $(strip $(MOD_$(m)_LIBS)),$(eval $(MOD_OUT)/$(m)/$(m).elf: $(filter %.o %.a,$(MOD_$(m)_LIBS))),$(error MOD_$(m)_LIBS expands to nothing)))))
