# PC-98 resident adapters and acceptance build.
GEFORCE_OUT := $(BUILD_OUT)/geforce
GEFORCE_GEN := $(call mod_gen,geforce)
GEFORCE_INC := $(INC_KERNEL) -I. $(call module_inc,$(GEFORCE_OUT))
# The DMA adapter stays resident and is shared through its typed import.
GEFORCE_DMA_OBJ := sys/dev/video/geforce/geforce_dma.o
GEFORCE_DMA_KERNEL_OBJ := $(addprefix $(KERNEL_OBJ_PREFIX),$(GEFORCE_DMA_OBJ))
GEFORCE_DMA_R1_OBJ := $(addprefix $(R1_OBJ)/,$(GEFORCE_DMA_OBJ))
C_KERNEL_OBJ += $(GEFORCE_DMA_KERNEL_OBJ)
R1_OBJECTS += $(GEFORCE_DMA_R1_OBJ)
$(BUILD_OUT)/kernel.elf: $(GEFORCE_DMA_KERNEL_OBJ)
$(R1_OUT)/kernel.elf: $(GEFORCE_DMA_R1_OBJ)
$(GEFORCE_DMA_KERNEL_OBJ) $(GEFORCE_DMA_R1_OBJ): $(LAYOUT_HEADER) build/kernel.mk build/config.mk
-include $(GEFORCE_DMA_KERNEL_OBJ:.o=.d) $(GEFORCE_DMA_R1_OBJ:.o=.d)

# Identification is also needed before module loading / ledger freeze.
GEFORCE_BOOT_OBJS := $(GEFORCE_OUT)/boot_locate.o $(GEFORCE_OUT)/boot_pci_locate.o $(GEFORCE_OUT)/boot_resources.o $(GEFORCE_OUT)/boot_scan.o $(GEFORCE_OUT)/geforce_tick.o
$(GEFORCE_OUT)/geforce_tick.o: sys/platform/pc98/video/geforce/geforce_tick.c sys/platform/pc98/video/geforce/geforce_tick.h build/geforce-pc98.mk
	mkdir -p $(@D)
	$(CC) $(KERNEL_CFLAGS) -Os $(GEFORCE_INC) -c $< -o $@
$(GEFORCE_OUT)/boot_resources.o: sys/platform/pc98/geforce/resources.c
$(GEFORCE_OUT)/boot_scan.o: sys/dev/video/geforce/diag/gfinit_resources.c
$(GEFORCE_OUT)/boot_locate.o: sys/dev/video/geforce/diag/recover_gf_locate.c
$(GEFORCE_OUT)/boot_pci_locate.o: sys/dev/pci/pci_locate.c
$(filter $(GEFORCE_OUT)/boot_%,$(GEFORCE_BOOT_OBJS)): build/geforce-pc98.mk
	mkdir -p $(@D)
	$(CC) $(KERNEL_CFLAGS) -Os -DGF_PRODUCTION $(GEFORCE_INC) -c $(filter %.c,$^) -o $@
C_KERNEL_OBJ += $(GEFORCE_BOOT_OBJS)
R1_OBJECTS += $(GEFORCE_BOOT_OBJS)
$(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(GEFORCE_BOOT_OBJS)
-include $(GEFORCE_BOOT_OBJS:.o=.d)

# Explicit acceptance target; production objects/images never receive these flags.
# GF_ACCEPT_ID identifies the paired module + gshell measurement build.
GEFORCE_ACCEPT ?=
ifneq ($(GEFORCE_ACCEPT),)
ifeq ($(filter $(GEFORCE_ACCEPT),byte-uc dword-uc dword-wc),)
$(error GEFORCE_ACCEPT must be byte-uc, dword-uc or dword-wc)
endif
ifeq ($(GF_ACCEPT_ID),)
$(error GF_ACCEPT_ID is required for acceptance builds)
endif
GFA_OUT := $(BUILD_OUT)/geforce-accept/$(GEFORCE_ACCEPT)
GFA_MODE := $(if $(filter byte-uc,$(GEFORCE_ACCEPT)),0,$(if $(filter dword-uc,$(GEFORCE_ACCEPT)),1,2))
GFA_OBJS := $(filter-out $(GEFORCE_OUT)/backend_geforce.o $(GEFORCE_OUT)/gf_present.o,$(call mod_objs,geforce)) $(addprefix $(GFA_OUT)/,backend_geforce.o gf_present.o gf_accept.o gf_accept_cpu.o)
$(GFA_OUT)/build-id: FORCE
	@mkdir -p $(@D)
	@if [ "$$(cat $@ 2>/dev/null)" != '$(GF_ACCEPT_ID)' ]; then echo '$(GF_ACCEPT_ID)' > $@; fi
$(GFA_OUT)/backend_geforce.o: private GFA_FLAGS = -Dgf_present_rect=gf_accept_transfer
$(GFA_OUT)/gf_present.o: private GFA_FLAGS = $(if $(filter byte-uc,$(GEFORCE_ACCEPT)),-DGF_PRESENT_BYTE)
$(GFA_OUT)/gf_accept_cpu.o: sys/arch/$(ARCH)/video/gf_accept_cpu.c $(GEFORCE_GEN) $(GFA_OUT)/build-id build/config.mk build/geforce-pc98.mk
	$(CC) $(KERNEL_CFLAGS) -Os -DOS32_GEFORCE_MODULE -DGF_ACCEPT_MODE=$(GFA_MODE) -DGF_ACCEPT_ID='"$(GF_ACCEPT_ID)"' $(GEFORCE_INC) -c $< -o $@
$(GFA_OUT)/gf_accept.o: private GFA_FLAGS = -DGF_ACCEPT_MODE=$(GFA_MODE) -DGF_ACCEPT_ID='"$(GF_ACCEPT_ID)"' -DGF_ACCEPT_PAIR=$$(python3 -c 'import sys; from pathlib import Path; sys.path.insert(0,"tools"); import mkmod; print(mkmod.pair_crc(Path("$(BUILD_OUT)/vmkernel.lz4").read_bytes()))')
$(GFA_OUT)/gf_accept.o: $(BUILD_OUT)/vmkernel.lz4
$(GFA_OUT)/%.o: sys/dev/video/geforce/%.c $(GEFORCE_GEN) $(GFA_OUT)/build-id build/config.mk build/geforce-pc98.mk
	$(CC) $(KERNEL_CFLAGS) -Os -DOS32_GEFORCE_MODULE $(GFA_FLAGS) $(GEFORCE_INC) -c $< -o $@
$(GFA_OUT)/geforce.elf: $(GFA_OBJS) $(MOD_LDSCRIPT) sdk/link/generations.ld
	$(MODULE_LD) $(MODULE_LDFLAGS) --emit-relocs -e geforce_module_init -T $(MOD_LDSCRIPT) -Map=$(GFA_OUT)/geforce.map $(GFA_OBJS) -o $@
$(GFA_OUT)/geforce.mod: $(GFA_OUT)/geforce.elf $(GEFORCE_OUT)/geforce_imports.json $(GEFORCE_OUT)/geforce_provider_types.o $(BUILD_OUT)/vmkernel.lz4 tools/mkmod.py sdk/target_profile.py tools/module_schema.py sdk/kapi.json
	python3 tools/mkmod.py --target $(ARCH)-$(PLATFORM) --module geforce --elf $(GFA_OUT)/geforce.elf --metadata $(GEFORCE_OUT)/geforce_imports.json --vmkernel $(BUILD_OUT)/vmkernel.lz4 $(MOD_GENS) -o $@
.PHONY: geforce-accept
geforce-accept: $(GFA_OUT)/geforce.mod
-include $(GFA_OBJS:.o=.d)
endif
