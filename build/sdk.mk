# ============================================================================
#  sdk.mk — OS32 SDK の staging
#
#  外部プログラムが OS32 向けにビルドするために必要なものだけを
#  build/sdk/ または build/sdk-ppc/ に固める。ここに入っていないものに依存するプログラムは、
#  リポジトリを分割したときにビルドできなくなる。
# ============================================================================

SDK_OUT ?= build/sdk

.PHONY: apps userland-commands require-userland
ifneq ($(wildcard os32-userland/Makefile),)
userland-commands: sdk
# make -n expands recursive makes before the SDK exists.
ifeq ($(findstring n,$(firstword -$(MAKEFLAGS))),)
	$(MAKE) -C os32-userland OS32_TARGET=$(SDK_TARGET) OS32_SDK=$(abspath $(SDK_OUT)) \
	    CROSS_DIR=$(CROSS_DIR) PPC_CROSS_DIR=$(PPC_CROSS_DIR) OUT=$(abspath build/out/os32-userland/$(SDK_TARGET))
endif
else
userland-commands:
	@echo 'os32-userland missing: omitting external commands, manuals and GUI apps'
MISSING_USERLAND += os32-userland
endif

ifneq ($(wildcard apps/Makefile),)
apps: sdk
ifeq ($(findstring n,$(firstword -$(MAKEFLAGS))),)
	$(MAKE) -C apps OS32_TARGET=$(SDK_TARGET) OS32_SDK=$(abspath $(SDK_OUT)) \
	    CROSS_DIR=$(CROSS_DIR) PPC_CROSS_DIR=$(PPC_CROSS_DIR) OUT=$(abspath build/out/os32-apps/$(SDK_TARGET)) all
endif
else
apps:
	@echo 'apps missing: omitting edit, viewers and samples'
MISSING_USERLAND += apps
endif

ifdef MISSING_USERLAND
require-userland:
	@echo 'Run git submodule update --init $(MISSING_USERLAND)' >&2
	@exit 1
endif

# 公開ヘッダを SDK に載せるプラットフォームライブラリ。
# rt/ は "rt/dbgserial.h" 形式で引くので別扱い (下のルール参照)。
SDK_LIB_HEADER_DIRS = math gfx db input asset tilemap filer mgx save ecs cfg mmtime

# kapi.json の version が KAPI バージョンの唯一の情報源。
# ヘッダ・Rust バインディング・ドキュメントはすべてここから導出する。
KAPI_VERSION := $(shell python3 -c "import json;print(json.load(open('sdk/kapi.json'))['version'])")

SDK_ARCHIVES = $(ALL_LIB_ARCHIVES) $(SDK_PLATFORM_ARCHIVES) $(NANO_LIB)
SDK_NANO_JSON = $(NANO_LIB:.a=.json)
SDK_CRT = $(sort $(SDK_TARGET_CRT_USER) $(SDK_TARGET_CRT_SHARED) $(SDK_TARGET_CRT_RESIDENT))
SDK_FILES = $(SDK_TARGET_APP_LINK) $(SDK_TARGET_APP_SYS_LINK) $(SDK_TARGET_SHLIB_LINK) $(SDK_TARGET_RUST)

sdk: $(SDK_ARCHIVES) $(SDK_NANO_JSON) $(call sdk_crt_source,$(SDK_CRT)) $(SDK_FILES) $(DBG_OBJ) $(SDK_KAPI_HDR) $(APP_OUT)/lib/rt/out.o
	@rm -rf $(SDK_OUT)
	@mkdir -p $(SDK_OUT)/include/os32 $(SDK_OUT)/lib $(SDK_OUT)/crt \
	          $(SDK_OUT)/link $(SDK_OUT)/bin $(SDK_OUT)/rust
	cp -p sdk/include/os32/*.h              $(SDK_OUT)/include/os32/
	@# プラットフォームライブラリの公開ヘッダ。アーカイブだけ配っても
	@# ヘッダが無ければ使えない。internal と付くものは実装内部なので除く。
	@for d in $(SDK_LIB_HEADER_DIRS); do \
	    for h in userland/lib/$$d/*.h; do \
	        case "$$h" in *_internal.h) continue;; esac; \
	        cp -p "$$h" $(SDK_OUT)/include/ || exit 1; \
	    done; \
	done
	@mkdir -p $(SDK_OUT)/include/rt
	cp -p userland/lib/rt/*.h                $(SDK_OUT)/include/rt/
	@# 共有 C の公開ヘッダ。実装は libos32gfx2.a に入っている (utf8_prog.o)。
	cp -p sdk/include/stat32.h userland/lib/host/libos32host.h $(SDK_OUT)/include/
	@mkdir -p $(SDK_OUT)/include/msg $(SDK_OUT)/i18n
	cp -p userland/lib/msg/os32_msg.h userland/lib/msg/fs_error.h $(SDK_OUT)/include/msg/
	cp -p tools/gen_messages.py $(SDK_OUT)/bin/
	cp -p assets/i18n/en.po assets/i18n/ja.po $(SDK_OUT)/i18n/
	cp -p lib/utf8.h lib/dr_flac/dr_flac_os32.h lib/dr_flac/dr_flac.h                         $(SDK_OUT)/include/
	cp -p $(SDK_ARCHIVES) $(SDK_OUT)/lib/
	cp -p $(SDK_NANO_JSON) sdk/allocator/nano.LICENSE $(SDK_OUT)/lib/
	cp -p sdk/mkos32x.py sdk/link_guard.py sdk/rustc_stamp.py sdk/os32_generations.py \
	   sdk/target_profile.py sdk/target_profile_cli.py sdk/os32x_hdr.py $(SDK_OUT)/bin/
	cp -rp sdk/rust/os32api $(SDK_OUT)/rust/
	cp -rp userland/rust/libos32gui_stub $(SDK_OUT)/rust/
	mkdir -p $(SDK_OUT)/rust/libos32gui/src
	cp -p userland/rust/libos32gui/src/textcore.rs $(SDK_OUT)/rust/libos32gui/src/
	cp -p userland/rust/msg.rs rust-toolchain.toml $(SDK_OUT)/rust/
	@rm -rf $(SDK_OUT)/rust/os32api/target
	$(foreach f,$(SDK_CRT),install -Dp -m644 $(call sdk_crt_source,$(f)) $(SDK_OUT)/$(f:sdk/%=%) && ) true
	cd sdk && cp -p --parents $(SDK_FILES:sdk/%=%) $(abspath $(SDK_OUT))/
	cp -p $(DBG_OBJ) $(APP_OUT)/lib/rt/out.o sdk/crt/generations.inc $(SDK_OUT)/crt/
	@mkdir -p $(SDK_OUT)/bin/allocator
	cp -p sdk/allocator/check_link.py $(SDK_OUT)/bin/allocator/
	@mkdir -p $(SDK_OUT)/example/console
	cp -p sdk/example/console/Makefile userland/diag/hello.c $(SDK_OUT)/example/console/
	cp -p sdk/command.mk sdk/README.md sdk/APP_POLICY.md   $(SDK_OUT)/
	@echo $(KAPI_VERSION) > $(SDK_OUT)/KAPI_VERSION
	@echo "=== OS32 SDK $(SDK_OUT) (KAPI v$(KAPI_VERSION)) ==="
	@echo "  include       $$(ls $(SDK_OUT)/include/*.h | wc -l) lib headers"
	@echo "  include/os32  $$(ls $(SDK_OUT)/include/os32 | wc -l) contract headers"
	@echo "  include/rt    $$(ls $(SDK_OUT)/include/rt | wc -l) runtime headers"
	@echo "  lib           $$(ls $(SDK_OUT)/lib | wc -l) archives"
	@echo "  crt           $$(find $(SDK_OUT)/crt -name '*.o' | wc -l) objects"
	@echo "  link          $$(find $(SDK_OUT)/link -name '*.ld' | wc -l) linker scripts"
	@echo "  example       console"

SDK_DIST_NAME = os32-sdk-$(KAPI_VERSION)-$(SDK_TARGET)
SDK_DIST_DIR  = build/dist

sdk-dist: sdk
	@rm -rf $(SDK_DIST_DIR)/$(SDK_DIST_NAME)
	@mkdir -p $(SDK_DIST_DIR)
	cp -r $(SDK_OUT) $(SDK_DIST_DIR)/$(SDK_DIST_NAME)
	@python3 tools/gen_sdk_manifest.py $(SDK_DIST_DIR)/$(SDK_DIST_NAME)
	tar czf $(SDK_DIST_DIR)/$(SDK_DIST_NAME).tar.gz \
	        -C $(SDK_DIST_DIR) $(SDK_DIST_NAME)
	@rm -rf $(SDK_DIST_DIR)/$(SDK_DIST_NAME)
	@echo "=== $(SDK_DIST_DIR)/$(SDK_DIST_NAME).tar.gz "\
	      "($$(stat -c%s $(SDK_DIST_DIR)/$(SDK_DIST_NAME).tar.gz) bytes) ==="

clean-sdk:
	rm -rf $(SDK_OUT) $(SDK_DIST_DIR)/$(SDK_DIST_NAME) $(SDK_DIST_DIR)/$(SDK_DIST_NAME).tar.gz

.PHONY: sdk-dist clean-sdk
.PHONY: sdk
