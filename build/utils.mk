# 複数のソースから組むコマンド。オブジェクトはソースの階層を保つ。
APP_MULTI := fsck fdisk mplay
UTIL_OBJ := $(APP_OUT)/cmds/utils
APP_SRCS_mplay := $(wildcard userland/cmds/mplay/*.c)
APP_SRCS_fsck := $(wildcard lib/fsck_ext2fs/*.c lib/fsck_ext2fs/ufs/ext2fs/*.c userland/cmds/fsck/*.c)
APP_CF_fsck += -fsigned-char -Ilib/fsck_ext2fs -Iuserland/cmds/fsck -DFSCK_OS32
APP_LD_fsck := --wrap=main --wrap=pass1
$(UTIL_OBJ)/fsck/lib/%.o: private UTIL_FLAGS += -include userland/cmds/fsck/compat.h
$(addprefix $(UTIL_OBJ)/fsck/lib/fsck_ext2fs/,inode.o pass1.o): private UTIL_FLAGS += -DFSCK_MANDATORY_ALLOC

APP_SRCS_fdisk := sys/platform/$(PLATFORM)/fdisk_backend.c $(FDISK_SRC)
$(UTIL_OBJ)/fdisk/lib/pdisk/partition_map.o: private UTIL_FLAGS += -include userland/cmds/fdisk/pdisk_compat.h
