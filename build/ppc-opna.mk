# SH 構成で共用する整数専用の常駐 OPNA。
PPC_OPNA_SPEC := $(abspath build/powerpc-os32-kernel.json)
PPC_OPNA_DIR := $(abspath build/out/opna/ppc/target)
PPC_OPNA_ARCHIVE := $(PPC_OPNA_DIR)/powerpc-os32-kernel/release/libos32_opna.a

$(PPC_OPNA_ARCHIVE): $(wildcard lib/os32_opna/src/*.rs) lib/os32_opna/Cargo.toml lib/os32_opna/Cargo.lock $(PPC_OPNA_SPEC) tools/kernel_rustc.py sdk/rustc_stamp.py sdk/target_profile.py sdk/os32_generations.py .cargo/config.toml build/ppc-opna.mk rust-toolchain.toml
	PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_SDK_TARGET=ppc-powermac-kernel RUSTC_WRAPPER=$(CURDIR)/tools/kernel_rustc.py \
	    CARGO_TARGET_DIR="$(PPC_OPNA_DIR)" cargo build --locked --release \
	    -Zjson-target-spec -Zbuild-std=core,compiler_builtins -Zbuild-std-features=compiler-builtins-mem \
	    --manifest-path lib/os32_opna/Cargo.toml --features kernel --target "$(PPC_OPNA_SPEC)"

$(PPC_OPNA_DIR)/layout.ok: $(PPC_OPNA_ARCHIVE) tools/gen_opna_layout.py lib/os32_opna/opna_layout.h
	python3 -B tools/gen_opna_layout.py "$(dir $(PPC_OPNA_ARCHIVE))deps" --target "$(PPC_OPNA_SPEC)" --objcopy "$(KB_OBJCOPY)"
	@touch $@

$(KB_ELF) $(KB_PAIR_OUTPUT): $(PPC_OPNA_DIR)/layout.ok
KB_EXTRA += $(PPC_OPNA_ARCHIVE)
KB_KEEP_OPNA := -Wl,--undefined=opna_render_span
