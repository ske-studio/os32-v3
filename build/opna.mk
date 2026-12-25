ifeq ($(PLATFORM),pc98)
OPNA_KERNEL_TARGET := $(abspath build/i386-os32-opna-kernel.json)
OPNA_KERNEL_DIR := $(abspath $(BUILD_OUT)/opna/kernel/target)
OPNA_KERNEL_ARCHIVE := $(OPNA_KERNEL_DIR)/i386-os32-opna-kernel/release/libos32_opna.a

$(BUILD_OUT)/fm/fm.elf $(BUILD_OUT)/opna/opna.elf: $(OPNA_KERNEL_ARCHIVE) $(OPNA_KERNEL_DIR)/layout.ok

OPNA_ENV := OS32_SDK_TARGET=x86-pc98-opna-kernel
OPNA_WRAPPER := tools/opna_rustc.py
else
OPNA_KERNEL_TARGET := $(abspath build/powerpc-os32-kernel.json)
OPNA_KERNEL_DIR := $(abspath build/out/opna/ppc/target)
OPNA_KERNEL_ARCHIVE := $(OPNA_KERNEL_DIR)/powerpc-os32-kernel/release/libos32_opna.a
OPNA_ENV := PATH="$(PPC_CROSS_DIR)/bin:$$PATH" OS32_SDK_TARGET=ppc-powermac-kernel
OPNA_WRAPPER := tools/kernel_rustc.py
OPNA_FEATURES := compiler-builtins-mem
OPNA_COPY := --objcopy "$(KB_OBJCOPY)"
$(KB_OUT)/opna/opna.elf: $(OPNA_KERNEL_DIR)/layout.ok
endif

$(OPNA_KERNEL_ARCHIVE): $(wildcard lib/os32_opna/src/*.rs) lib/os32_opna/Cargo.toml lib/os32_opna/Cargo.lock $(OPNA_KERNEL_TARGET) $(OPNA_WRAPPER) sdk/rustc_stamp.py sdk/target_profile.py sdk/os32_generations.py .cargo/config.toml build/opna.mk rust-toolchain.toml
	$(OPNA_ENV) RUSTC_WRAPPER=$(CURDIR)/$(OPNA_WRAPPER) \
	    CARGO_TARGET_DIR="$(OPNA_KERNEL_DIR)" cargo build --locked --release \
	    -Zjson-target-spec -Zbuild-std=core,compiler_builtins -Zbuild-std-features=$(OPNA_FEATURES) \
	    --manifest-path lib/os32_opna/Cargo.toml --features kernel --target "$(OPNA_KERNEL_TARGET)"

$(OPNA_KERNEL_DIR)/layout.ok: $(OPNA_KERNEL_ARCHIVE) tools/gen_opna_layout.py lib/os32_opna/opna_layout.h
	python3 -B tools/gen_opna_layout.py "$(dir $(OPNA_KERNEL_ARCHIVE))deps" --target "$(OPNA_KERNEL_TARGET)" $(OPNA_COPY)
	@touch $@
