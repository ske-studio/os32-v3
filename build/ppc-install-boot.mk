# The HDD executable shares the selected product objects except for the entry,
# root selection and media-specific pair provider.
HD_DIR := $(KB_OUT)/hdd
HD_SPECIAL := sys/platform/powermac/apm.o sys/arch/ppc/kernel_entry.o sys/platform/powermac/kboot_capture.o \
 sys/platform/powermac/ide_tree.o sys/platform/powermac/partition_view.o sys/platform/powermac/ppc_kernel.o
HD_SHARED := $(filter-out $(addprefix $(KB_OUT)/,$(HD_SPECIAL) sys/platform/powermac/module_pair.o),$(KB_OBJ))
HD_OBJECTS := $(addprefix $(HD_DIR)/,$(HD_SPECIAL) sys/platform/powermac/product_boot.o)
HD_FLAGS := $(filter-out -DPM_ROOT_FRAME=%,$(KB_FLAGS)) -DPM_PRODUCT_BOOT=1 -DPM_ROOT_FRAME=0
$(HD_DIR)/%.o: %.c $(HD_MUT_FILE) $(KB_GEN)/stamp $(KB_OUT)/memmap_layout.h $(KB_SELECT_MK) build/ppc-install-boot.mk
	@mkdir -p $(@D)
	$(KB_CC) $(HD_FLAGS) -c $(if $(filter $<,$(HD_MUT_SRC)),$(HD_MUT_FILE),$<) -o $@
$(HD_DIR)/%.o: %.S $(KB_OUT)/memmap_layout.h build/ppc-install-boot.mk
	@mkdir -p $(@D)
	$(KB_CC) $(HD_FLAGS) -c $< -o $@
$(HD_DIR)/kernel.ld: sys/arch/ppc/kernel.ld $(KB_OUT)/memmap_layout.h
	@mkdir -p $(@D)
	$(KB_CC) $(HD_FLAGS) -MT $@ -MF $@.d -E -P -x c $< -o $@
$(HD_DIR)/PRODUCT.ELF: $(KB_ELF) $(HD_SHARED) $(HD_OBJECTS) $(KB_EXTRA) $(HD_DIR)/kernel.ld tools/ppc/product_media.py
	@set -e; pair=$$(python3 -B tools/ppc/product_media.py pair "$(KB_ELF)"); \
	$(KB_CC) $(KB_MACHINE) -no-pie -Wl,--gc-sections,--no-undefined,-z,noexecstack \
	-Wl,--defsym,kboot_tick=tick_count,--defsym,pm_distribution_pair=$$pair $(KB_KEEP_PAIR) \
	-Wl,-T,$(HD_DIR)/kernel.ld $(HD_OBJECTS) $(HD_SHARED) $(KB_EXTRA) -o $@
$(HD_DIR)/loader.ld: sys/arch/ppc/boot.ld sys/platform/powermac/platform_of_layout.h
	@mkdir -p $(@D)
	$(KB_CC) -E -P -x c -imacros sys/platform/powermac/platform_of_layout.h $< -o $@
$(HD_DIR)/primitives.o: $(KB_OUT)/sys/arch/ppc/entry.o
	$(KB_OBJCOPY) --localize-symbol=_start $< $@
HD_LOADER := $(addprefix $(HD_DIR)/,sys/platform/powermac/of_loader_entry.o sys/platform/powermac/of_loader.o sys/arch/ppc/ofw_note.o primitives.o)
$(HD_DIR)/sys/platform/powermac/of_loader.o: sys/platform/powermac/of_loader_ext2.c sys/platform/powermac/of_loader_elf.c lib/crc32_core.inc
$(HD_DIR)/LOADER.ELF: $(HD_LOADER) $(HD_DIR)/loader.ld $(addprefix $(KB_OUT)/,sys/platform/powermac/ofw.o sys/kern/kstring.o sys/kern/kstring_c.o)
	$(KB_CC) $(KB_MACHINE) -no-pie -Wl,--gc-sections,-T,$(HD_DIR)/loader.ld $(filter %.o,$^) -o $@
$(HD_DIR)/BOOT.HFS: $(HD_DIR)/LOADER.ELF $(HD_DIR)/PRODUCT.ELF tools/ppc/product_media.py tools/ppc/boot_media.py
	python3 -B tools/ppc/product_media.py hfs $@ $(filter %.ELF,$^)
# The installed dictionary exceeds the compressed RAM-root staging budget.
$(HD_DIR)/KKC.DIC: build/out/kkc.dic
	@mkdir -p $(@D)
	cp $< $@
$(HD_DIR)/KKC.CON: build/out/kkc.con
	@mkdir -p $(@D)
	cp $< $@
HD_MEDIA_FILES := $(HD_DIR)/BOOT.HFS $(KB_OUT)/root.iso $(HD_DIR)/LOADER.ELF $(HD_DIR)/PRODUCT.ELF $(HD_DIR)/KKC.DIC $(HD_DIR)/KKC.CON
# Copied, so that an acceptance build can package another picture.
SPLASH_OSRI ?= assets/splash/splash.osri
$(KB_OUT)/splash.osri: $(SPLASH_OSRI) ppc-source-date-force
	@mkdir -p $(@D)
	@cmp -s $< $@ || cp $< $@
HD_SETTINGS := $(KB_OUT)/settings.db
HD_DEFAULTS := assets/settings/defaults.tsv
$(KB_OUT)/settings.v2.fixture: $(HD_DEFAULTS) tools/mk_settings_db.py
	@mkdir -p $(@D)
	python3 tools/mk_settings_db.py --tsv $(HD_DEFAULTS) --out $@ --schema-version 2 --epoch $(HD_SETTINGS_EPOCH)
$(HD_SETTINGS): $(HD_DEFAULTS) tools/mk_settings_db.py ppc-source-date-force
	@mkdir -p $(@D)
	python3 tools/mk_settings_db.py --tsv $(HD_DEFAULTS) --out $@.tmp --epoch $(HD_SETTINGS_EPOCH)
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi
HD_DATA := lib/softfloat/COPYING.txt THIRD_PARTY.md assets/filetypes $(HD_DEFAULTS) $(HD_SETTINGS) $(KB_OUT)/settings.v2.fixture build/out/rhythm.pak
HD_PKG_LIST := $(HD_DIR)/packages.list
$(HD_DIR)/bound/%: $(KB_OUT)/% $(KB_ELF) tools/ppc/root_pair.py tools/module_schema.py
	@mkdir -p $(@D)
	python3 -B tools/ppc/root_pair.py --bind-module $(KB_ELF) $< $@

# 外の木は毎回組み直すが、荷物は中身か有無が変わった時だけ作り直す。
HD_USERLAND := $(HD_DIR)/userland.sum
$(HD_USERLAND): userland-commands
	@mkdir -p $(@D)
	@set -e; if [ -f os32-userland/Makefile ]; then \
	    commands=$$(cat os32-userland/commands); apps=$$(cat os32-userland/apps); \
	    for name in $$commands; do sha256sum build/out/os32-userland/ppc-powermac/$$name.bin os32-userland/$$name.1; done; \
	    for name in $$apps; do sha256sum build/out/os32-userland/ppc-powermac/$$name.bin; done; \
	fi > $@.tmp
	@if cmp -s $@.tmp $@; then rm $@.tmp; else mv $@.tmp $@; fi
$(HD_PKG_LIST): $(HD_USERLAND)
$(HD_PKG_LIST): tests/support/registry.py | guest-test-scripts
$(HD_PKG_LIST): build/out/messages.db $(HD_DATA) build/out/licenses/powermac-bsd.lz4 build/out/licenses/rust.lz4 build/out/licenses/newlib.lz4 lib/corejson/LICENSE lib/microtar/LICENSE $(KB_OUT)/splash.osri $(HD_MEDIA_FILES) $(KB_ELF) $(KB_SND_BINS) build/out/licenses/utils.lz4 docs/manpages $(wildcard docs/manpages/*.1) tools/ppc/root_pair.py tools/ppc/root_lz4_layout.py tools/ppc/install_packages.py tools/mkpkg.py tools/mkmod.py tools/module_schema.py sdk/include/os32/os32_kapi_shared.h \
  build/packages.yaml build/core.yaml userland/deploy.yaml tools/deploy_manifests.py $(GUI_FONT_FILES) $(GUI_FONT_G16) build/ppc-install-boot.mk
	python3 -B tools/mkpkg.py --plan build/packages.yaml --machine powermac --dir user=$(KB_SH_OUT) --dir out=$(KB_OUT) --dir bound=$(HD_DIR)/bound --output $(HD_DIR)
	python3 -B tools/ppc/install_packages.py $(wordlist 1,4,$(HD_MEDIA_FILES)) $(KB_ELF)
ifneq ($(PPC_C_GUI),1)
$(BOOT_ISO): $(HD_PKG_LIST) $(HD_MEDIA_FILES)
HD_MEDIA_ARGS = $(HD_MEDIA_FILES) $$(sed 's|^|$(HD_DIR)/|' $(HD_PKG_LIST))
endif
-include $(HD_OBJECTS:.o=.d) $(HD_LOADER:.o=.d) $(HD_DIR)/kernel.ld.d

# Publish the unpatched HFS template under its distribution name.
$(KB_OUT)/LOADER.ELF: $(HD_DIR)/LOADER.ELF build/ppc-install-boot.mk
	cp $< $@.tmp
	mv $@.tmp $@

# The Host Agent serves this product image under the install alias.
.PHONY: install-fixture
install-fixture: iso
	@mkdir -p "$(KB_OUT)/netcd"
	ln -sf "$(PUBLIC_INSTALL_ISO)" "$(KB_OUT)/netcd/install.iso"

.PHONY: install-inputs install-product-packages
install-product-packages: $(HD_PKG_LIST)

install-inputs: physical-install-elfs
	@case "$(INSTALL_INPUTS_DIR)" in /*) ;; *) echo 'INSTALL_INPUTS_DIR must be absolute' >&2; exit 1;; esac
	$(MAKE) IMAGE=powermac HD_SETTINGS_EPOCH=$(HD_SETTINGS_EPOCH) install-product-packages
	mkdir -p "$(INSTALL_INPUTS_DIR)"
	rm -f "$(INSTALL_INPUTS_DIR)"/*.PKG
	cp $(PPC_PHYSICAL_OUT)/LOADER.ELF "$(INSTALL_INPUTS_DIR)/LOADER.ELF"
	cp $(PPC_PHYSICAL_OUT)/PPCKERN.ELF "$(INSTALL_INPUTS_DIR)/PPCKERN.ELF"
	for f in $$(grep '\.PKG$$' $(HD_PKG_LIST)); do cp $(HD_DIR)/$$f "$(INSTALL_INPUTS_DIR)/$$f" || exit 1; done
