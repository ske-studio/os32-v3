ifndef UTIL_DEST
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
else
APP_DIR_fsck := userland/cmds
UTIL_APPS += $(UTIL_DEST)/fsck
FSCK_DIR := $(UTIL_OBJ)/fsck
FSCK_SRC := $(wildcard lib/fsck_ext2fs/*.c lib/fsck_ext2fs/ufs/ext2fs/*.c userland/cmds/fsck/*.c)
ifeq ($(PLATFORM),powermac)
FSCK_SRC += userland/lib/msg/os32_msg_printf.c
endif
FSCK_OBJ := $(addprefix $(FSCK_DIR)/,$(FSCK_SRC:.c=.o))
UTIL_OBJECTS += $(FSCK_OBJ)
FSCK_MSG = $(if $(filter powermac,$(PLATFORM)),$(PPC_MSG_OBJ),$(LIBMSG_OBJ))
$(FSCK_DIR)/lib/%.o: private FSCK_FLAGS += -include userland/cmds/fsck/compat.h
$(addprefix $(FSCK_DIR)/lib/fsck_ext2fs/,inode.o pass1.o): private FSCK_FLAGS += -DFSCK_MANDATORY_ALLOC
$(FSCK_OBJ): $(FSCK_DIR)/%.o: %.c build/fsck.mk build/out/gen/i18n/msg_fsck.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(UTIL_CFLAGS) $(UTIL_FLAGS) -fsigned-char -Ilib/fsck_ext2fs -Iuserland/cmds/fsck -Iuserland/lib -Ibuild/out/gen/i18n -DFSCK_OS32 $(FSCK_FLAGS) -c $< -o $@
-include $(FSCK_OBJ:.o=.d)
$(UTIL_DEST)/fsck.elf: $(FSCK_OBJ) $(UTIL_CRT) $(SDK_TARGET_APP_LINK) $(FSCK_MSG)
	$(UTIL_LINK) --wrap=main --wrap=pass1 -o $@ $(UTIL_CRT) $(FSCK_OBJ) $(FSCK_MSG) $(UTIL_LIBS)
endif
