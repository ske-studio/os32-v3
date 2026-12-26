# Each Cargo invocation generates its own Rust constants in OUT_DIR.
MSG_HEADERS := $(addprefix build/out/gen/i18n/,msg_common.h msg_sh.h msg_cfg.h msg_mucom.h msg_inst.h $(addprefix msg_,$(addsuffix .h,$(APP_MSG_NAMES))))
build/out/messages.db $(MSG_HEADERS) &: tools/gen_messages.py assets/i18n/en.po assets/i18n/ja.po messages-force
	python3 $< --out build/out $(if $(wildcard os32-userland/Makefile),--also os32-userland)

.PHONY: messages-force

SHELL_MSG_OBJ := main.o cmd_base.o cmd_dir.o cmd_env.o cmd_file.o cmd_filer.o cmd_hdprep.o \
                 cmd_mnt.o cmd_pci.o cmd_script.o cmd_sys.o rshell.o cmd_fs_shared.o bootcfg.o
