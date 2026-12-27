# S1 standalone link against the file-backed host device.
vendor := lib/fsck_ext2fs
bridge := userland/cmds/fsck
fixture := tests/support/fixtures/fsck_ext2_host
sources := $(wildcard $(vendor)/*.c $(vendor)/ufs/ext2fs/*.c $(bridge)/fsck_main.c $(bridge)/fsck_util.c) \
           $(fixture)/device.c
objects := $(addprefix $(out)/,$(sources:.c=.o))
flags := -Os -std=gnu11 -ffunction-sections -fdata-sections -fsigned-char -I.
ifeq ($(config),pc98)
cc := $(CROSS_DIR)/bin/i386-elf-gcc
flags += -march=i386
else
cc := $(PPC_CROSS_DIR)/bin/powerpc-elf-gcc
flags += -mcpu=750 -mhard-float -mcall-sysv -mno-eabi
endif

$(out)/fsck.elf: $(objects)
	$(cc) $(flags) -nostdlib -Wl,--gc-sections,--wrap=main,--wrap=pass1,--wrap=malloc,--wrap=fsck_must_malloc $^ -lc -lgcc -o $@

$(out)/$(bridge)/%.o: flags += -I$(bridge) -I$(vendor)
$(out)/$(vendor)/%.o: flags += -I$(vendor) -I$(bridge) -include $(bridge)/compat.h
$(out)/$(vendor)/inode.o $(out)/$(vendor)/pass1.o: flags += -DFSCK_MANDATORY_ALLOC
$(out)/%.o: %.c
	@mkdir -p $(@D)
	$(cc) $(flags) -c $< -o $@
