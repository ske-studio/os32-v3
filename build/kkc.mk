KKC_SPEC := $(abspath build/$(if $(filter ppc,$(ARCH)),powerpc-os32-kernel,i386-os32-opna-kernel).json)
KKC_DIR := $(abspath $(dir $(FEP_OUT))kkc/target)
KKC_ARCHIVE := $(KKC_DIR)/$(basename $(notdir $(KKC_SPEC)))/release/libos32_kkc.a
# B4: retain only the uncalled ABI entries measured by kkc_link until C takes over.
KKC_KEEP := -u kkc_feed -u kkc_convert -u kkc_exact -u kkc_text -u kkc_add_word -u kkc_cands -u kkc_head

$(KKC_ARCHIVE): $(shell find lib/os32_kkc -type f) $(KKC_SPEC) tools/kernel_rustc.py sdk/rustc_stamp.py sdk/target_profile.py sdk/os32_generations.py .cargo/config.toml build/kkc.mk rust-toolchain.toml
	PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_SDK_TARGET=$(ARCH)-$(PLATFORM)-kernel RUSTC_WRAPPER=$(CURDIR)/tools/kernel_rustc.py \
	    CARGO_TARGET_DIR="$(KKC_DIR)" cargo build --locked --release \
	    -Zjson-target-spec -Zbuild-std=core,compiler_builtins -Zbuild-std-features=compiler-builtins-mem \
	    --manifest-path lib/os32_kkc/Cargo.toml --target "$(KKC_SPEC)"

# 両機種で同じ版の辞書と連接表を使う。
build/out/kkc.dic build/out/kkc.con &: tools/kkc_build.py tools/fep_to_sqlite.py assets/mozc/id.def $(wildcard assets/mozc/*.xz) build/kkc.mk
	@mkdir -p build/out
	python3 -B tools/kkc_build.py -o build/out/kkc.dic build/out/kkc.con
