SHELL_APPS := sh gshell
INSTALL_APPS := install cdinst

# install と cdinst は取付け先と配置計算を共有する。
INST_BUILD := $(SHELL_BUILD)/installer
INST_SRC := $(addprefix sys/platform/$(PLATFORM)/,$(INST_PLATFORM)) $(INST_FS) \
	userland/system/inst_stage2.c userland/lib/rt/pkg.c \
	userland/system/inst_hdd.c userland/system/inst_disk.c userland/shell/hdprep_plan.c sys/fs/ext2/ext2_layout.c
APP_SRCS_install := userland/system/install.c
APP_SRCS_cdinst := userland/system/cdinst.c
inst_objects = $(addprefix $(INST_BUILD)/,$(1:.c=.o))
INST_OBJ := $(call inst_objects,$(INST_SRC) $(APP_SRCS_install) $(APP_SRCS_cdinst))
$(INST_OBJ): $(INST_BUILD)/%.o: %.c $(APP_RULES) $(MSG_HEADERS) $(SDK_KAPI_HDR) $(PPC_INST_MUT_FILE) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(APP_CFLAGS_BASE) -Os -Ibuild/out/gen/i18n -Iuserland/lib/rt -Iuserland/system -DOS32_FEATURE_IDE=$(FEATURE_IDE) -c $(if $(filter $<,$(PPC_INST_MUT_SRC)),$(PPC_INST_MUT_FILE),$<) -o $@
APP_IN_install = $(call inst_objects,$(INST_SRC)) $(LIBMSG_OBJ)
APP_IN_cdinst = $(DBG_OBJ) $(APP_IN_install)
$(DBG_OBJ): userland/lib/rt/dbgserial.c userland/lib/rt/dbgserial.h $(SDK_KAPI_HDR) $(APP_RULES) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(APP_CFLAGS_BASE) -c $< -o $@
$(foreach n,$(INSTALL_APPS),$(eval $(call APP_ELF,$(n),$(INST_DIR)/$(n),$(call inst_objects,$(APP_SRCS_$(n))))))

# 常駐側と SHELL_AS_APP の .o を分ける。計測用の常駐側も別に置く。
RES_OBJDIR := $(if $(LANSTIM),$(RESIDENT_OUT),$(SHELL_BUILD))/resident
SH_OBJDIR := $(SHELL_BUILD)/sh_obj
SHELL_COMMON := $(filter-out userland/shell/lanbench_session.c,$(SHELL_SRC)) \
	$(addprefix sys/platform/$(PLATFORM)/,$(SHELL_PLATFORM)) sys/dev/pci/pci_decode.c sys/fs/pc98pt.c
RES_SRC := $(SHELL_COMMON) $(if $(LANSTIM),userland/shell/lanbench_session.c)
SHELL_OBJ := $(addprefix $(RES_OBJDIR)/,$(RES_SRC:.c=.o))
SH_OBJ := $(addprefix $(SH_OBJDIR)/,$(SHELL_COMMON:.c=.o))
SHELL_FLAGS := -Iuserland/shell $(INC_libos32filer) -Ibuild/out/gen/i18n -DOS32_FEATURE_IDE=$(FEATURE_IDE)
$(SH_OBJ): private SHELL_FLAGS += -DSHELL_AS_APP
$(SHELL_OBJ): private MUT_SRC := $(PPC_RES_MUT_SRC)
$(SHELL_OBJ): private MUT_FILE := $(PPC_RES_MUT_FILE)
$(filter %/rshell.o %/rshell_lan.o %/lanbench_session.o,$(SHELL_OBJ)): private SHELL_FLAGS += $(if $(LANSTIM),-DLANSTIM)

$(SHELL_OBJ): $(RES_OBJDIR)/%.o: %.c $(PPC_RES_MUT_FILE)
	$(SHELL_COMPILE)
$(filter %/rshell.o %/rshell_lan.o,$(SHELL_OBJ)): $(SHELL_MEASURE_DEP)
$(SH_OBJ): $(SH_OBJDIR)/%.o: %.c
	$(SHELL_COMPILE)
$(SHELL_OBJ) $(SH_OBJ): $(MSG_HEADERS) $(SDK_KAPI_HDR) $(APP_RULES) $(PPC_SH_MUT_FILE) | $(ABI_CONTRACT_ORDER)
define SHELL_COMPILE
@mkdir -p $(@D)
$(CC) $(APP_CFLAGS_BASE) $(SHELL_FLAGS) -c $(if $(filter $<,$(MUT_SRC)),$(MUT_FILE),$(if $(filter $<,$(PPC_SH_MUT_SRC)),$(PPC_SH_MUT_FILE),$<)) -o $@
endef
-include $(INST_OBJ:.o=.d) $(SHELL_OBJ:.o=.d) $(SH_OBJ:.o=.d)

APP_GRP_sh := $(FILER_DRAW_OBJ) $(LIBSAVE_OBJ) $(LIBMSG_OBJ)
$(eval $(call APP_ELF,sh,$(APP_OUT)/sh,$(SH_OBJ)))

$(eval $(call APP_CRT_RULE,resident/syscalls,sdk/crt/syscalls.c $(CRT_SYSCALLS_DEPS) userland/lib/rt/ls.c sdk/include/os32/ls.h))
$(eval $(call APP_CRT_RULE,resident/nano_adapter,$(CRT_SYSCALLS_DEPS)))
$(addprefix $(APP_CRT_DIR)/resident/,syscalls.o nano_adapter.o): private APP_CFLAGS_BASE += -DOS32_CRT_RESIDENT
$(SHELL_BUILD)/app_sys.ld: $(RES_SCRIPT) $(SHELL_LAYOUT)
	@mkdir -p $(@D)
	$(CC) -E -P -x c -I$(dir $(SHELL_LAYOUT)) $< -o $@

# gshell は独立した Cargo workspace。feature 切替で古い時刻の成果物が戻る。
GSHELL_DIR := userland/gshell
GSHELL_LIB := $(GSHELL_CARGO)/$(RUST_TARGET_JSON)/release/libgshell.a
GSHELL_FEATURE_STAMP := $(GSHELL_CARGO)/.os32-features
ifneq ($(LANSTIM),)
override GSHELL_FEATURES += lanstim
endif
$(GSHELL_LIB): app-cargo $(RUST_KAPI_RS)
	cd $(GSHELL_DIR) && $(GSHELL_ENV) $(APP_CARGO_ENV) OS32_SDK_TARGET=$(SDK_TARGET) RUSTC_WRAPPER=$(CURDIR)/sdk/rustc_stamp.py cargo build --release $(if $(GSHELL_FEATURES),--features "$(GSHELL_FEATURES)") $(call APP_CARGO_FLAGS,$(GSHELL_CARGO))
	@if [ "$$(cat $(GSHELL_FEATURE_STAMP) 2>/dev/null)" != "[$(GSHELL_FEATURES) $(PPC_GUI_TRIAL)]" ]; then \
		echo "[$(GSHELL_FEATURES) $(PPC_GUI_TRIAL)]" > $(GSHELL_FEATURE_STAMP); touch $@; fi

APP_GRP_shell := $(APP_GRP_sh)
APP_GRP_gshell := $(LIBMATH_OBJ) $(GFX2_OBJ) $(LIBCFG_OBJ) $(LIBMSG_OBJ) $(GSHELL_LIB)
APP_IN_shell := $(SHELL_OBJ)
APP_IN_gshell := $(filter %/bootcfg.o %/lanbench_session.o,$(SHELL_OBJ))
APP_LD_gshell := --allow-multiple-definition
$(RESIDENT_OUT)/shell.elf: $(APP_IN_shell) $(APP_GRP_shell)
$(RESIDENT_OUT)/gshell.elf: $(APP_IN_gshell) $(APP_GRP_gshell)
$(addprefix $(RESIDENT_OUT)/,shell.elf gshell.elf): $(SHELL_BUILD)/app_sys.ld $(RES_CRT)
	@mkdir -p $(@D)
	$(RES_LINK) $(APP_LD_$(@F:.elf=)) -o $@ $(RES_CRT) $(APP_IN_$(@F:.elf=)) --start-group $(APP_GRP_$(@F:.elf=)) --end-group -lc -lgcc

.PHONY: shell $(SHELL_APPS)
sh: $(APP_OUT)/sh.bin
shell: $(APP_OUT)/shell.bin
gshell: $(APP_OUT)/gshell.bin
