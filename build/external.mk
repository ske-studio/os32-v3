# === 外部リポジトリ (git submodule) ===
# apps/ = ske-studio/os32-apps、game/ = ske-studio/os32-game。どちらも SDK だけで
# ビルドする独立リポジトリで、ここは SDK とクロスコンパイラの場所を渡して呼ぶだけ。
# 検証した組み合わせは submodule のポインタとして os32 のコミットに残る。
# EXT_OUT が空ならソースの隣に作る (PC-98 の配備定義が読む所)。
EXT_OUT ?=
EXT_MAKEFLAGS = OS32_TARGET=$(SDK_TARGET) OS32_SDK=$(abspath $(SDK_OUT)) CROSS_DIR=$(CROSS_DIR) PPC_CROSS_DIR=$(PPC_CROSS_DIR)
ext_out = $(if $(EXT_OUT),OUT=$(abspath $(EXT_OUT))/$(1))

.PHONY: apps game
apps game: sdk
	@[ -f $@/Makefile ] || { echo "ERROR: $@/ is empty — run: git submodule update --init $@"; exit 1; }
	@$(EXT_BEGIN)
	$(MAKE) -C $@ $(EXT_MAKEFLAGS) $(call ext_out,$@) all
