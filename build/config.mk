# ============================================================================
#  config.mk — ツールチェーン、フラグ、パス定義
# ============================================================================

# ビルド成果物出力ディレクトリ (kernel.bin / sqlite.mod / kdebug.bin / vmkernel.lz4 /
# unicode.bin / kernel.elf / kernel.map をリポジトリルートから分離する)
ARCH ?= x86
PLATFORM ?= pc98
ifeq ($(TICK1K),1)
BUILD_OUT ?= build/out/tick1k
else ifeq ($(ARCH),ppc)
BUILD_OUT ?= build/out/ppc-powermac
else
BUILD_OUT ?= build/out
endif
LAYOUT_HEADER = $(BUILD_OUT)/memmap_layout.h
LAYOUT_CPP = $(CC) -E -P -x c -imacros $(LAYOUT_HEADER)
KERNEL_OBJ_PREFIX = $(BUILD_OUT)/obj/
$(shell mkdir -p $(BUILD_OUT))

# ユーザー空間ライブラリのアーカイブ (.a) 出力先。
# 外部プログラムはここを -L で見る。将来 SDK を切り出すときは
# このディレクトリがそのまま sysroot の lib/ になる。
LIBDIR = $(BUILD_OUT)/lib
$(shell mkdir -p $(LIBDIR))

# 環境変数 (デプロイ先)
NP21W_DIR ?= /tmp/np21w

# クロスコンパイラパス
CROSS_DIR ?= /usr/local/cross
export CROSS_DIR

# Directories
PROJDIR = .

# === 移植の 2 本の軸 (CPU と機種) ===
# sys/include/io.h は原始命令の **契約** だけを持ち、実装は固定名
# "arch_io.h" / "platform_io.h" を引く。どの実装が来るかは下の 2 つが
# 決める INC_COMMON の -I だけで決まるので、アーキテクチャや機種を足す作業は
# ディレクトリを 1 つ足すことに閉じ、既存ファイルに #ifdef が増えない。
# 手順は arch/README.md。
#   ARCH     = CPU に属するもの   割り込み制御・CPU 停止・記述子表 (arch/x86/)
#   PLATFORM = 機種に属するもの   ポート I/O・I/O ウェイト (platform/pc98/)
ARCH     ?= x86
PLATFORM ?= pc98

ifeq ($(filter $(ARCH),x86 ppc),)
$(error unsupported ARCH $(ARCH))
endif
include build/arch/$(ARCH).mk
include build/sdk-target.mk
PROFILE_MAKEFILES = $(filter build/%.mk,$(MAKEFILE_LIST))

# === インクルードパス (モジュール別) ===
# 共通: 全カーネルモジュールが参照する基盤ヘッダ
# SDK 公開ヘッダ。-Isdk/include は "os32/xxx.h" 形式、
# -Isdk/include/os32 は既存の "os32_kapi_shared.h" 形式の両方を通すため。
SDK_INC    = -Isdk/include -Isdk/include/os32

# 製品では環境 (-e を含む) によらず選択済みの CPU・機種を使う。
# 共通 C の照会だけが読み込み前に --eval で override する。
ifneq ($(findstring command line,$(origin INC_CPU) $(origin INC_MACHINE)),)
$(error INC_CPU and INC_MACHINE are reserved for include queries)
endif
ifneq ($(origin INC_CPU),override)
override INC_CPU = $(ARCH)
endif
ifneq ($(origin INC_MACHINE),override)
override INC_MACHINE = $(PLATFORM)
endif
inc_base = -I. -Iinclude -Isys/arch/$(1) -Isys/hal/gfx -Isys/hal/input -Isys/hal/sound -Isys/hal/time -Isys/include -Isys/platform/$(2)
module_inc = $(if $(filter $(PLATFORM),$(INC_MACHINE)),-I$(1))

# SDK の契約ヘッダ。KernelAPI 構造体の唯一の定義元 (sdk/kapi.json から生成)。
SDK_KAPI_HDR = sdk/include/os32/os32_kapi_shared.h
# -Isys/arch/$(INC_CPU) -Isys/platform/$(INC_MACHINE): sys/include/io.h が末尾で引く固定名
# "arch_io.h" / "platform_io.h" をここで解決する。
INC_COMMON = $(call inc_base,$(INC_CPU),$(INC_MACHINE)) -Isys/arch/$(INC_CPU) -Isys/platform/$(INC_MACHINE) $(SDK_INC)

include build/softfloat.mk
include build/select.mk
KERNEL_SRC_INCLUDES = $(addprefix -I,$(KERNEL_SRC_DIRS))

# カーネルコア: 自身 + ドライバ + fs + exec + shell + gfx + lib + kapi
# (kernel.c は全サブシステムの初期化を行うため全モジュールを参照)
INC_KERNEL = $(INC_COMMON) $(KERNEL_SRC_INCLUDES) -Isys/dev -Inet -Isys/hal/net -Isys/net -Ifs -Isys/fs -Iexec -Isys/kern/exec -Igfx -Isys/hal/gfx -Isys/kern/console -Isys/kern/gfx/osri -Ilib -Isys/kern -Ikapi -Isys/kapi -Ilib/sqlite3

# ドライバ: 共通 + 自身 + gfx (kcg->gfx依存)
INC_DRIVERS = $(INC_COMMON) -Isys/dev -Igfx -Isys/hal/gfx -Isys/kern/console -Isys/kern/gfx/osri -Ilib -Isys/kern $(KERNEL_SRC_INCLUDES)

# GFX: 共通 + 自身 + ドライバ (palette依存) + FS (dump時のファイル出力)
INC_GFX = $(INC_COMMON) -Igfx -Isys/hal/gfx -Isys/kern/console -Isys/kern/gfx/osri -Isys/dev -Ifs -Isys/fs -Ilib -Isys/kern $(KERNEL_SRC_INCLUDES)

# FS: 共通 + 自身 + ドライバ (disk/ide依存)
INC_FS = $(INC_COMMON) -Ifs -Isys/fs -Ifs/fat/fatfs -Isys/fs/fat/fatfs -Isys/dev $(KERNEL_SRC_INCLUDES) -Ilib -Isys/kern

# FatFS: fs/fat/fatfs/ ディレクトリ内のソースを独自の string.h スタブで解決
# -Ifs/fat/fatfs -Isys/fs/fat/fatfs を先頭に指定して <string.h> → sys/fs/fat/fatfs/string.h へ誘導
INC_FATFS = -Ifs/fat/fatfs -Isys/fs/fat/fatfs $(INC_COMMON) -Ifs -Isys/fs -Isys/dev $(KERNEL_SRC_INCLUDES) -Ilib -Isys/kern

# exec: 共通 + exec + kapi + fs + gfx + ドライバ (kbd依存)
INC_EXEC = $(INC_COMMON) -Iexec -Isys/kern/exec -Ikapi -Isys/kapi -Ifs -Isys/fs -Igfx -Isys/hal/gfx -Isys/kern/console -Isys/kern/gfx/osri -Isys/dev -Ilib -Isys/kern $(KERNEL_SRC_INCLUDES)

# KAPI: 全モジュール (全APIラッパーのため)
INC_KAPI = $(INC_COMMON) -Ikapi -Isys/kapi $(KERNEL_SRC_INCLUDES) -Isys/dev -Inet -Isys/hal/net -Isys/net -Ifs -Isys/fs -Iexec -Isys/kern/exec -Igfx -Isys/hal/gfx -Isys/kern/console -Isys/kern/gfx/osri -Ilib -Isys/kern -Ilib/sqlite3

# lib: 共通 + 自身 (汎用ライブラリ: カーネル依存なし)
INC_LIB = $(INC_COMMON) -Ilib -Isys/kern

# SQLite: カーネルFS/ドライバ + SQLiteヘッダ (VFS実装用)
INC_SQLITE = $(INC_COMMON) -Ilib/sqlite3 -Ifs -Isys/fs -Isys/dev -Ilib -Isys/kern $(KERNEL_SRC_INCLUDES)

# === コンパイルフラグ ===
# -MMD -MP: ヘッダ依存を .d ファイルに出力する (Makefile 末尾で -include する)。
#   これが無いと構造体定義を変えても .o が再ビルドされず、
#   同じ構造体を異なるレイアウトで扱う .o が混在して実行時に壊れる。
DEPFLAGS = -MMD -MP

# === 言語指定 ([C1]、票 docs/archive/v3/TASK_C11_MIGRATION.md) ===
# 言語指定は機械・ABI の旗 (CFLAGS_MACHINE) と分けて持つ。SQLite 系だけ別の
# 言語指定 (C_STD_SQLITE) を使うので、共通旗に -std を入れて後ろの -std で
# 打ち消す構成にはしない (どちらが効いたかが旗の並びに依存するため)。
#   C_STD            本体・ブート・userland・SDK の実装。gnu11
#   C_STD_SQLITE     SQLite 系 (amalgamation は C89)。gnu89
#   C_DIALECT_ERRORS 暗黙の関数宣言・暗黙 int・VLA を拒否する。GCC 13 の gnu11 は
#                    暗黙宣言を既定では警告にしかしない (既定のエラー化は GCC 14 から)
#                    ので明示する。VLA は gnu89 でも拡張として通るので言語モードに
#                    かかわらず要る (非定数式の STATIC_ASSERT もここで止まる)
# 実効言語モードの旧検査は撤去済み。現行の登録は tests/ の c_dialect。
C_STD            = -std=gnu11
C_STD_SQLITE     = -std=gnu89
C_DIALECT_ERRORS = -Werror=implicit-function-declaration -Werror=implicit-int -Werror=vla

# カーネル空間とユーザー空間で共通の素性 (フリースタンディング i386 コード)。
# ここには「どちらの空間か」を示すマクロを入れないこと。
#
# -fsigned-char / -fno-short-enums は **ABI の前提を明示に固定する** ためのもの。
# どちらも i386 GCC では既定と同じなので、付けても生成物は 1 バイトも変わらない
# (i386-elf-gcc でカーネル C 92 本 (順序 4-b で sys/kern/kstring_c.c が加わり 93 本)を新旧フラグでコンパイルし、.o の md5 が
#  全本一致することを確認済み)。目的は今の挙動を変えることではなく、
# **暗黙の既定に頼っている箇所を将来 ARM で黙って壊させない** ことにある。
#
#   -fsigned-char    ARM EABI は `char` が **unsigned** が既定。今のコードが
#                    符号に依存している箇所は見つかっていない (utf8.c は
#                    `& 0x80`、iso9660.c は `(unsigned char)` に明示キャスト) が、
#                    `kstrcmp` はまだ sys/kern/kstring_asm.asm の x86 アセンブリで、
#                    これを C 版に起こす (順序 4) と `*a - *b` の符号で
#                    0x80 以上のバイト = 日本語ファイル名の**並び順が変わる**。
#                    移植の最中に既定が裏返らないよう、今のうちに固定しておく。
#   -fno-short-enums ARM EABI は `-fshort-enums` が既定 (enum を収まる最小の
#                    サイズに縮める)。`sdk/include/os32/os32_kapi_shared.h` の
#                    `exec_status_t` のように **カーネルと外部プログラムで
#                    共有する ABI ヘッダ**に enum があるため、enum の幅が
#                    両側で食い違うと構造体のレイアウトごとずれる ([ABI])。
#                    int 幅に固定する。
CFLAGS_COMMON = $(C_STD) $(C_DIALECT_ERRORS) $(CFLAGS_MACHINE)

# カーネル空間。__KERNEL_BUILD__ は include/os32_kapi_shared.h が
# memmap.h と KAPI_ADDR を出すかどうかの判定に使う。
KERNEL_CFLAGS = -include sdk/include/os32/os32_unit_stamp.h $(CFLAGS_COMMON) -O2 -Wall -D__KERNEL_BUILD__
ifneq ($(filter sys/dev/pci/pci_resource_match.c,$(C_FEATURES)),)
KERNEL_CFLAGS += -DHAVE_PCI_RESOURCE_MATCH
endif
# 計測やデバッグ用の一時フラグをコマンドラインから足す口。
#   例: make kernel KERNEL_CFLAGS_EXTRA=-DKAPI_PROFILE
KERNEL_CFLAGS += -DOS32_FEATURE_USERSHELL=$(FEATURE_USERSHELL) $(KERNEL_CFLAGS_EXTRA) $(X87_KERNEL_FLAGS)

# LAN (LGY-98)。**既定で有効** (Host Services を製品機能に、ユーザー決裁 2026-09-14)。
#   既定 (stamp 無し) = 有効・FLAGS 0 (driver + リンク層のみ、DIAG/REFLECT/LINKTEST 無し)。
#   カード未装着なら lgy98_init が何もせず起動を続ける (kernel.c、CONFIG_LGY98_BASE 判定)。
#   試験カーネル: make kernel-lgy98 (反射 5, M2/M3/M4) / kernel-lgy98-link (リンク層 L0 試験 9)。
#   無効化: make kernel-nolgy98 (stamp に off = LAN を全く積まない、8MB 機や非対応環境用)。
#   選択は $(LGY98_STAMP) に残るので以後の make kernel / deploy-nhd も同じ設定でビルドする。
#   BASE / IRQ / FLAGS は LGY98_BASE / LGY98_IRQ / LGY98_FLAGS で上書きできる
#   (既定は NP21/W の値。FLAGS = LGY98_FLAG_* の和。DIAG 1 / LOOPBACK 2 / REFLECT 4 / LINKTEST 8)。
#   読むのは sys/dev/net/ne2000/lgy98.c だけで、設定の変化時にその .o を組み直す (build/kernel.mk)。
LGY98_STAMP = $(BUILD_OUT)/lgy98.flags
LGY98_BASE  ?= 0x10D0
LGY98_IRQ   ?= 5
ifeq ($(wildcard $(LGY98_STAMP)),)
# stamp 無し = 製品既定: LAN 有効・FLAGS 0
LGY98       ?= 1
LGY98_FLAGS ?= 0
else ifeq ($(strip $(shell cat $(LGY98_STAMP))),off)
# kernel-nolgy98: LAN を積まない (LGY98 未定義のまま)
else
# 試験カーネル: stamp のフラグ値 (reflect 5 / linktest 9)
LGY98       ?= 1
LGY98_FLAGS ?= $(strip $(shell cat $(LGY98_STAMP)))
endif
LGY98_FLAGS ?= 0
ifeq ($(ARCH),x86)
ifdef LGY98
KERNEL_CFLAGS += -DCONFIG_LGY98_BASE=$(LGY98_BASE) -DCONFIG_LGY98_IRQ=$(LGY98_IRQ) -DCONFIG_LGY98_FLAGS=$(LGY98_FLAGS)
endif
endif

# ユーザー空間。__KERNEL_BUILD__ を付けないので KAPI テーブルの固定アドレスは
# 見えない。外部プログラムは main() の第3引数で KernelAPI を受け取る。
USER_CFLAGS   = -include sdk/include/os32/os32_unit_stamp.h $(CFLAGS_COMMON) -O2 -Wall -D__OS32_USERLAND__

# 旧名。既存の参照が残っている間の互換のために残す。
CFLAGS_BASE = $(KERNEL_CFLAGS)

# SQLite専用フラグ: -Os (サイズ最適化, -O0のスタック肥大化回避) + -Wno-long-long (int64リテラル)
# 言語指定は C_STD_SQLITE (gnu89)。CFLAGS_COMMON を継承すると gnu11 になるので
# 機械・ABI の旗 (CFLAGS_MACHINE) だけを継ぐ。
CFLAGS_SQLITE = $(C_STD_SQLITE) $(CFLAGS_MACHINE) -Os -ffunction-sections -fdata-sections \
                -Wno-long-long $(C_DIALECT_ERRORS) -DNDEBUG -D__KERNEL_BUILD__ $(if $(filter x86,$(ARCH)),$(SOFTFLOAT_FLAGS))
LDFLAGS = -m $(ELF_EMULATION) -T $(BUILD_OUT)/os32.ld -Map=$(BUILD_OUT)/kernel.map -nostdlib --nmagic --gc-sections \
	-L$(shell $(CC) -print-libgcc-file-name | xargs dirname)

# === 外部プログラム用フラグ ===
# 外部プログラムの素のインクルードパス。
#   -Iuserland/lib   ランタイム小物を "rt/dbgserial.h" 形式で引く
#   -Iinclude -Isys/arch/x86 -Isys/hal/gfx -Isys/hal/input -Isys/hal/sound -Isys/hal/time -Isys/include -Isys/platform/pc98        include/os32_kapi_shared.h ほか
# ライブラリ固有の -I はここには置かない。build/libs.mk の INC_<lib> を
# 必要なターゲットだけに渡すこと (一括で並べると層の逆流が隠れる)。
#
# -Isys/arch/$(INC_CPU) -Isys/platform/$(INC_MACHINE) は **足さない**。外部プログラムは
# CPL=3 で走り、in/out も cli/sti も #GP になるので sys/include/io.h を引く
# ソースが 1 本も無い (2026-09-15 に確認)。将来ユーザーランドが io.h を引くように
# なったら、それは特権命令を呼ぼうとしている印なので、-I を足す前に
# 「なぜ CPL=3 のコードが原始命令を要るのか」を先に疑うこと。
PROGRAM_FLAGS = $(USER_CFLAGS) $(call inc_base,$(INC_CPU),$(INC_MACHINE)) $(SDK_INC) -Iuserland/lib -I$(CROSS_DIR)/i386-elf/include
PROGRAM_LDFLAGS = -m $(ELF_EMULATION) -T $(SDK_TARGET_APP_LINK) -nostdlib --nmagic --gc-sections \
	-L$(LIBDIR) -L$(CROSS_DIR)/i386-elf/lib -L$(CROSS_DIR)/lib/gcc/i386-elf/13.2.0

# ライブラリアーカイブは --start-group で囲む。アーカイブは左から順に
# 一度しか走査されないため、並び順が依存順と食い違うと未解決シンボルになる。
# グループで囲めば解決しなくなるまで反復するので、並び順を気にしなくてよい。
LGRP_BEG = --start-group
LGRP_END = --end-group

# === CRT0 / デバッグオブジェクト ===
# 並びと中身は sdk/target_profile.py の crt_user・crt_resident (build/sdk-target.mk が引く)。
CRT0_USER_OBJ = $(SDK_TARGET_CRT_USER) $(SDK_USER_LIBC)
CRT0_RESIDENT_OBJ = $(SDK_TARGET_CRT_RESIDENT)
CRT0_OBJ = $(CRT0_USER_OBJ)
DBG_OBJ  = userland/lib/rt/dbgserial.o

# === デプロイ先 ===
HOSTDRV_DIR ?= /mnt/c/os32
NHD_DEPLOY = env NP21W_DIR='$(NP21W_DIR)' python3 tools/nhd_deploy.py
HOSTDRV_DEPLOY = env HOSTDRV_DIR='$(HOSTDRV_DIR)' python3 tools/hostdrv_deploy.py

CFLAGS_SQLITE += -include sdk/include/os32/os32_unit_stamp.h

# Optional cache for all C compilations; CCACHE= forces direct compilation.
# Keep path spelling/debug info intact (no base_dir rewriting or sloppiness).
CCACHE ?= $(shell command -v ccache 2>/dev/null)
RAW_CC := $(CC)
ifneq ($(strip $(CCACHE)),)
CC := $(CCACHE) compiler_check=content base_dir= sloppiness= hash_dir=true $(CC)
endif
SQLITE_CC = $(CC)
