# 両機種の命令と診断。APP_NAMES は既存の配布対象に限る。
app_sources = $(wildcard $(1)/*.c $(1)/$(ARCH)/*.c $(1)/$(PLATFORM)/*.c)
C_CMDS := $(call app_sources,userland/cmds)
DIAG_SOURCES := $(call app_sources,userland/diag)
APPS_system := lz4 gfxmodes gfxdiag hsync
APPS_diag := sndl_test fep_meta_test lanbench
APP_NAMES := $(basename $(notdir $(C_CMDS))) $(APPS_system) $(APPS_diag)
$(foreach f,$(C_CMDS) $(DIAG_SOURCES),$(eval APP_DIR_$(basename $(notdir $(f))) := $(patsubst %/,%,$(dir $(f)))))
$(foreach n,$(APPS_system),$(eval APP_DIR_$(n) := userland/system))

APP_CF_cfg.pc98 = -Ibuild/out/gen/i18n $(INC_libos32cfg)
APP_GRP_cfg = $(LIBCFG_OBJ) $(LIBMSG_OBJ)
APP_DEP_cfg.pc98 = userland/lib/cfg/libos32cfg.h $(MSG_HEADERS) userland/lib/msg/os32_msg.h
APP_CF_cfg.powermac := -Ibuild/out/gen/i18n
APP_DEP_cfg.powermac = $(MSG_HEADERS)

APP_CF_tar.pc98 := -DMTAR_NO_STDIO -Ilib/microtar
APP_IN_tar = $(LIB_PREFIX)lib/microtar/microtar_prog.o
APP_DEP_tar.pc98 := lib/microtar/microtar.h
APP_CF_tar.powermac := $(APP_CF_tar.pc98)

APP_CF_hsync.powermac := -I. -Isys/arch/$(INC_CPU) -Isys/platform/$(INC_MACHINE) -Isys/include
APP_IN_hsync.powermac = $(HSYNC_OBJ)

APP_CF_lz4.pc98 := -Ilib -Isys/kern
APP_IN_lz4 = $(LIB_PREFIX)lib/lz4_prog.o
APP_CF_lz4.powermac := -Ilib -Isys/include -O0

APP_CF_wget.pc98 = $(INC_libos32host)
APP_GRP_wget = $(LIBHOST_OBJ)
APP_DEP_wget.pc98 := userland/lib/host/libos32host.h

APP_CF_lpr.pc98 = $(INC_libos32host)
APP_GRP_lpr = $(LIBHOST_OBJ)
APP_DEP_lpr.pc98 := userland/lib/host/libos32host.h

APP_CF_hclip.pc98 = $(INC_libos32host)
APP_GRP_hclip = $(LIBHOST_OBJ)
APP_DEP_hclip.pc98 := userland/lib/host/libos32host.h

APP_CF_hdate.pc98 = $(INC_libos32host)
APP_GRP_hdate = $(LIBHOST_OBJ)
APP_DEP_hdate.pc98 := userland/lib/host/libos32host.h

APP_CF_imgconv.pc98 = $(INC_libos32host)
APP_GRP_imgconv = $(LIBHOST_OBJ)
APP_DEP_imgconv.pc98 := userland/lib/host/libos32host.h

APP_CF_imgview.pc98 = $(INC_libos32host) $(INC_libos32gfx2)
APP_GRP_imgview = $(LIBHOST_OBJ) $(GFX2_OBJ)
APP_DEP_imgview.pc98 := userland/lib/host/libos32host.h

APP_DEP_v86.pc98 := userland/lib/snd/sndreset.h
APP_DEP_ime.pc98 := userland/cmds/ime_info.inc
APP_DEP_ime.powermac := $(APP_DEP_ime.pc98)
APP_DEP_lanbench.powermac := userland/diag/lanbench_core.h lib/crc32_core.inc

APP_GRP_sndl_test = $(SNDL_FAULT) $(LIBDIR)/libos32sndl.a
APP_DEP_sndl_test.pc98 := userland/diag/sndl_midi.inc
APP_DEP_sndl_test.powermac := $(APP_DEP_sndl_test.pc98)

APP_GRP_gfxmodes = $(GFX2_OBJ)
APP_DEP_gfxmodes.powermac := userland/lib/rt/diag_wait.h sdk/include/os32/os32_gfx2_draw.h

APP_GRP_gfxdiag = $(GFX_LEGACY) $(GFX2_OBJ)
APP_DEP_gfxdiag.pc98 := sdk/include/os32/os32_gfx2_video.h userland/system/gfxdiag_mpeg.h
APP_DEP_gfxdiag.powermac := $(APP_DEP_gfxdiag.pc98) sdk/include/os32/os32_gfx2_mpeg.h

APP_MSG_NAMES := man less more hexdump wc grep diff df fsck fdisk stat tar sort tee touch tail head ime hclip imgconv imgview osriview wget lpr hdate v86
define APP_MESSAGES
APP_CF_$(1).pc98 += -Ibuild/out/gen/i18n
APP_GRP_$(1) += $$(LIBMSG_OBJ)
APP_DEP_$(1).pc98 = $(APP_DEP_$(1).pc98) $$(MSG_HEADERS) userland/lib/msg/os32_msg.h
APP_CF_$(1).powermac += -Ibuild/out/gen/i18n
APP_DEP_$(1).powermac = $(APP_DEP_$(1).powermac) $$(MSG_HEADERS) userland/lib/msg/os32_msg.h
endef
$(foreach n,du find $(APP_MSG_NAMES),$(eval $(call APP_MESSAGES,$(n))))

APP_MK_sh.powermac := --stack 65536 --heap 131072 --launcher

# $(1) は拡張子なしのパス。PowerMac は宣言だけを使う。
define APP_CONF_SH
_api=$$(awk '$$1 == "$(1)" { print $$2 }' build/app.conf); \
_heap=$$(awk '$$1 == "$(1)" { print $$3 }' build/app.conf); \
_decl=$$(awk '$$1 == "$(1)" { print $$4 }' build/app.conf); \
_api=$${_api:-7}; \
_heap=$${_heap:-0}; \
case "$$_decl" in \
    gfx+cui) _decl="--gfx --cui-only" ;; \
    gfx) _decl="--gfx" ;; \
    cui) _decl="--cui-only" ;; \
    launcher) _decl="--launcher" ;; \
    *) _decl="" ;; \
esac
endef

# 診断の入力。単独の .c は自動登録し、別名・別の入口だけを指定する。
DIAG_MAIN := faultprobe
DIAG_C := $(basename $(notdir $(DIAG_SOURCES)))
# PC-98 は tickprobe を kernel-tick-probe の専用規則で組む。
C_TESTS = $(filter-out userland/diag/tickprobe.c,$(DIAG_SOURCES))
H2_STACK512_BYTES := 524288

define TEST_LIBS
DIAG_LIB_$(1) = $(2)
DIAG_CF_$(1) = $(3)
DIAG_LINK += $(1)
endef
$(eval $(call TEST_LIBS,gxcur,$$(DIAG_GUI) $$(GFX2_OBJ),))
$(eval $(call TEST_LIBS,gxfull,$$(GFX2_OBJ),))
$(eval $(call TEST_LIBS,hal_test,$$(GFX2_OBJ),))
$(eval $(call TEST_LIBS,gfx200_test,$$(GFX2_OBJ),$$(INC_libos32gfx)))
$(eval $(call TEST_LIBS,gfx_demo200,$$(GFX2_OBJ),$$(INC_libos32gfx)))
$(eval $(call TEST_LIBS,db_test,$$(LIBOS32DB_OBJ),$$(INC_libos32db)))
$(eval $(call TEST_LIBS,dbq,$$(LIBOS32DB_OBJ),$$(INC_libos32db)))
$(eval $(call TEST_LIBS,e2test,,))
$(eval $(call TEST_LIBS,math_test,$$(LIBMATH_OBJ),$$(INC_libos32math)))
$(eval $(call TEST_LIBS,in2_test,$$(UTF8_OBJ),-Ilib))
$(eval $(call TEST_LIBS,asset_test,$$(LIBASSET_OBJ),$$(INC_libos32asset)))
$(eval $(call TEST_LIBS,ecs_test,$$(LIBECS_OBJ) $$(LIBMATH_OBJ),$$(INC_libos32ecs)))
$(eval $(call TEST_LIBS,save_test,$$(LIBSAVE_OBJ),$$(INC_libos32save)))
$(eval $(call TEST_LIBS,mgx_test,$$(LIBMGX_OBJ),$$(INC_libos32mgx)))

DIAG_LIB_paldac = $(GFX2_OBJ)
DIAG_CF_trim_front = -Isdk/allocator
DIAG_CF_trim_back = -Isdk/allocator
DIAG_CF_h2_stack512 = -DH2_STACK_BYTES=$(H2_STACK512_BYTES)

RUST_TESTS := hello_gfx alloc_demo trim_back_rs math_test_rs gui_demo v12_api_test t5a_display lease_test
RUST_ARCH_TESTS := $(notdir $(patsubst %/Cargo.toml,%,$(wildcard userland/rust/$(ARCH)/*/Cargo.toml)))
RUST_TESTS += $(RUST_ARCH_TESTS)
$(foreach n,hello_gfx gdi_test,$(eval RUST_LIB_$(n) = $$(GFX2_OBJ)))
RUST_LIB_t5a_display = $(LIBMSG_OBJ)
