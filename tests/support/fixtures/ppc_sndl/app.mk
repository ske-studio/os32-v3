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
