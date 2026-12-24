# 両機種で使う命令。補助オブジェクトの作り方は機種ごとの規則に残す。
APPS_cmds := $(basename $(notdir $(wildcard userland/cmds/*.c)))
APPS_system := lz4 gfxmodes gfxdiag hsync
APPS_diag := sndl_test fep_meta_test pcm_test pcm_play lanbench
APP_ONLY_v86 := pc98
APP_NAMES := $(strip $(foreach g,cmds system diag,$(foreach n,$(APPS_$(g)),$(if $(filter-out $(PLATFORM),$(APP_ONLY_$(n))),,$(n)))))
$(foreach g,cmds system diag,$(foreach n,$(APPS_$(g)),$(eval APP_DIR_$(n) := userland/$(g))))

APP_CF_cfg.pc98 = -Ibuild/out/gen/i18n $(INC_libos32cfg)
APP_GRP_cfg.pc98 = $(LIBCFG_OBJ) $(LIBMSG_OBJ)
APP_DEP_cfg.pc98 = userland/lib/cfg/libos32cfg.h $(MSG_HEADERS) userland/lib/msg/os32_msg.h
APP_CF_cfg.powermac := -Ibuild/out/gen/i18n
APP_IN_cfg.powermac = $(filter $(PPC_CLIENT_DIR)/userland/lib/cfg/%,$(PPC_CLIENT_OBJ)) $(PPC_MSG_OBJ)
APP_DEP_cfg.powermac = $(MSG_HEADERS)

APP_CF_tar.pc98 := -DMTAR_NO_STDIO -Ilib/microtar
APP_IN_tar.pc98 := lib/microtar/microtar_prog.o
APP_DEP_tar.pc98 := lib/microtar/microtar.h
APP_CF_tar.powermac := $(APP_CF_tar.pc98)
APP_IN_tar.powermac = $(PPC_USER_OUT)/microtar.o

APP_CF_hsync.powermac := -I. -Isys/arch/$(INC_CPU) -Isys/platform/$(INC_MACHINE) -Isys/include
APP_IN_hsync.powermac = $(PPC_HSYNC_OBJ)

APP_CF_lz4.pc98 := -Ilib -Isys/kern
APP_IN_lz4.pc98 := lib/lz4_prog.o
APP_CF_lz4.powermac := -Ilib -Isys/include -O0
APP_IN_lz4.powermac = $(PPC_USER_OUT)/lz4_lib.o

APP_CF_wget.pc98 = $(INC_libos32host)
APP_GRP_wget.pc98 = $(LIBHOST_OBJ)
APP_DEP_wget.pc98 := userland/lib/host/libos32host.h
APP_IN_wget.powermac = $(filter $(PPC_CLIENT_DIR)/userland/lib/host/%,$(PPC_CLIENT_OBJ))

APP_CF_lpr.pc98 = $(INC_libos32host)
APP_GRP_lpr.pc98 = $(LIBHOST_OBJ)
APP_DEP_lpr.pc98 := userland/lib/host/libos32host.h
APP_IN_lpr.powermac = $(filter $(PPC_CLIENT_DIR)/userland/lib/host/%,$(PPC_CLIENT_OBJ))

APP_CF_hclip.pc98 = $(INC_libos32host)
APP_GRP_hclip.pc98 = $(LIBHOST_OBJ)
APP_DEP_hclip.pc98 := userland/lib/host/libos32host.h
APP_IN_hclip.powermac = $(filter $(PPC_CLIENT_DIR)/userland/lib/host/%,$(PPC_CLIENT_OBJ))

APP_CF_hdate.pc98 = $(INC_libos32host)
APP_GRP_hdate.pc98 = $(LIBHOST_OBJ)
APP_DEP_hdate.pc98 := userland/lib/host/libos32host.h
APP_IN_hdate.powermac = $(filter $(PPC_CLIENT_DIR)/userland/lib/host/%,$(PPC_CLIENT_OBJ))

APP_CF_imgconv.pc98 = $(INC_libos32host)
APP_GRP_imgconv.pc98 = $(LIBHOST_OBJ)
APP_DEP_imgconv.pc98 := userland/lib/host/libos32host.h
APP_IN_imgconv.powermac = $(PPC_CLIENT_OBJ)

APP_CF_imgview.pc98 = $(INC_libos32host) $(INC_libos32gfx2)
APP_GRP_imgview.pc98 = $(LIBHOST_OBJ) $(GFX2_OBJ)
APP_DEP_imgview.pc98 := userland/lib/host/libos32host.h
APP_IN_imgview.powermac = $(PPC_CLIENT_OBJ) $(PPC_GFX2)

APP_DEP_v86.pc98 := userland/lib/snd/sndreset.h
APP_DEP_ime.pc98 := userland/cmds/ime_info.inc
APP_DEP_ime.powermac := $(APP_DEP_ime.pc98)
APP_DEP_lanbench.powermac := userland/diag/lanbench_core.h lib/crc32_core.inc

APP_GRP_sndl_test.pc98 = userland/x86/sndl_fault.o $(LIBDIR)/libos32sndl.a
APP_DEP_sndl_test.pc98 := userland/diag/sndl_midi.inc
APP_IN_sndl_test.powermac = $(PPC_USER_OUT)/sndl_fault.o $(PPC_USER_OUT)/libos32sndl.a
APP_DEP_sndl_test.powermac := $(APP_DEP_sndl_test.pc98)

APP_GRP_gfxmodes.pc98 = $(GFX2_OBJ)
APP_IN_gfxmodes.powermac = $(PPC_GFX2)
APP_DEP_gfxmodes.powermac := userland/lib/rt/diag_wait.h sdk/include/os32/os32_gfx2_draw.h

APP_GRP_gfxdiag.pc98 = userland/system/gfxdiag_legacy.o $(LIBDIR)/libos32pc98.a $(GFX2_OBJ)
APP_DEP_gfxdiag.pc98 := sdk/include/os32/os32_gfx2_video.h userland/system/gfxdiag_mpeg.h
APP_IN_gfxdiag.powermac = $(PPC_USER_OUT)/gfxdiag_legacy_nosys.o $(PPC_GFX2)
APP_DEP_gfxdiag.powermac := $(APP_DEP_gfxdiag.pc98) sdk/include/os32/os32_gfx2_mpeg.h

APP_MSG_NAMES := man less more hexdump wc grep diff df fsck fdisk stat tar sort tee touch tail head ime hclip imgconv imgview osriview wget lpr hdate v86
define APP_MESSAGES
APP_CF_$(1).pc98 += -Ibuild/out/gen/i18n
APP_GRP_$(1).pc98 += $$(LIBMSG_OBJ)
APP_DEP_$(1).pc98 = $(APP_DEP_$(1).pc98) $$(MSG_HEADERS) userland/lib/msg/os32_msg.h
APP_CF_$(1).powermac += -Ibuild/out/gen/i18n
APP_IN_$(1).powermac += $$(PPC_MSG_OBJ)
APP_DEP_$(1).powermac = $(APP_DEP_$(1).powermac) $$(MSG_HEADERS) userland/lib/msg/os32_msg.h
endef
$(foreach n,$(APP_MSG_NAMES),$(eval $(call APP_MESSAGES,$(n))))

APP_MK_sh.powermac := --stack 65536 --heap 131072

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
    launcher) _decl="$(if $(filter pc98,$(PLATFORM)),--launcher)" ;; \
    *) _decl="" ;; \
esac
endef
