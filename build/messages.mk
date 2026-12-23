# Each Cargo invocation generates its own Rust constants in OUT_DIR.
MSG_HEADERS := $(addprefix build/out/gen/i18n/,msg_common.h msg_sh.h msg_cfg.h)
build/out/messages.db $(MSG_HEADERS) &: tools/gen_messages.py assets/i18n/en.po assets/i18n/ja.po
	python3 $< --out build/out
