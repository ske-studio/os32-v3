PROBE := $(PPC_USER_OUT)/sndprobe
$(PROBE)/plain.o: private PPC_USER_FLAGS += -DPLAIN
$(PROBE)/%.o: tests/support/fixtures/ppc_sndl/app.c
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -Isys/include -c $< -o $@

$(PROBE)/gui.elf: private PPC_USER_LINK += --defsym=__os32_shlib_dependency=1
$(PROBE)/%.elf: $(PROBE)/%.o $(PPC_USER_CRT) $(PPC_USER_NANO) $(PPC_USER_OUT)/libos32sndl.a
	$(PPC_USER_LINK) -o $@ $(PPC_USER_CRT) $< $(PPC_USER_OUT)/libos32sndl.a $(PPC_USER_LIBS)

$(PROBE)/%.raw: $(PROBE)/%.elf
	$(OBJCOPY) -O binary $< $@

# Link the product About client with the sound stub, outside the deploy tree.
$(PROBE)/window.elf: $(PROBE)/window.o $(PPC_USER_CRT) $(PPC_GUI_CARGO)/powerpc-os32-none/release/libabout.a $(PPC_MSG_OBJ) $(PPC_GFX2) $(PPC_USER_NANO) $(PPC_USER_OUT)/libos32sndl.a
	$(PPC_USER_LINK) --wrap=main -o $@ $(PPC_USER_CRT) $< $(PPC_GUI_CARGO)/powerpc-os32-none/release/libabout.a $(PPC_MSG_OBJ) $(PPC_GFX2) $(PPC_USER_OUT)/libos32sndl.a $(PPC_USER_LIBS)

$(PROBE)/window.o: tests/support/fixtures/ppc_sndl/window.c
	@mkdir -p $(@D)
	$(CC) $(PPC_USER_FLAGS) -Isys/include -c $< -o $@

$(PROBE)/window.bin: $(PROBE)/window.raw $(PROBE)/window.elf sdk/mkos32x.py
	python3 -B sdk/mkos32x.py $< $@ --target $(SDK_TARGET) --elf $(PROBE)/window.elf
