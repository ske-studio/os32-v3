# Trident S3: VA0 body, function imports, paired optional GUI distribution.
TRIDENT_OUT := $(BUILD_OUT)/trident
TRIDENT_GEN := $(addprefix $(TRIDENT_OUT)/,trident_imports.h trident_imports.json trident_import_slots.c trident_import_stubs.S trident_provider_types.c trident_kexports.c)
TRIDENT_DEF_SOURCES := sys/dev/video/trident/trident_kind.h sys/include/debug_probe.h sys/dev/video/trident/trident_module.h sys/include/gfx_hal.h sys/include/gfx_mode.h sys/dev/video/trident/trident.h sys/hal/gfx/palette.h lib/serial_diag.h sys/kern/mm/kmalloc.h sys/dev/char/serial.h sys/include/serial_contract.h sys/include/gfx_sync.h sys/hal/gfx/gfx_hal2.h sys/hal/gfx/v2/gfx2_int.h sys/hal/gfx/v2/draw_bind.h sys/hal/gfx/v2/layer_private.h sys/hal/gfx/sync/sync_int.h
$(TRIDENT_GEN) &: tools/gen_sqlite_imports.py tools/gen_kdebug_imports.py tools/module_schema.py tools/prototypes/trident_imports.def $(TRIDENT_DEF_SOURCES)
	python3 tools/gen_sqlite_imports.py --module trident --out-dir $(TRIDENT_OUT)

TRIDENT_PARTS := trident_body trident_draw backend_trident probe regs default_dac state_save state_restore pc98_init vram mode_640 route_ra266 ra266_bwce present palette screen video accel cursor layer_cursor ddc1 dpms lifecycle
TRIDENT_OBJS := $(addprefix $(TRIDENT_OUT)/,$(addsuffix .o,$(TRIDENT_PARTS)) trident_import_slots.o trident_import_stubs.o)
TRIDENT_INC := $(KDEBUG_MEASURE_FLAG) $(INC_KERNEL) -I. -I$(TRIDENT_OUT)
$(addprefix $(TRIDENT_OUT)/,$(addsuffix .o,$(filter-out route_ra266 ra266_bwce,$(TRIDENT_PARTS)))): $(TRIDENT_OUT)/%.o: sys/dev/video/trident/%.c $(TRIDENT_GEN) build/config.mk build/trident-module.mk
	$(CC) $(CFLAGS_BASE) -Os $(TRIDENT_INC) -c $< -o $@
$(TRIDENT_OUT)/route_ra266.o: sys/platform/pc98/video/route_ra266.c sys/platform/pc98/ra266_bwce.h $(TRIDENT_GEN) build/config.mk build/trident-module.mk
	$(CC) $(CFLAGS_BASE) -Os $(TRIDENT_INC) -c $< -o $@
$(TRIDENT_OUT)/ra266_bwce.o: sys/platform/pc98/ra266_bwce.c sys/platform/pc98/ra266_bwce.h sys/dev/pci/pci_decode.h $(TRIDENT_GEN) build/config.mk build/trident-module.mk
	$(CC) $(CFLAGS_BASE) -Os $(TRIDENT_INC) -c $< -o $@
$(TRIDENT_OUT)/trident_import_slots.o $(TRIDENT_OUT)/trident_provider_types.o $(TRIDENT_OUT)/trident_kexports.o: $(TRIDENT_OUT)/%.o: $(TRIDENT_OUT)/%.c $(TRIDENT_GEN) build/config.mk build/trident-module.mk
	$(CC) $(CFLAGS_BASE) -Os -Werror $(TRIDENT_INC) -c $< -o $@
$(TRIDENT_OUT)/trident_import_stubs.o: $(TRIDENT_OUT)/trident_import_stubs.S build/config.mk build/trident-module.mk
	$(CC) $(CFLAGS_MACHINE) -c $< -o $@
$(TRIDENT_OUT)/trident.elf: $(TRIDENT_OBJS) build/trident-module.ld sdk/link/generations.ld
	$(MODULE_LD) $(MODULE_LDFLAGS) --emit-relocs -T build/trident-module.ld -Map=$(TRIDENT_OUT)/trident.map $(TRIDENT_OBJS) -o $@

# Kernel and R1 both publish exactly the generated function contracts.
C_KERNEL_OBJ += $(TRIDENT_OUT)/trident_kexports.o
R1_OBJECTS += $(TRIDENT_OUT)/trident_kexports.o
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(TRIDENT_OUT)/trident_kexports.o
$(KERNEL_OBJ_PREFIX)sys/dev/video/trident/trident_module.o $(R1_OBJ)/sys/dev/video/trident/trident_module.o: $(TRIDENT_GEN)
$(KERNEL_OBJ_PREFIX)sys/dev/video/trident/trident_module.o $(R1_OBJ)/sys/dev/video/trident/trident_module.o: private CFLAGS_BASE += -I$(TRIDENT_OUT)

define pack_trident
	python3 tools/mkmod.py --target $(ARCH)-$(PLATFORM) --module-id 13 --elf $(TRIDENT_OUT)/trident.elf --metadata $(TRIDENT_OUT)/trident_imports.json --vmkernel $(1) --kapi-abi-gen $(KDEBUG_KAPI_GEN) --layout-gen $(KDEBUG_LAYOUT_GEN) -o $@
endef
$(BUILD_OUT)/trident.mod: $(TRIDENT_OUT)/trident.elf $(TRIDENT_OUT)/trident_imports.json $(TRIDENT_OUT)/trident_provider_types.o $(BUILD_OUT)/vmkernel.lz4 tools/mkmod.py sdk/target_profile.py tools/module_schema.py sdk/kapi.json build/trident-module.mk
	$(call pack_trident,$(BUILD_OUT)/vmkernel.lz4)
$(R1_OUT)/trident.mod: $(TRIDENT_OUT)/trident.elf $(TRIDENT_OUT)/trident_imports.json $(TRIDENT_OUT)/trident_provider_types.o $(R1_OUT)/vmkernel.lz4 tools/mkmod.py sdk/target_profile.py tools/module_schema.py sdk/kapi.json build/trident-module.mk
	$(call pack_trident,$(R1_OUT)/vmkernel.lz4)
-include $(TRIDENT_OBJS:.o=.d) $(TRIDENT_OUT)/trident_kexports.d $(TRIDENT_OUT)/trident_provider_types.d

# Removed in HAL v2 T1; tolerate dependencies left by older builds.
drivers/video/trident/write_gap.c $(TRIDENT_OUT)/write_gap.o $(TRIDENT_OUT)/write_gap.d:
