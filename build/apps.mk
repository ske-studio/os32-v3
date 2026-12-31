CRT_SYSCALLS_DEPS := sdk/allocator/nano_adapter.c sdk/allocator/nano_adapter.h
# 両機種の命令と診断。APP_NAMES は既存の配布対象に限る。
app_sources = $(wildcard $(1)/*.c $(1)/$(ARCH)/*.c $(1)/$(PLATFORM)/*.c)
C_CMDS := $(call app_sources,userland/cmds)
DIAG_SOURCES := $(call app_sources,userland/diag)
APPS_system := lz4 gfxmodes gfxdiag hsync
APPS_diag := sndl_test fep_meta_test lanbench
APP_NAMES := $(basename $(notdir $(C_CMDS))) $(APPS_system) $(APPS_diag)
$(foreach f,$(C_CMDS) $(DIAG_SOURCES),$(eval APP_DIR_$(basename $(notdir $(f))) := $(patsubst %/,%,$(dir $(f)))))
$(foreach n,$(APPS_system),$(eval APP_DIR_$(n) := userland/system))

APP_CF_cfg = -Os -Ibuild/out/gen/i18n $(INC_libos32cfg)
APP_GRP_cfg = $(LIBCFG_OBJ) $(LIBMSG_OBJ)
APP_DEP_cfg = userland/lib/cfg/libos32cfg.h $(MSG_HEADERS) userland/lib/msg/os32_msg.h
APP_CF_hsync := -Os
APP_IN_hsync = $(HSYNC_OBJ)
APP_DEP_hsync := userland/system/ext2_need.h userland/system/hsync_protect.inc userland/system/hsync_fep.inc \
    sys/kern/exec/os32x_hdr.c sys/kern/exec/os32x_hdr.h sys/include/endian_le.h sys/arch/$(ARCH)/arch_exec_image.h
APP_CF_lz4 := -Ilib -Isys/kern
APP_IN_lz4 = $(LIB_PREFIX)lib/lz4_prog.o
APP_DEP_v86 = userland/lib/snd/sndreset.h
APP_DEP_lanbench := userland/diag/lanbench_core.h lib/crc32_core.inc
APP_CF_mplay = -Ilib
APP_DEP_mplay = lib/utf8.h $(SDK_KAPI_HDR)
APP_IN_mplay = $(APP_OUT)/lib/rt/out.o
APP_GRP_mplay = $(LIBDIR)/libos32media.a $(LIBDIR)/libos32cd.a $(LIBDIR)/libos32sndl.a $(UTF8_OBJ) $(LIBDIR)/libnestegg.a $(LIBDIR)/libtremor.a $(LIBDIR)/libdrflac.a $(LIBDIR)/libac3.a $(GFX2_OBJ)
ifeq ($(MEDIA_PATENT),1)
APP_IN_mplay += $(PAT_FORMATS)
APP_GRP_mplay += $(LIBDIR)/libos32mediapat.a
endif
APP_GRP_cdimg = $(LIBDIR)/libos32cd.a $(UTF8_OBJ) $(LIBDIR)/libdrflac.a
APP_GRP_sndl_test = $(SNDL_FAULT) $(LIBDIR)/libos32sndl.a
APP_DEP_sndl_test := userland/diag/sndl_midi.inc
APP_GRP_gfxmodes = $(GFX2_OBJ)
APP_DEP_gfxmodes := sdk/include/os32/os32_gfx2_draw.h
APP_GRP_gfxdiag = $(GFX_LEGACY) $(GFX_LEGACY_LIB) $(GFX2_OBJ) $(LIBDIR)/libos32g3d.a
APP_DEP_gfxdiag := sdk/include/os32/os32_gfx2_video.h userland/system/gfxdiag_mpeg.h sdk/include/os32/os32_gfx2_mpeg.h userland/system/gfxdiag_calc.h
APP_DEP_gfxdiag += userland/system/gfxdiag_overlay.h

APP_GRP_g3ddemo = $(DIAG_GUI) $(LIBDIR)/libos32g3d.a $(GFX2_OBJ) $(LIBMATH_OBJ)
APP_CF_g3ddemo = $(INC_libos32math)
APP_IN_cdimg = $(APP_OUT)/lib/rt/out.o
APP_IN_grep = $(APP_OUT)/lib/rt/out.o
APP_IN_hexdump = $(APP_OUT)/lib/rt/out.o
APP_IN_less = $(APP_OUT)/lib/rt/out.o $(UTF8_OBJ)
APP_CF_less = -Os -Ilib
APP_DEP_less = lib/utf8.h
APP_MSG_NAMES := mplay cdimg g3ddemo less hexdump grep fsck fdisk v86
define APP_MESSAGES
APP_CF_$(1) += -Ibuild/out/gen/i18n
APP_GRP_$(1) += $$(LIBMSG_OBJ)
APP_DEP_$(1) += $$(MSG_HEADERS) userland/lib/msg/os32_msg.h
endef
$(foreach n,$(APP_MSG_NAMES),$(eval $(call APP_MESSAGES,$(n))))

# $(1) は userland 以下の拡張子なしのパス。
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
$(foreach n,$(DIAG_MAIN) h2_stack512,$(eval APP_DIR_$(n) := userland/diag))
APP_SRC_h2_stack512 := h2_stack
$(foreach n,$(DIAG_MAIN),$(eval APP_SRC_$(n) := $(n)/main))
APP_MK_h2_stack512 := --stack $(H2_STACK512_BYTES)
APP_MK_mem_stat_compat_test := --compat-api
APP_MK_paldac := --gfx
APP_LD_klibc_test := -u _printf_float
APP_DEP_trim_front := sdk/allocator/nano_adapter.h
APP_DEP_trim_back := sdk/allocator/nano_adapter.h
APP_DEP_h2_stack := userland/diag/h2_stack_probe.h userland/diag/h2_stack_probe.inc sys/include/memmap.h sdk/include/os32/os32_gui_shared.h
APP_DEP_h2_stack512 := $(APP_DEP_h2_stack)

define TEST_LIBS
APP_GRP_$(1) = $(2)
APP_CF_$(1) = $(3)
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

APP_GRP_paldac = $(GFX2_OBJ)
APP_CF_trim_front = -Isdk/allocator
APP_CF_trim_back = -Isdk/allocator
APP_CF_h2_stack512 = -DH2_STACK_BYTES=$(H2_STACK512_BYTES)

RUST_TESTS := hello_gfx alloc_demo trim_back_rs math_test_rs gui_demo v12_api_test t5a_display lease_test
RUST_ARCH_TESTS := $(notdir $(patsubst %/Cargo.toml,%,$(wildcard userland/rust/$(ARCH)/*/Cargo.toml)))
RUST_TESTS += $(RUST_ARCH_TESTS)
$(foreach n,hello_gfx gdi_test,$(eval RUST_LIB_$(n) = $$(GFX2_OBJ)))
RUST_LIB_t5a_display = $(LIBMSG_OBJ)
RUST_FLAGS_gdi_test = $(if $(KDEBUG_MEASURE_FLAG),--features kdebug-measure)
