# Resident PC-98 build. Keep one render entry alive for link verification.
OPNA_KERNEL_TARGET := $(abspath build/i386-os32-opna-kernel.json)
OPNA_KERNEL_DIR := $(abspath $(BUILD_OUT)/opna/kernel/target)
OPNA_KERNEL_ARCHIVE := $(OPNA_KERNEL_DIR)/i386-os32-opna-kernel/release/libos32_opna.a
OPNA_KERNEL_LINK = -u opna_render_span $(OPNA_KERNEL_ARCHIVE)

$(BUILD_OUT)/fm/fm.elf $(BUILD_OUT)/kernel.elf $(R1_OUT)/kernel.elf: $(OPNA_KERNEL_ARCHIVE) $(OPNA_KERNEL_DIR)/layout.ok

$(OPNA_KERNEL_ARCHIVE): $(wildcard lib/os32_opna/src/*.rs) lib/os32_opna/Cargo.toml lib/os32_opna/Cargo.lock $(OPNA_KERNEL_TARGET) tools/opna_rustc.py sdk/rustc_stamp.py sdk/target_profile.py sdk/os32_generations.py .cargo/config.toml build/os32snd.mk
	OS32_SDK_TARGET=x86-pc98-opna-kernel RUSTC_WRAPPER=$(CURDIR)/tools/opna_rustc.py \
	    CARGO_TARGET_DIR="$(OPNA_KERNEL_DIR)" cargo build --locked --release \
	    -Zjson-target-spec -Zbuild-std=core,compiler_builtins -Zbuild-std-features= \
	    --manifest-path lib/os32_opna/Cargo.toml --features kernel --target "$(OPNA_KERNEL_TARGET)"

$(OPNA_KERNEL_DIR)/layout.ok: $(OPNA_KERNEL_ARCHIVE) tools/gen_opna_layout.py lib/os32_opna/opna_layout.h
	python3 -B tools/gen_opna_layout.py "$(dir $(OPNA_KERNEL_ARCHIVE))deps" --target "$(OPNA_KERNEL_TARGET)"
	@touch $@

SND_DIR := userland/lib/snd
SND_OBJ := $(SND_DIR)/mix.o $(SND_DIR)/render.o $(SND_DIR)/pump.o $(SND_DIR)/chip.o
SND_OBJ += $(SND_DIR)/midi.o $(SND_DIR)/midi_host.o $(SND_DIR)/divdi3_pic.o
$(SND_DIR)/midi.o $(SND_DIR)/midi_host.o: $(SND_DIR)/midi_int.h $(SND_DIR)/live.h sdk/include/os32/sndl.h
ALL_LIB_OBJ += $(SND_OBJ)
# L2/L3 call these private interfaces inside the shared library.
SND_INTERNAL := sndl_mix_render sndl_mix_finish sndl_mix_played sndl_mix_position

$(SND_DIR)/divdi3_pic.o: lib/divdi3.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -fPIC -ffunction-sections -c $< -o $@

$(filter-out $(SND_DIR)/divdi3_pic.o,$(SND_OBJ)): $(SND_DIR)/%.o: $(SND_DIR)/%.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) -fPIC -ffunction-sections -c $< -o $@

$(SND_DIR)/header.o: $(SND_DIR)/header.asm $(SND_DIR)/entries.inc sdk/crt/generations.inc
	nasm -f elf32 $< -o $@

userland/libos32snd.elf: $(SND_DIR)/header.o $(SND_OBJ) sdk/link/shlib.ld build/os32snd.mk
	$(LD) -m elf_i386 --defsym=__os32_sound_image=1 -T sdk/link/shlib.ld --nmagic --gc-sections \
	    $(addprefix -u ,$(SND_INTERNAL)) -o $@ $(filter %.o,$^)

userland/libos32snd.raw: userland/libos32snd.elf
	$(OBJCOPY) -O binary $< $@

userland/libos32snd.shlib: userland/libos32snd.raw userland/libos32snd.elf tools/mkshlib.py sdk/os32x_hdr.py sdk/os32_generations.py $(SND_DIR)/entries.inc sdk/include/os32/os32_sndl_table.h
	python3 tools/mkshlib.py $< $@ --elf userland/libos32snd.elf --entries $(SND_DIR)/entries.inc

programs: userland/libos32snd.shlib


.PHONY: clean-os32snd
clean-programs: clean-os32snd
clean-os32snd:
	rm -f $(SND_OBJ) $(SND_OBJ:.o=.d) $(SND_DIR)/header.o $(addprefix userland/libos32snd.,elf raw shlib)
	rm -f userland/libos32snd.inputs.json
