# Each Cargo invocation generates its own Rust constants in OUT_DIR.
build/out/messages.db: tools/gen_messages.py assets/i18n/en.po assets/i18n/ja.po
	python3 $< --out $(@D)
