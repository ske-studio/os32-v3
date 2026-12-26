include build/opna.mk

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

userland/libos32snd.elf userland/libos32snd.alt.elf: $(SND_DIR)/header.o $(SND_OBJ) sdk/link/shlib.ld build/os32snd.mk
	$(LD) -m elf_i386 $(SHLIB_LDFLAGS) -T sdk/link/shlib.ld --nmagic --gc-sections \
	    $(addprefix -u ,$(SND_INTERNAL)) -o $@ $(filter %.o,$^)

userland/libos32snd.alt.elf: private SHLIB_LDFLAGS = --defsym=__os32_shlib_base=$(SHLIB_ALT_BASE)
userland/libos32snd.raw userland/libos32snd.alt.raw: %.raw: %.elf
	$(OBJCOPY) -O binary $< $@

userland/libos32snd.shlib: userland/libos32snd.raw userland/libos32snd.alt.raw userland/libos32snd.elf tools/mkshlib.py sdk/os32x_hdr.py sdk/os32_generations.py $(SND_DIR)/entries.inc sdk/include/os32/os32_sndl_table.h
	python3 tools/mkshlib.py $< $@ --elf userland/libos32snd.elf --alt userland/libos32snd.alt.raw --entries $(SND_DIR)/entries.inc

programs: userland/libos32snd.shlib


.PHONY: clean-os32snd
clean-programs: clean-os32snd
clean-os32snd:
	rm -f $(SND_OBJ) $(SND_OBJ:.o=.d) $(SND_DIR)/header.o $(addprefix userland/libos32snd.,elf raw alt.elf alt.raw shlib)
	rm -f userland/libos32snd.inputs.json userland/libos32snd.alt.inputs.json
