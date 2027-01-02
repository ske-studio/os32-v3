# ============================================================================
#  PC-9801 OS32 Makefile for GCC/NASM
#
#  リファクタリング版: build/*.mk による分割構成
#
#  主要ターゲット:
#    make all          全ビルド (カーネル + プログラム + イメージ)
#    make kernel       カーネル + SQLite のみ
#    make libs         全ユーザー空間ライブラリのみ
#    make programs     全外部プログラム
#    make boot         ブートローダーのみ
#    make deploy       HostDrvデプロイ
#    make deploy-kernel NHDブート領域書き込み
#    make clean        全クリーン
#
#  個別ターゲット:
#    make lib-<name>   個別ライブラリ (例: make lib-libos32math)
#    make <test_name>  個別テスト (例: make econ_test)
# ============================================================================

# ----------------------------------------------------------------------------
#  並列ビルド (2026-09-17)
#
#  既定で CPU の数だけ並べる。実測 (16 コア): kernel 23.7 秒 → 11.8 秒、
#  all 70.1 秒 → 31.0 秒。`make -j1` と書けば従来どおり逐次になる。
#
# ----------------------------------------------------------------------------
OS32_NPROC := $(shell nproc 2>/dev/null || echo 1)
ifeq ($(filter -j%,$(MAKEFLAGS)),)
  MAKEFLAGS += -j$(OS32_NPROC)
endif

.DEFAULT_GOAL := all

# 環境変数を .env ファイルから読み込み (存在する場合)
-include .env

# Public media always uses the two product profiles. Keep the caller's
# jobserver, toolchains and build identity when switching architecture.
# Forward host tools, caches, build identity and license acceptance explicitly.
# Product configuration comes exclusively from the arguments at the call site.
MEDIA_ENV = PATH HOME TMPDIR USER LANG LC_ALL TZ CROSS_DIR PPC_CROSS_DIR \
            SOURCE_DATE_EPOCH OS32_BUILD_COMMIT OS32_ACCEPT_IPA_LICENSE \
            CCACHE_DIR CCACHE_MAXSIZE CCACHE_TEMPDIR CARGO_HOME RUSTUP_HOME LIBFAKETIME
MEDIA_MAKE = env -i $(foreach v,$(MEDIA_ENV),$(if $(filter-out undefined,$(origin $(v))),$(v)="$($(v))")) MAKEFLAGS='$(filter -j% --jobserver%,$(MAKEFLAGS))' $(MAKE)

# Carry an explicit image override through both halves of the unified CD build.
ifeq ($(origin SPLASH_OSRI),command line)
MEDIA_MAKE += SPLASH_OSRI="$(SPLASH_OSRI)"
endif

# === サブ Makefile のインクルード ===
include build/config.mk

# clean の後で依存ファイルと生成物の有無を読み直す。各段の並列数は引き継ぐ。
ifeq ($(MAKECMDGOALS),clean all)
.PHONY: clean all
all: clean
	$(MAKE) all

clean:
ifeq ($(ARCH)/$(PLATFORM),ppc/powermac)
	# PowerMac には単独の clean がない。既定の像 (IMAGE=powermac) の製品とユーザー空間の出力を消す。
	rm -rf build/out/ppc-powermac build/out/opna/ppc build/sdk-ppc build/out/os32-userland/ppc-powermac build/out/os32-apps/ppc-powermac build/out/external/ppc-powermac
else
	$(MAKE) clean
endif
else
ifeq ($(ARCH),x86)
BUILD_ID_SRC = $(BUILD_OUT)/build_id.c
include build/build-id.mk
ABI_CONTRACT_ORDER := abi-contract-probe
endif
# 製品の規則。TARGET_MK は試験が写しを差し替える時だけ与える。
TARGET_MK ?= build/targets/$(ARCH)-$(PLATFORM).mk
include $(TARGET_MK)

.PHONY: guest-test-scripts
programs: guest-test-scripts
guest-test-scripts:
	python3 -B tools/deploy_manifests.py --scripts $(PLATFORM) $(if $(KB_OUT),$(KB_OUT),$(BUILD_OUT))
# PowerPC の道具の置き場の既定 (build/kkc.mk・build/sdk.mk も読む)。
PPC_CROSS_DIR ?= /home/hight/opt/cross-ppc
include build/abi_contract.mk

# Both targets distribute the same independent-block LZ4 frames, compressed as
# small as LZ4 allows because the 2HD boot floppy carries them.
build/out/licenses/%.lz4: LICENSES/%.txt Makefile
	@mkdir -p $(@D)
	python3 -c 'from pathlib import Path; import lz4.frame; Path("$@").write_bytes(lz4.frame.compress(Path("$<").read_bytes(), block_linked=False, store_size=True, block_size=lz4.frame.BLOCKSIZE_MAX256KB, compression_level=lz4.frame.COMPRESSIONLEVEL_MAX))'

# ドキュメントを Windows 側 (C:\WATCOM\docs\os32) へミラー / 逆方向は tools/sync_hwdocs.sh
.PHONY: docs-gen docs-win

docs-gen:
	python3 tools/gen_memmap.py --write

docs-win:
	sh tools/sync_docs_to_win.sh

# D35: retain the checked link inputs and final ELF for packaging/manifest.
.PRECIOUS: %.elf
endif
