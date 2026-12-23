# Source ownership and ordered selection, shared by make and host queries.
ifeq ($(filter $(PLATFORM),pc98 powermac),)
$(error unsupported PLATFORM $(PLATFORM))
endif
# 像の構成 (docs/design/build/select.md §3-1): 像が機能の値と順の式を決める。
# PowerPC は旗 (KBOOT_*) でも像を選べるので、先に旗と IMAGE を突き合わせる。
PPC_FLAGS_MK ?= sys/conf/images/ppc-flags.mk
ifeq ($(ARCH),ppc)
include $(PPC_FLAGS_MK)
endif
IMAGE ?= $(PLATFORM)
ifeq ($(wildcard sys/conf/images/$(IMAGE).mk),)
$(error unknown IMAGE $(IMAGE))
endif
include sys/conf/images/$(IMAGE).mk
ifneq ($(ARCH)-$(PLATFORM),$(IMAGE_TARGET))
$(error IMAGE $(IMAGE) is for $(IMAGE_TARGET), not $(ARCH)-$(PLATFORM))
endif
IMAGE_FEATURES = LINK EXEC USERSHELL USB PC98_PENDING LOOP IDE
# 像の機能は像のファイルだけが決める。組み方を変える時は IMAGE を選ぶ。
$(foreach f,$(IMAGE_FEATURES),$(if $(findstring command,$(origin FEATURE_$(f))),$(error FEATURE_$(f) is fixed by IMAGE $(IMAGE); choose another IMAGE)))
$(foreach f,$(IMAGE_FEATURES),$(if $(filter-out 1,$(words $(filter 0 1,$(FEATURE_$(f))))),$(error invalid FEATURE_$(f))))
$(foreach f,USERSHELL USB LOOP,$(if $(filter 1,$(FEATURE_$(f))),$(if $(filter 1,$(FEATURE_EXEC)),,$(error FEATURE_$(f) requires FEATURE_EXEC))))
include build/sources/order.mk
include build/sources/common.mk
include build/arch/$(ARCH)-sources.mk
include build/platform/$(PLATFORM).mk
ifneq ($(ARCH),$(SUPPORTED_ARCH))
$(error unsupported ARCH/PLATFORM $(ARCH)/$(PLATFORM))
endif
FEATURES = v86 x87 pc98-devices geforce trident cirrus pcm fm lan kcg cd fep sqlite hwdev kdebug
FEATURE_V86 ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_V86))),1)
$(error invalid FEATURE_V86)
endif
ifeq ($(FEATURE_V86),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_V86 on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/v86.mk
else ifeq ($(FEATURE_EXEC),1)
C_FEATURES += sys/kern/exec/legacy_guest_absent.c
endif
FEATURE_X87 ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_X87))),1)
$(error invalid FEATURE_X87)
endif
ifeq ($(FEATURE_X87),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_X87 on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/x87.mk
endif
FEATURE_PC98_DEVICES ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_PC98_DEVICES))),1)
$(error invalid FEATURE_PC98_DEVICES)
endif
ifeq ($(FEATURE_PC98_DEVICES),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_PC98_DEVICES on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/pc98-devices.mk
endif
FEATURE_GEFORCE ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_GEFORCE))),1)
$(error invalid FEATURE_GEFORCE)
endif
ifeq ($(FEATURE_GEFORCE),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_GEFORCE on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/geforce.mk
endif
FEATURE_TRIDENT ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_TRIDENT))),1)
$(error invalid FEATURE_TRIDENT)
endif
ifeq ($(FEATURE_TRIDENT),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_TRIDENT on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/trident.mk
endif
FEATURE_CIRRUS ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_CIRRUS))),1)
$(error invalid FEATURE_CIRRUS)
endif
ifeq ($(FEATURE_CIRRUS),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_CIRRUS on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/cirrus.mk
endif
FEATURE_PCM ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_PCM))),1)
$(error invalid FEATURE_PCM)
endif
ifeq ($(FEATURE_PCM),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_PCM on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/pcm.mk
endif
FEATURE_FM ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_FM))),1)
$(error invalid FEATURE_FM)
endif
ifeq ($(FEATURE_FM),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_FM on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/fm.mk
endif
FEATURE_LAN ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_LAN))),1)
$(error invalid FEATURE_LAN)
endif
ifeq ($(FEATURE_LAN),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_LAN on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/lan.mk
endif
FEATURE_KCG ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_KCG))),1)
$(error invalid FEATURE_KCG)
endif
ifeq ($(FEATURE_KCG),1)
include sys/conf/features/kcg.mk
endif
FEATURE_EXFAT ?= 0
ifneq ($(filter 0 1,$(FEATURE_EXFAT)),$(FEATURE_EXFAT))
$(error invalid FEATURE_EXFAT)
endif
ifneq ($(words $(FEATURE_EXFAT)),1)
$(error invalid FEATURE_EXFAT)
endif

FEATURE_CD ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_CD))),1)
$(error invalid FEATURE_CD)
endif
ifeq ($(FEATURE_CD),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_CD on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/cd.mk
endif
FEATURE_FEP ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_FEP))),1)
$(error invalid FEATURE_FEP)
endif
ifeq ($(FEATURE_FEP),1)
include sys/conf/features/fep.mk
else ifeq ($(ARCH)-$(FEATURE_EXEC),ppc-1)
C_FEATURES += sys/kern/ime/fep_module.c
endif
FEATURE_SQLITE ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_SQLITE))),1)
$(error invalid FEATURE_SQLITE)
endif
ifeq ($(FEATURE_SQLITE),1)
# The SQLite VFS needs the filesystem services owned by EXEC.
ifneq ($(FEATURE_EXEC),1)
$(error FEATURE_SQLITE requires FEATURE_EXEC)
endif
ifneq ($(FEATURE_FEP),1)
$(error FEATURE_SQLITE requires FEATURE_FEP)
endif
include sys/conf/features/sqlite.mk
endif
FEATURE_HWDEV ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_HWDEV))),1)
$(error invalid FEATURE_HWDEV)
endif
ifeq ($(FEATURE_HWDEV),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error unsupported FEATURE_HWDEV on $(ARCH)-$(PLATFORM))
endif
include sys/conf/features/hwdev.mk
endif
FEATURE_KDEBUG ?= $(DEFAULT_FEATURE_VALUE)
ifneq ($(words $(filter 0 1,$(FEATURE_KDEBUG))),1)
$(error invalid FEATURE_KDEBUG)
endif
ifeq ($(FEATURE_KDEBUG),1)
ifeq ($(ARCH)-$(PLATFORM),ppc-powermac)
ifneq ($(FEATURE_EXEC),1)
$(error FEATURE_KDEBUG requires FEATURE_EXEC)
endif
C_FEATURES += sys/kern/kdebug/kdebug_module.c sys/kern/module/debug_probe.c
else
include sys/conf/features/kdebug.mk
endif
endif
ifeq ($(FEATURE_V86),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_V86 requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_PC98_DEVICES),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_PC98_DEVICES requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_GEFORCE),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_GEFORCE requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_GEFORCE),1)
ifneq ($(FEATURE_HWDEV),1)
$(error FEATURE_GEFORCE requires FEATURE_HWDEV)
endif
endif
ifeq ($(FEATURE_TRIDENT),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_TRIDENT requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_CIRRUS),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_CIRRUS requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_PCM),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_PCM requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_FM),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_FM requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_LAN),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_LAN requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_CD),1)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error FEATURE_CD requires FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(FEATURE_FEP),1)
ifneq ($(FEATURE_SQLITE),1)
$(error FEATURE_FEP requires FEATURE_SQLITE)
endif
endif
ifeq ($(FEATURE_HWDEV),1)
ifneq ($(FEATURE_KDEBUG),1)
$(error FEATURE_HWDEV requires FEATURE_KDEBUG)
endif
endif

# exec のフックの旗は arch を問わず渡す。無い時の実体は exec を持つ像だけが組む。
include build/sources/hooks.mk
KERNEL_CFLAGS_EXTRA += $(HOOK_DEFS)
C_COMMON_EXEC_HOOKS = $(if $(filter 1,$(FEATURE_EXEC)),$(C_COMMON_HOOKS_ABSENT))
ifeq ($(IMAGE_ORDER),kboot)
# kboot の像: arch・platform の持ち物も像の機能ごとの組から選ぶ。リンクの並びは所有者集合の順
# (sys/arch/ppc/kernel.ld が入口を .text.entry で先頭に置くので、並びに意味は無い。順の一覧は持たない)。
image_owned = $($(1)_CORE) $(foreach f,$(IMAGE_FEATURES),$(if $(filter 1,$(FEATURE_$(f))),$($(1)_$(f)),$($(1)_NO$(f))))
C_ARCH += $(call image_owned,C_ARCH)
C_PLATFORM += $(call image_owned,C_PLATFORM)
GAS_SELECTED = $(call image_owned,GAS_ARCH)
GAS_KERNEL = $(GAS_SELECTED)
endif
ifneq ($(words $(C_SELECTED)),$(words $(sort $(C_SELECTED))))
$(error duplicate source owner)
endif
LANSTIM := $(or $(filter x86-1,$(ARCH)-$(TICK_PROBE_BUILD)),$(filter ppc-1-1,$(ARCH)-$(INPUT_MEASURE_DIAG_BUILD)-$(FEATURE_KDEBUG)))
SHELL_SRC := $(filter-out $(if $(LANSTIM),,userland/shell/lanbench_session.c),$(wildcard userland/shell/*.c))
C_DIAGNOSTICS = $(DIAGNOSTIC_SPLASH_DIAG_BUILD) $(DIAGNOSTIC_SPLASH_OBS_BUILD) $(DIAGNOSTIC_PCM_E4_DIAG_BUILD) $(DIAGNOSTIC_TICK_PROBE_BUILD) $(DIAGNOSTIC_SND_GAP_BUILD)
ifeq ($(SND_GAP_BUILD),1)
ifneq ($(ARCH)-$(PLATFORM)-$(FEATURE_KDEBUG)-$(FEATURE_PCM),x86-pc98-1-1)
$(error sound gap diagnostics require x86-pc98 kdebug and PCM)
endif
DIAGNOSTIC_SND_GAP_BUILD = sys/kern/kdebug/snd_gap.c
endif
ifeq ($(TICK_PROBE_BUILD),1)
ifneq ($(ARCH)-$(PLATFORM)-$(FEATURE_KDEBUG),x86-pc98-1)
$(error tick probe requires x86-pc98 kdebug)
endif
DIAGNOSTIC_TICK_PROBE_BUILD = sys/kern/time/tick_probe.c sys/platform/pc98/snd_writer_probe.c
endif
# KNOWN_FEATURE_VARIABLES は今の 15 個のまま (build/targets/x86-pc98.mk の「0 があれば止める」が読む)。
KNOWN_FEATURE_VARIABLES = $(addprefix FEATURE_,$(shell echo $(FEATURES) | tr 'a-z-' 'A-Z_'))
IMAGE_FEATURE_VARIABLES = $(addprefix FEATURE_,$(IMAGE_FEATURES)) FEATURE_EXFAT
ifeq ($(PLATFORM),powermac)
IMAGE_FEATURE_VARIABLES += FEATURE_GEM_MODULE
endif
ifneq ($(filter-out $(KNOWN_FEATURE_VARIABLES) $(IMAGE_FEATURE_VARIABLES),$(filter FEATURE_%,$(.VARIABLES))),)
$(error unknown feature variable $(filter-out $(KNOWN_FEATURE_VARIABLES) $(IMAGE_FEATURE_VARIABLES),$(filter FEATURE_%,$(.VARIABLES))))
endif

ifeq ($(SPLASH_DIAG_BUILD)$(SPLASH_OBS_BUILD),11)
$(error SPLASH_DIAG_BUILD and SPLASH_OBS_BUILD are mutually exclusive)
endif
ifneq ($(filter 1,$(SPLASH_DIAG_BUILD) $(SPLASH_OBS_BUILD)),)
ifneq ($(FEATURE_PC98_DEVICES),1)
$(error splash diagnostics require FEATURE_PC98_DEVICES)
endif
endif
ifeq ($(PCM_E4_DIAG_BUILD),1)
ifneq ($(FEATURE_PCM),1)
$(error PCM diagnostics require FEATURE_PCM)
endif
endif

# Isolated 1 kHz PC-98 test image; the product default remains 100 Hz.
ifeq ($(TICK1K),1)
ifneq ($(ARCH)-$(PLATFORM),x86-pc98)
$(error TICK1K requires x86-pc98)
endif
KERNEL_CFLAGS_EXTRA += -DPIT_IRQ_HZ=1000
endif
