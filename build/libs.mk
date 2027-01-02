# ============================================================================
#  libs.mk — ユーザー空間ライブラリ定義
#
#  テンプレートマクロで各ライブラリを統一的に定義する。
#  ライブラリの追加は下の INC_<name> を 1 行足し、
#  $(eval $(call DEFINE_LIB,...)) を 1 行追加するだけで完了。
# ============================================================================

# ----------------------------------------------------------------------------
#  ライブラリごとの公開インクルードパス (自分 + 依存先の推移閉包)
#
#  以前は PROGRAM_FLAGS に全ライブラリの -I を一括で並べていたため、
#  どのライブラリからでも他の全ライブラリのヘッダが見えていた。それだと
#  「宣言されていない依存」がビルドを通ってしまい、層の逆流に気づけない
#  (実際 libos32map -> libos32tilemap がそれで潜っていた)。
#
#  ここで依存を明示し、各ライブラリ/プログラムには必要な -I だけを渡す。
#  再帰変数 (=) なので定義順は問わない。-I の重複は無害。
#  依存を足したら必ずこの表も更新すること。
# ----------------------------------------------------------------------------

# 依存なし (KAPI の共有ヘッダだけで完結する)
INC_libos32media    = -Ilib/media/pl_mpeg -Ilib/media/minimp3 -Ilib/dr_flac $(TREMOR_INC) $(NESTEGG_INC) -Ilib/media/ac3 -Ilib/media/aacdec -Ilib/media/h264bsd
INC_libos32cd       = -Ilib/dr_flac -Ilib
INC_libmmtime       = -Iuserland/lib/mmtime
INC_libos32math     = -Iuserland/lib/math
INC_libos32db       = -Iuserland/lib/db
INC_libos32asset    = -Iuserland/lib/asset
INC_libos32save     = -Iuserland/lib/save
INC_libos32mgx      = -Iuserland/lib/mgx -Ilib/zlib
# ランタイム小物 (pkg, dbgserial)。"rt/xxx.h" 形式で引くので -Iuserland/lib。
INC_libos32rt       = -Iuserland/lib
# 設定レジストリ (/etc/settings.db) のクライアント。KAPI の共有ヘッダだけで完結 (票 S2-C)
INC_libos32cfg      = -Iuserland/lib/cfg
# Host Services (host_* KAPI v51) の薄いクライアント。KAPI の共有ヘッダだけで完結 (票 N3)
INC_libos32host     = -Iuserland/lib/host

# 描画層
INC_libos32gfx      = -Iuserland/lib/gfx $(INC_libos32math)
INC_libos32gfx2     = -Iuserland/lib/gfx
INC_libos32filer    = -Iuserland/lib/filer $(INC_libos32gfx2)
INC_libos32tilemap  = -Iuserland/lib/tilemap $(INC_libos32gfx2) $(INC_libos32asset)

# 入力・汎用ロジック
INC_libos32input    = -Iuserland/lib/input $(INC_libos32math)
INC_libos32ecs      = -Iuserland/lib/ecs $(INC_libos32math)

# DB 駆動のドメインライブラリ
# map_view.c だけが libos32tilemap を直接呼ぶ (BG への転送)

# ---------------------------------------------------------------------------
#  DEFINE_LIB — ライブラリ定義テンプレート
# ---------------------------------------------------------------------------
#  $(1) = アーカイブ基底名 (例: libos32math)。INC_$(1) と $(1).a に対応する
#  $(2) = ソースディレクトリ (例: userland/lib/math)
#  $(3) = 追加コンパイルフラグ (通常は空。INC_$(1) で足りないときだけ使う)
#  $(4) = サブディレクトリリスト (スペース区切り, 例: draw text geom)
#
#  アーカイブ名とディレクトリ名を分けているのは、分割後のディレクトリが
#  userland/lib/math / game/lib/board のように層を表す一方で、
#  アーカイブ名は libos32math のまま外部プログラムへの名前として残るため。
LIB_FLAGS ?= $(PROGRAM_FLAGS)
define DEFINE_LIB
$(1)_SRC := $$(wildcard $(2)/*.c) $(foreach d,$(4),$$(wildcard $(2)/$(d)/*.c))
$(1)_OBJ := $$(addprefix $(LIB_PREFIX),$$($(1)_SRC:.c=.o))
ALL_LIB_OBJ += $$($(1)_OBJ)
ALL_LIB_ARCHIVES += $(LIBDIR)/$(1).a

$(LIB_PREFIX)$(2)/%.o: $(2)/%.c | $$(ABI_CONTRACT_ORDER)
	@mkdir -p $$(@D)
	$$(CC) $$(LIB_FLAGS) $$(INC_$(1)) $(3) -c $$< -o $$@

$(foreach d,$(4),
$(LIB_PREFIX)$(2)/$(d)/%.o: $(2)/$(d)/%.c | $$(ABI_CONTRACT_ORDER)
	@mkdir -p $$(@D)
	$$(CC) $$(LIB_FLAGS) $$(INC_$(1)) $(3) -c $$< -o $$@
)

$(LIBDIR)/$(1).a: $$($(1)_OBJ)
	@rm -f $$@
	$$(AR) rcsD $$@ $$^

lib-$(1): $(LIBDIR)/$(1).a

.PHONY: lib-$(1)
endef

# === 全ライブラリOBJ集約変数 (初期化) ===
ALL_LIB_OBJ :=
ALL_LIB_ARCHIVES :=
# FLAC は CD の像と単独のファイルで共有する。
DRFLAC_OBJ = $(LIB_PREFIX)lib/dr_flac/dr_flac_os32_prog.o
$(LIB_PREFIX)lib/dr_flac/%_prog.o: lib/dr_flac/%.c | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) -c $< -o $@

$(LIBDIR)/libdrflac.a: $(DRFLAC_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

TREMOR_INC = -Ilib/media/ogg -Ilib/media/tremor
TREMOR_SRC = $(wildcard lib/media/tremor/*.c lib/media/ogg/*.c)
TREMOR_OBJ = $(addprefix $(LIB_PREFIX),$(TREMOR_SRC:.c=_prog.o))
$(LIB_PREFIX)lib/media/%_prog.o: lib/media/%.c | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) -DHAVE_ALLOCA_H $(TREMOR_INC) -c $< -o $@

$(LIBDIR)/libtremor.a: $(TREMOR_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

# nestegg: 枠本体は malloc 後に全量を読む。assert は NDEBUG で外し、-ffunction-sections は LIB_FLAGS から受け取る。
NESTEGG_INC = -Ilib/media/nestegg/include
NESTEGG_SRC = lib/media/nestegg/src/nestegg.c
NESTEGG_OBJ = $(addprefix $(LIB_PREFIX),$(NESTEGG_SRC:.c=_prog.o))
$(NESTEGG_OBJ): $(NESTEGG_SRC) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) $(NESTEGG_INC) -DNDEBUG -c $< -o $@

$(LIBDIR)/libnestegg.a: $(NESTEGG_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

AC3_SRC = $(wildcard lib/media/ac3/*.c)
AC3_OBJ = $(addprefix $(LIB_PREFIX),$(AC3_SRC:.c=_prog.o))
$(LIBDIR)/libac3.a: $(AC3_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

ALL_LIB_OBJ += $(DRFLAC_OBJ) $(TREMOR_OBJ) $(NESTEGG_OBJ) $(AC3_OBJ)
ALL_LIB_ARCHIVES += $(LIBDIR)/libdrflac.a $(LIBDIR)/libtremor.a $(LIBDIR)/libnestegg.a $(LIBDIR)/libac3.a


# === 各ライブラリの登録 ===
$(eval $(call DEFINE_LIB,libmmtime,userland/lib/mmtime,,))
LIBMMTIME_OBJ = $(LIBDIR)/libmmtime.a

$(eval $(call DEFINE_LIB,libos32g3d,sdk/g3d,-ffunction-sections,))
$(eval $(call DEFINE_LIB,libos32sndl,sdk/sndl,-ffunction-sections,))
$(eval $(call DEFINE_LIB,libos32cd,userland/lib/cd,-ffunction-sections,))
$(eval $(call DEFINE_LIB,libos32media,userland/lib/media,-ffunction-sections,))

# libos32math — 整数数学ライブラリ (最も基底)
$(eval $(call DEFINE_LIB,libos32math,userland/lib/math,,))
LIBMATH_OBJ = $(LIBDIR)/libos32math.a

UTF8_SRC := lib/utf8.c
UTF8_OBJ = $(LIB_PREFIX)$(UTF8_SRC:.c=_prog.o)
GFX2_SRC = $(wildcard userland/lib/gfx/v2/*.c) \
    userland/lib/gfx/v2/$(ARCH)/mpeg_idct_fast.c userland/lib/gfx/v2/$(ARCH)/mpeg_mc_fast.c sys/hal/gfx/v2/format.c userland/lib/math/trig.c
ifeq ($(ARCH),x86)
GFX2_SRC += userland/lib/gfx/v2/x86/mpeg_iq_fast.c
endif
ifeq ($(ARCH),ppc)
$(addprefix $(LIB_PREFIX)userland/lib/gfx/v2/ppc/,mpeg_mc_fast.o mpeg_idct_fast.o): private LIB_FLAGS += -maltivec
endif
GFX2_OBJ = $(LIBDIR)/libos32gfx2.a
$(GFX2_OBJ): $(addprefix $(LIB_PREFIX),$(GFX2_SRC:.c=.o)) $(UTF8_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

ALL_LIB_OBJ += $(addprefix $(LIB_PREFIX),$(GFX2_SRC:.c=.o))

$(LIB_PREFIX)userland/lib/gfx/%.o: userland/lib/gfx/%.c | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) $(INC_libos32gfx) -Ilib -Isys/kern -c $< -o $@

# Separate from build/out/obj/sys/hal/gfx/v2/format.o (the kernel copy).
$(LIB_PREFIX)sys/hal/gfx/v2/format.o: sys/hal/gfx/v2/format.c sys/hal/gfx/v2/gfx2_fmt.h | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) -c $< -o $@

$(eval $(call DEFINE_LIB,libos32db,userland/lib/db,,))
LIBOS32DB_OBJ = $(LIBDIR)/libos32db.a

# libos32input — 入力抽象化
$(eval $(call DEFINE_LIB,libos32input,userland/lib/input,,))
LIBINPUT_OBJ = $(LIBDIR)/libos32input.a

# libos32asset — アセット管理
$(eval $(call DEFINE_LIB,libos32asset,userland/lib/asset,,))
LIBASSET_OBJ = $(LIBDIR)/libos32asset.a

# libos32ecs — ECS ゲームオブジェクト管理
$(eval $(call DEFINE_LIB,libos32ecs,userland/lib/ecs,,))

$(eval $(call DEFINE_LIB,libos32msg,userland/lib/msg,-ffunction-sections,))
LIBMSG_OBJ = $(LIBDIR)/libos32msg.a

# libos32cfg — 設定レジストリのクライアント (票 S2-C)。cfg.bin と libos32gui.shlib がリンクする
$(eval $(call DEFINE_LIB,libos32cfg,userland/lib/cfg,-Os,))
LIBCFG_OBJ = $(LIBDIR)/libos32cfg.a
LIBECS_OBJ = $(LIBDIR)/libos32ecs.a

# libos32host — Host Services (host_* KAPI v51) の薄いクライアント (票 N3)。
# wget / lpr / hclip / hdate がリンクする。
$(eval $(call DEFINE_LIB,libos32host,userland/lib/host,,))
LIBHOST_OBJ = $(LIBDIR)/libos32host.a

# libos32save — セーブデータ管理 (DB不要)
$(eval $(call DEFINE_LIB,libos32save,userland/lib/save,,))
LIBSAVE_OBJ = $(LIBDIR)/libos32save.a

# libos32tilemap — タイルマップエンジン (ASMソース含む)
TILEMAP_SRC = $(wildcard userland/lib/tilemap/*.c)
ifeq ($(ARCH),x86)
TILEMAP_ASM_SRC = $(wildcard userland/lib/tilemap/*.asm)
TILEMAP_ASM_OBJ = $(TILEMAP_ASM_SRC:.asm=.o)
userland/lib/tilemap/%.o: userland/lib/tilemap/%.asm
	$(AS) -p sdk/crt/generations.inc -f elf32 $< -o $@
endif
TILEMAP_ARCHIVE_OBJ = $(addprefix $(LIB_PREFIX),$(TILEMAP_SRC:.c=.o)) $(TILEMAP_ASM_OBJ)
TILEMAP_OBJ = $(LIBDIR)/libos32tilemap.a $(GFX2_OBJ)
ALL_LIB_OBJ += $(TILEMAP_ARCHIVE_OBJ)

$(LIBDIR)/libos32tilemap.a: $(TILEMAP_ARCHIVE_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

$(LIB_PREFIX)userland/lib/tilemap/%.o: userland/lib/tilemap/%.c | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) $(INC_libos32tilemap) -c $< -o $@

lib-libos32tilemap: $(LIBDIR)/libos32tilemap.a
.PHONY: lib-libos32tilemap

# zlib inflate (展開のみ) — lib/zlib/ に無改変で取り込んだ zlib 公式ソース。
#   ゲスト側は展開だけを行うので deflate/gzip/crc32 は取り込んでいない。
#   -DNO_GZIP で gzip ストリーム対応を、-DZ_SOLO で libc 依存部を落としている。
#   Z_SOLO を付けると zlib が malloc を直接呼ばなくなるので、
#   アロケータは userland/lib/mgx/mgx_decode.c が z_stream に渡す。
#   詳細と出所は lib/zlib/README.OS32 を参照。
ZLIB_DIR = lib/zlib
ZLIB_INFLATE_OBJ = $(addprefix $(LIB_PREFIX)$(ZLIB_DIR)/,inflate_prog.o inffast_prog.o inftrees_prog.o adler32_prog.o zutil_prog.o)

$(LIB_PREFIX)$(ZLIB_DIR)/%_prog.o: $(ZLIB_DIR)/%.c | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) -Os -DNO_GZIP -DZ_SOLO -I$(ZLIB_DIR) -c $< -o $@

ALL_LIB_OBJ += $(ZLIB_INFLATE_OBJ)

# vendored zlib は OS32 のライブラリと混ぜず独立したアーカイブにする
# (出所とライセンスの見通しのため。lib/zlib/README.OS32 を参照)
$(LIBDIR)/libzinflate.a: $(ZLIB_INFLATE_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

# libos32mgx — MGX (漫画専用グレースケール画像形式) デコーダ
$(eval $(call DEFINE_LIB,libos32mgx,userland/lib/mgx,,))
LIBMGX_OBJ = $(LIBDIR)/libos32mgx.a $(LIBDIR)/libzinflate.a

$(eval $(call DEFINE_LIB,libos32filer,userland/lib/filer,-Ibuild/out/gen/i18n,))
$(LIB_PREFIX)userland/lib/filer/filer_core.o: build/out/gen/i18n/msg_common.h userland/lib/filer/libos32filer.h sdk/include/os32/ls.h
$(LIB_PREFIX)userland/lib/filer/filer_draw.o: userland/lib/filer/filer_draw.h
FILER_OBJ = $(LIBDIR)/libos32filer.a $(GFX2_OBJ)
FILER_DRAW_OBJ = $(LIBDIR)/libos32filer.a

# カーネル用の同名ソースとは別に USER の旗で組む。
$(UTF8_OBJ): $(UTF8_SRC) lib/utf8.h $(SDK_KAPI_HDR) | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) -Ilib -Isys/kern -c $< -o $@
$(LIB_PREFIX)lib/lz4_prog.o: lib/lz4.c lib/lz4.h lib/lz4_decode_core.inc | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) -Ilib -Isys/kern -c $< -o $@

HSYNC_OBJ = $(addprefix $(LIB_PREFIX)userland/system/,bootjson.o core_json.o kstring_c.o)
$(LIB_PREFIX)userland/system/bootjson.o: lib/bootjson.c lib/bootjson.h lib/corejson/core_json.h sys/kern/kstring.h
$(LIB_PREFIX)userland/system/core_json.o: private LIB_FLAGS += -DNDEBUG
$(LIB_PREFIX)userland/system/core_json.o: lib/corejson/core_json.c lib/corejson/core_json.h
$(LIB_PREFIX)userland/system/kstring_c.o: sys/kern/kstring_c.c sys/kern/kstring.h
$(HSYNC_OBJ): | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) -Isys/kern -c $< -o $@

# === ライブラリ全ビルドターゲット ===
# 全ライブラリのアーカイブを作る。SDK 切り出し時はこの LIBDIR がそのまま
# sysroot の lib/ になる。
ALL_LIB_ARCHIVES += $(GFX2_OBJ) $(LIBDIR)/libos32tilemap.a $(LIBDIR)/libzinflate.a

# SDK の ALL_LIB_ARCHIVES には載せない。
PAT_SRC := $(wildcard lib/media/aacdec/*.c lib/media/h264bsd/*.c)
PAT_OBJ := $(addprefix $(LIB_PREFIX),$(PAT_SRC:.c=_prog.o) userland/lib/media/patent/md_aac.o userland/lib/media/patent/md_h264.o)
PAT_FORMATS := $(LIB_PREFIX)userland/lib/media/formats_pat.o
ALL_LIB_OBJ += $(PAT_OBJ) $(PAT_FORMATS)

ifeq ($(ARCH),x86)
# mplay だけが使う media と AC-3 は i486 の bswap を使う。mpeg_* はほかのアプリも使うので 386 のまま。
MPEG_SRC := $(filter userland/lib/gfx/v2/mpeg_% userland/lib/gfx/v2/x86/mpeg_%,$(GFX2_SRC))
$(libos32media_OBJ) $(AC3_OBJ): private LIB_FLAGS += -march=i486 -mtune=pentium2
$(addprefix $(LIB_PREFIX),$(MPEG_SRC:.c=.o)): private LIB_FLAGS += -mtune=pentium2
endif

$(PAT_FORMATS): userland/lib/media/formats.c | $(ABI_CONTRACT_ORDER)
	@mkdir -p $(@D)
	$(CC) $(LIB_FLAGS) $(INC_libos32media) -DMEDIA_PATENT=1 -c $< -o $@

$(LIBDIR)/libos32mediapat.a: $(PAT_OBJ)
	@rm -f $@
	$(AR) rcsD $@ $^

libs: $(ALL_LIB_ARCHIVES) $(LIBDIR)/libos32mediapat.a $(PAT_FORMATS)

ifneq ($(LIB_PREFIX),)
LIB_OBJECTS := $(ALL_LIB_OBJ) $(UTF8_OBJ) $(HSYNC_OBJ) $(LIB_PREFIX)lib/lz4_prog.o
$(LIB_OBJECTS): build/libs.mk build/ppc-user.mk $(SDK_KAPI_HDR)
-include $(LIB_OBJECTS:.o=.d)
else
clean-libs:
	rm -f $(PAT_OBJ) $(PAT_FORMATS) $(LIBDIR)/libos32mediapat.a
	rm -f $(BUILD_OUT)/config/media-patent.flags $(BUILD_OUT)/config/media-patent.ok
	rm -f $(LIBDIR)/*.a
	rm -f userland/lib/math/*.o
	rm -f userland/lib/input/*.o userland/lib/asset/*.o
	rm -f userland/lib/ecs/*.o
	rm -f userland/lib/gfx/v2/*.o userland/lib/gfx/v2/x86/*.o sys/hal/gfx/v2/format.o
	rm -f userland/lib/tilemap/*.o
	rm -f userland/lib/db/*.o
	rm -f userland/lib/filer/*.o
	rm -f userland/lib/save/*.o
	rm -f userland/lib/mgx/*.o lib/zlib/*.o
	rm -f lib/dr_flac/*_prog.o lib/media/tremor/*_prog.o lib/media/ogg/*_prog.o lib/media/ac3/*_prog.o lib/media/nestegg/src/*_prog.o
	rm -f userland/lib/cfg/*.o
	rm -f userland/lib/host/*.o
	rm -f userland/lib/mmtime/*.o

endif
.PHONY: libs clean-libs
