UTIL_APPS := $(addprefix $(UTIL_DEST)/,$(UTIL_NAMES))
UTIL_SBASE := $(wildcard lib/sbase/libutil/*.c lib/sbase/libutf/*.c)
UTIL_ZLIB := $(wildcard lib/zlib/*.c)
UTIL_OBJ := $(UTIL_DEST)/utils
UTIL_FLAGS := -I. -Os -ffunction-sections -fdata-sections -MMD -MP
UTIL_SRC := $(UTIL_SBASE) $(UTIL_ZLIB) $(wildcard lib/nkf/*.c) lib/zlib/test/minigzip.c userland/cmds/utils/gunzip.c $(addprefix lib/sbase/,$(addsuffix .c,$(SBASE_NAMES)))
UTIL_SRC += userland/cmds/utils/yield_read.c
UTIL_OBJECTS := $(addprefix $(UTIL_OBJ)/,$(UTIL_SRC:.c=.o))
$(UTIL_OBJ)/lib/sbase/%.o: private UTIL_FLAGS += -include userland/cmds/utils/compat.h
$(addprefix $(UTIL_OBJ)/lib/sbase/,cmp.o cksum.o printf.o od.o): private UTIL_FLAGS += -include userland/cmds/utils/format.h
$(addprefix $(UTIL_OBJ)/lib/sbase/,md5sum.o sha256sum.o) $(UTIL_OBJ)/lib/zlib/test/minigzip.o: private UTIL_FLAGS += -include userland/cmds/utils/largefile.h
$(UTIL_OBJ)/lib/sbase/uuencode.o: private UTIL_FLAGS += -include userland/cmds/utils/uuencode.h
$(UTIL_OBJ)/lib/nkf/%.o: private UTIL_FLAGS += -include userland/cmds/utils/nkf.h
$(UTIL_OBJ)/lib/zlib/%.o: private UTIL_FLAGS += -Ilib/zlib -DHAVE_UNISTD_H
$(UTIL_OBJ)/lib/zlib/gzwrite.o: private UTIL_FLAGS += -include userland/cmds/utils/zlib.h
$(UTIL_OBJECTS): $(UTIL_OBJ)/%.o: %.c build/utils.mk | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(UTIL_CFLAGS) $(UTIL_FLAGS) -c $< -o $@
-include $(UTIL_OBJECTS:.o=.d)

$(addprefix $(UTIL_DEST)/,$(addsuffix .elf,$(SBASE_NAMES))): $(UTIL_DEST)/%.elf: $(UTIL_OBJ)/lib/sbase/%.o $(addprefix $(UTIL_OBJ)/,$(UTIL_SBASE:.c=.o))
UTIL_YIELD := $(addprefix $(UTIL_DEST)/,cmp.elf cksum.elf md5sum.elf sha256sum.elf)
$(UTIL_YIELD): private UTIL_WRAP := --wrap=read --wrap=_read
$(UTIL_YIELD): $(UTIL_OBJ)/userland/cmds/utils/yield_read.o
$(UTIL_DEST)/gunzip.elf: private UTIL_WRAP := --wrap=main
$(UTIL_DEST)/gunzip.elf: $(UTIL_OBJ)/userland/cmds/utils/gunzip.o
$(UTIL_DEST)/gzip.elf $(UTIL_DEST)/gunzip.elf: $(UTIL_OBJ)/lib/zlib/test/minigzip.o $(addprefix $(UTIL_OBJ)/,$(UTIL_ZLIB:.c=.o))
$(UTIL_DEST)/nkf.elf: $(UTIL_OBJ)/lib/nkf/nkf.o $(UTIL_OBJ)/lib/nkf/utf8tbl.o
$(UTIL_DEST)/seq.elf $(UTIL_DEST)/printf.elf: private UTIL_FLOAT := -u _printf_float
$(addsuffix .elf,$(UTIL_APPS)): $(UTIL_CRT) $(SDK_TARGET_APP_LINK)
	$(UTIL_LINK) $(UTIL_WRAP) $(UTIL_FLOAT) -o $@ $(UTIL_CRT) $(filter $(UTIL_OBJ)/%.o,$^) $(UTIL_LIBS)
