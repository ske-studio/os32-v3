# ============================================================================
#  sdk.mk — OS32 SDK の staging
#
#  外部プログラムが OS32 向けにビルドするために必要なものだけを
#  build/sdk/ または build/sdk-ppc/ に固める。ここに入っていないものに依存するプログラムは、
#  リポジトリを分割したときにビルドできなくなる。
# ============================================================================

SDK_OUT = build/sdk

.PHONY: userland-commands require-userland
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

require-userland:
	@echo 'Run git submodule update --init os32-userland' >&2
	@exit 1
endif

# 公開ヘッダを SDK に載せるプラットフォームライブラリ。
# rt/ は "rt/dbgserial.h" 形式で引くので別扱い (下のルール参照)。
SDK_LIB_HEADER_DIRS = math gfx db input asset tilemap filer mgx save ecs cfg mmtime

# kapi.json の version が KAPI バージョンの唯一の情報源。
# ヘッダ・Rust バインディング・ドキュメントはすべてここから導出する。
KAPI_VERSION := $(shell python3 -c "import json;print(json.load(open('sdk/kapi.json'))['version'])")

SDK_ARCHIVES = $(ALL_LIB_ARCHIVES)
ifeq ($(SDK_TARGET),ppc-powermac)
SDK_OUT = build/sdk-ppc
SDK_ARCHIVES += $(PPC_USER_NANO)
SDK_NANO_JSON = $(PPC_USER_NANO:.a=.json)
SDK_RUST = sdk/rust/powerpc-os32-none.json
sdk: $(SDK_ARCHIVES) $(SDK_NANO_JSON) $(PPC_USER_CRT) $(SDK_KAPI_HDR)
else
PC98_LIB = $(LIBDIR)/libos32pc98.a
ALL_LIB_OBJ += userland/lib/pc98/display.o
userland/lib/pc98/display.o: userland/lib/pc98/display.c | $(ABI_CONTRACT_ORDER)
	$(CC) $(PROGRAM_FLAGS) $(INC_libos32gfx2) -Ilib -Isys/kern -c $< -o $@

$(PC98_LIB): userland/lib/pc98/display.o
	$(AR) rcsD $@ $^

SDK_ARCHIVES += $(PC98_LIB) $(NANO_LIB)
SDK_NANO_JSON = $(LIBDIR)/libos32nano.json
SDK_RUST = $(SDK_TARGET_RUST)
sdk: $(SDK_ARCHIVES) $(CRT0_USER_OBJ) $(DBG_OBJ) $(SDK_KAPI_HDR)
endif
sdk:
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
	cp -p lib/utf8.h                         $(SDK_OUT)/include/
	cp -p $(SDK_ARCHIVES) $(SDK_OUT)/lib/
	cp -p $(SDK_NANO_JSON) sdk/allocator/nano.LICENSE $(SDK_OUT)/lib/
	cp -p sdk/mkos32x.py sdk/link_guard.py sdk/rustc_stamp.py sdk/os32_generations.py \
	   sdk/target_profile.py sdk/target_profile_cli.py sdk/os32x_hdr.py $(SDK_OUT)/bin/
	cp -p $(SDK_RUST) $(SDK_OUT)/rust/
	cp -rp sdk/rust/os32api $(SDK_OUT)/rust/
	cp -rp userland/rust/libos32gui_stub $(SDK_OUT)/rust/
	mkdir -p $(SDK_OUT)/rust/libos32gui/src
	cp -p userland/rust/libos32gui/src/textcore.rs $(SDK_OUT)/rust/libos32gui/src/
	cp -p userland/rust/msg.rs rust-toolchain.toml $(SDK_OUT)/rust/
	@rm -rf $(SDK_OUT)/rust/os32api/target
ifeq ($(SDK_TARGET),ppc-powermac)
	@mkdir -p $(SDK_OUT)/crt/ppc $(SDK_OUT)/bin/allocator $(SDK_OUT)/tools
	cp -p $(PPC_USER_CRT) $(SDK_OUT)/crt/ppc/
	cp -rp sdk/link/ppc $(SDK_OUT)/link/
	cp -p sdk/allocator/check_link.py sdk/allocator/check_link_target.py $(SDK_OUT)/bin/allocator/
	cp -p tools/check_nano_inputs.py tools/check_nano_inputs_target.py $(SDK_OUT)/tools/
else
	cp -p $(filter %.o,$(CRT0_USER_OBJ)) $(DBG_OBJ)            $(SDK_OUT)/crt/
	cp -p sdk/crt/generations.inc            $(SDK_OUT)/crt/
	cp -p sdk/link/*.ld                     $(SDK_OUT)/link/
	cp -p sdk/allocator/check_link.py $(SDK_OUT)/bin/nano_check_link.py
	@# 動くサンプル。SDK だけでビルドできることの実証も兼ねる。
	@mkdir -p $(SDK_OUT)/example
	cp -rp sdk/example/hello              $(SDK_OUT)/example/
	@rm -f $(SDK_OUT)/example/hello/*.o $(SDK_OUT)/example/hello/*.elf \
	       $(SDK_OUT)/example/hello/*.raw $(SDK_OUT)/example/hello/*.bin
endif
	@mkdir -p $(SDK_OUT)/example/console
	cp -p sdk/example/console/Makefile userland/diag/hello.c $(SDK_OUT)/example/console/
	cp -p sdk/command.mk sdk/README.md                     $(SDK_OUT)/
	@echo $(KAPI_VERSION) > $(SDK_OUT)/KAPI_VERSION
	@echo "=== OS32 SDK $(SDK_OUT) (KAPI v$(KAPI_VERSION)) ==="
	@echo "  include       $$(ls $(SDK_OUT)/include/*.h | wc -l) lib headers"
	@echo "  include/os32  $$(ls $(SDK_OUT)/include/os32 | wc -l) contract headers"
	@echo "  include/rt    $$(ls $(SDK_OUT)/include/rt | wc -l) runtime headers"
	@echo "  lib           $$(ls $(SDK_OUT)/lib | wc -l) archives"
	@echo "  crt           $$(ls $(SDK_OUT)/crt | wc -l) objects"
	@echo "  link          $$(ls $(SDK_OUT)/link | wc -l) linker scripts"
ifeq ($(SDK_TARGET),ppc-powermac)
	@echo "  example       console"
else
	@echo "  example       console, hello"
endif

ifneq ($(SDK_TARGET),ppc-powermac)

# ----------------------------------------------------------------------------
#  配布用 tarball
#
#  サードパーティが OS のソースを持たずにアプリを作れるようにするための
#  成果物。KAPI バージョンをファイル名に入れてあるので、どの OS 世代向けに
#  ビルドされたアプリかが一目で分かる。
#
#  展開して OS32_SDK を向けるだけで使える:
#    tar xzf os32-sdk-39.tar.gz
#    make -C myapp OS32_SDK=$(pwd)/os32-sdk-39
# ----------------------------------------------------------------------------
SDK_DIST_NAME = os32-sdk-$(KAPI_VERSION)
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
	rm -rf $(SDK_OUT) $(SDK_DIST_DIR)

.PHONY: sdk-dist clean-sdk
endif
.PHONY: sdk
