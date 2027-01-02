# ============================================================================
#  image.mk — D88/ISO イメージ生成
# ============================================================================

# FDD最小ブートイメージ (images/os32_boot.d88)
# HDDインストール用ブートFD。**中身は CD の BOOT + MINIMAL と同じ集合**で、
# build/packages.yaml の fd: から tools/mkpkg.py --fd-args が作る (FD だけに
# 要る LOADER.BIN / profile と、FAT の 8.3 に合わせた置き場所の違いもそこ)。
# ここに一覧を書かないこと — 2026-09-24 まで FDD_MIN_CMDS を手で持っていて
# CD の MINIMAL とずれていた。実物で集合を照合する旧検査は撤去済み。ここを変更する際に tests/ に検査を追加する。
# 2hd と 1.44MB で 1 つを使う。$(1) = LOADER.BIN のもと。
PC98_LICENSES := $(addprefix build/out/licenses/,pc98-drivers.lz4 newlib.lz4 rust.lz4)
deploy deploy-u3 deploy-kernel deploy-nhd: $(PC98_LICENSES) build/out/licenses/utils.lz4
FDD_IMAGE_DEPS = $(PC98_LICENSES) boot $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES) programs unicode_bin \
                 $(BUILD_OUT)/settings.db assets-deployed build/packages.yaml \
                 userland/deploy.yaml build/core.yaml tools/mkpkg.py
all packages deploy deploy-u3 deploy-kernel deploy-nhd: $(BUILD_OUT)/rescue.img

$(BUILD_OUT)/rescue.img: $(FDD_IMAGE_DEPS) build/out/licenses/utils.lz4 assets/rescue-netcd.cfg tools/mkroot_image.py tools/mkrescue.py
	python3 -B tools/mkroot_image.py --plan build/packages.yaml --fd --rescue --fixed-dates --out $(BUILD_OUT)/rescue.iso
	python3 -B tools/mkrescue.py $(BUILD_OUT)/vmkernel.lz4 $(BUILD_OUT)/rescue.iso $@

define FDD_IMAGE_ARGS
args=$$(python3 tools/mkpkg.py --plan build/packages.yaml --base . --fd-args --fd-loader $(1)) || exit 1
endef

images/os32_boot.d88: $(FDD_IMAGE_DEPS)
	@mkdir -p images
	@echo "=== Building OS32 minimal FDD image (images/os32_boot.d88) ==="
	@$(call FDD_IMAGE_ARGS,boot/loader_fat_new.bin); \
	python3 tools/mkfat12.py -o images/os32_boot.img -b boot/boot_fat.bin -d images/os32_boot.d88 --boot-budget --tree $$args

# --- 1.44MB 版 (生イメージ) ---
# **D88 にしない。** 1.44MB の D88 は fd_type=0x21 かつ全セクタの rpm_flg=1 が
# 要り、tools/mkd88.py はまだ書けない。NP21/W は 1,474,560 バイトちょうどの
# 生イメージをサイズで 1.44MB と判定する (src/diskimage/fd/fdd_xdf.c の表)。
images/os32_boot144.img: $(FDD_IMAGE_DEPS)
	@mkdir -p images
	@echo "=== Building OS32 1.44MB FDD image (images/os32_boot144.img) ==="
	@$(call FDD_IMAGE_ARGS,boot/loader_fat144.bin); \
	python3 tools/mkfat12.py -g 144 -o images/os32_boot144.img -b boot/boot_fat144.bin --boot-budget --tree $$args
	@SIZE=$$(stat -c%s images/os32_boot144.img); \
	if [ "$$SIZE" != "1474560" ]; then \
		echo "ERROR: $$SIZE バイト。NP21/W は 1474560 ちょうどでないと 1.44MB と見ない"; \
		exit 1; \
	fi

fd144: images/os32_boot144.img
.PHONY: fd144

# パッケージ / ISO生成
# 中身は配備マニフェスト (build/core.yaml + userland/deploy.yaml) のタグから
# 決める (構成は build/packages.yaml)。mkpkg は登録ファイルの欠損をエラーに
# するので、配備マニフェストが挙げる成果物をすべて依存に結ぶ (clean 後の単独
# `make iso` や `make -j` でも欠損で落ちないように)。settings.db は媒体だけ、
# settings.v2.fixture は DEBUG が持つ。出力先の古い *.PKG は mkpkg が消す
# (ISO は packages/ を丸ごと焼くので、名前の変わった PKG が残らないように)。
packages: userland-commands apps $(PC98_LICENSES) build/out/licenses/utils.lz4 programs boot $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES) unicode_bin \
          $(BUILD_OUT)/settings.db $(BUILD_OUT)/settings.v2.fixture \
          assets-deployed
	python3 tools/mkpkg.py --plan build/packages.yaml --output packages/ --base .

# Use the build comparison epoch when the caller supplies none.
INSTALL_ISO_EPOCH = $(or $(SOURCE_DATE_EPOCH),946684800)
pc98-dev-iso: packages
	@mkdir -p images
	SOURCE_DATE_EPOCH=$(INSTALL_ISO_EPOCH) xorriso -as mkisofs --set_all_file_dates "=$(INSTALL_ISO_EPOCH)" -o images/os32_install_pc98dev.iso -V OS32_INSTALL -input-charset utf-8 -R -graft-points PC98=packages/

INSTALL_PPC_INPUTS := $(abspath build/out/install-inputs)
.PHONY: pc98-dev-iso dist-iso install-ppc-inputs
iso: dist-iso
install-ppc-inputs: require-userland packages
	+$(MEDIA_MAKE) ARCH=ppc PLATFORM=powermac IMAGE=powermac INSTALL_INPUTS_DIR="$(INSTALL_PPC_INPUTS)" install-inputs

dist-iso: install-ppc-inputs
	@mkdir -p images
	SOURCE_DATE_EPOCH=$(INSTALL_ISO_EPOCH) python3 -B tools/ppc/boot_media.py unified images/os32_install.iso packages "$(INSTALL_PPC_INPUTS)"

# イメージクリーン
clean-images:
	rm -f packages/*.PKG images/os32_install.iso os32_boot.img os32_boot.d88
	rm -rf images

.PHONY: packages iso clean-images

# Private trial disk and resident shell, isolated from the normal x86 artifacts.
.PHONY: pc98-in2-gui-image
pc98-in2-gui-image:
	python3 -B tools/pc98_in2_image.py --out $(abspath $(BUILD_OUT)/pc98-in2-gui) $(if $(MUTANT),--mutant "$(MUTANT)")

$(BUILD_OUT)/gui_stub.o: sdk/gui/stub.c sdk/include/os32/os32_gui_client.h sdk/include/os32/os32_gui_shared.h sdk/include/os32/os32_kapi_shared.h sdk/include/os32/os32_generations.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(PROGRAM_FLAGS) -c $< -o $@

userland/ppc/guiprob.elf: userland/ppc/guiprob.c userland/ppc/guiprob_exclusive.h sdk/link/app.ld $(CRT0_OBJ) $(BUILD_OUT)/gui_stub.o
	$(CC) $(PROGRAM_FLAGS) -DC_GUI_ACCEPT -c $< -o userland/ppc/guiprob.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) userland/ppc/guiprob.o $(BUILD_OUT)/gui_stub.o -lc -lgcc
