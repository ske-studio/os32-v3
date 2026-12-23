# Keep the kernel export objects in link order.

MODULES += kdebug
MOD_kdebug_ON := pc98
MOD_kdebug_NEED := KDEBUG
MOD_kdebug_MK := build/kdebug.mk

MODULES += hwdev
MOD_hwdev_ON := pc98
MOD_hwdev_NEED := HWDEV
MOD_hwdev_MK := build/hwdev.mk

MODULES += sqlite
MOD_sqlite_ON := pc98
MOD_sqlite_NEED := SQLITE
MOD_sqlite_MK := build/sqlite-proto.mk

MODULES += fep
MOD_fep_ON := pc98
MOD_fep_NEED := FEP
MOD_fep_MK := build/fep-module.mk

MODULES += cd
MOD_cd_ON := pc98
MOD_cd_NEED := CD
MOD_cd_MK := build/cd-module.mk

MODULES += kcg
MOD_kcg_ON := pc98
MOD_kcg_NEED := KCG
MOD_kcg_SRCS := sys/dev/video/kcg/kcg_body.c
MOD_kcg_RESIDENT := sys/dev/video/kcg/kcg_module.c

MODULES += fm
MOD_fm_ON := pc98
MOD_fm_NEED := FM
MOD_fm_SRCS := $(addprefix sys/dev/sound/fm/,fm_body.c fm_adpcm.c fm.c opn_probe.c opn_chip.c)
MOD_fm_CFLAGS := -DOS32_FM_MODULE
MOD_fm_LDFLAGS := --gc-sections -u fm_module_ops
MOD_fm_LIBS = $(OPNA_KERNEL_ARCHIVE)
MOD_fm_RESIDENT := sys/dev/sound/fm/fm_module.c

MODULES += opna
MOD_opna_ON := pc98
MOD_opna_NEED := PC98_DEVICES
MOD_opna_SRCS := sys/dev/sound/soft_opna/opna_body.c
MOD_opna_LDFLAGS := --gc-sections -u opna_module_ops --defsym memcpy=kmemcpy --defsym memset=kmemset
MOD_opna_LIBS = $(OPNA_KERNEL_ARCHIVE)
MOD_opna_RESIDENT := sys/dev/sound/soft_opna/opna_module.c
MOD_opna_OWNER := デバイス固有実装|soft_opna

MODULES += pcm86
MOD_pcm86_ON := pc98
MOD_pcm86_NEED := FM
MOD_pcm86_SRCS := $(addprefix sys/dev/sound/pcm86/,pcm86_body.c pcm86_hw.c pcm86_io.c)
MOD_pcm86_RESIDENT := sys/dev/sound/pcm86/pcm86_module.c

MODULES += pcm
MOD_pcm_ON := pc98
MOD_pcm_NEED := PCM
MOD_pcm_SRCS := $(addprefix sys/dev/sound/cs4231/,pcm_body.c pcm_hw.c pcm_cs4231.c pcm_cs4231_math.c)
MOD_pcm_CFLAGS := -DOS32_PCM_MODULE
MOD_pcm_RESIDENT := sys/dev/sound/cs4231/pcm_module.c

MODULES += v86
MOD_v86_ON := pc98
MOD_v86_NEED := V86
MOD_v86_SRCS := $(addprefix sys/platform/pc98/legacy/,v86_body.c v86_io.c v86_pic.c v86_kbd.c v86_bios.c)
MOD_v86_CFLAGS := -DOS32_V86_MODULE
MOD_v86_RESIDENT := sys/platform/pc98/legacy/v86_module.c
MOD_v86_OWNER := 機種固有実装|pc98

MODULES += e82557
MOD_e82557_ON := pc98
MOD_e82557_NEED := LAN
MOD_e82557_SRCS := $(addprefix sys/dev/net/e82557/,e82557_body.c e82557.c e82557_eeprom.c e82557_desc.c nic_e82557.c)
MOD_e82557_CFLAGS := -DOS32_LAN_MODULE $(if $(filter 1,$(TICK_PROBE_BUILD)),-DLANBENCH_MEASURE)
MOD_e82557_RESIDENT := sys/dev/net/e82557/e82557_module.c

MODULES += lgy98
MOD_lgy98_ON := pc98
MOD_lgy98_NEED := PC98_DEVICES
MOD_lgy98_SRCS := $(addprefix sys/dev/net/ne2000/,lgy98_body.c lgy98.c ne2000.c ne2000_ring.c nic_lgy98.c)
MOD_lgy98_LIBS = $(BUILD_OUT)/lgy98/ne2000_io.o
MOD_lgy98_RESIDENT := sys/dev/net/ne2000/lgy98_module.c

MODULES += cirrus
MOD_cirrus_ON := pc98
MOD_cirrus_NEED := CIRRUS
MOD_cirrus_SRCS := $(addprefix sys/dev/video/cirrus/,cirrus_body.c cirrus_draw.c backend_cirrus.c wab_cirrus.c) \
    sys/platform/pc98/video/cirrus/wab_glue_xe10.c
MOD_cirrus_CFLAGS := -DOS32_CIRRUS_MODULE
MOD_cirrus_RESIDENT := sys/dev/video/cirrus/cirrus_module.c

MODULES += geforce
MOD_geforce_ON := pc98
MOD_geforce_NEED := GEFORCE
MOD_geforce_MK := build/geforce-module.mk

MODULES += trident
MOD_trident_ON := pc98
MOD_trident_NEED := TRIDENT
MOD_trident_SRCS := $(addprefix sys/dev/video/trident/,trident_body.c trident_draw.c backend_trident.c \
    probe.c regs.c default_dac.c state_save.c state_restore.c pc98_init.c vram.c mode_640.c) \
    sys/platform/pc98/video/route_ra266.c sys/platform/pc98/ra266_bwce.c \
    $(addprefix sys/dev/video/trident/,present.c palette.c screen.c video.c accel.c cursor.c \
    layer_cursor.c ddc1.c dpms.c lifecycle.c)
MOD_trident_RESIDENT := sys/dev/video/trident/trident_module.c

MODULES += usb
MOD_usb_ON := pc98
MOD_usb_MK := build/usb-module.mk

MODULES += awacs
MOD_awacs_ON := powermac
MOD_awacs_NEED := EXEC
MOD_awacs_SRCS := $(addprefix sys/dev/sound/awacs/,awacs_body.c awacs_codec.c awacs_hw.c)
MOD_awacs_LDFLAGS := --gc-sections -u awacs_module_ops
MOD_awacs_RESIDENT := sys/platform/powermac/snd_boot.c
