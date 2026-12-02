RHYTHM_INPUT = lib/mucom88/rhythm
RHYTHM_WAV = $(addprefix $(RHYTHM_INPUT)/2608_,$(addsuffix .WAV,BD SD TOP HH TOM RIM))
build/out/rhythm.pak: tools/pack_opna_rhythm.py $(RHYTHM_WAV)
	@mkdir -p $(dir $@)
	python3 $< $(RHYTHM_INPUT) $@
