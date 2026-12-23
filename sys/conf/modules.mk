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
MOD_fm_MK := build/fm-module.mk

MODULES += opna
MOD_opna_ON := pc98
MOD_opna_NEED := PC98_DEVICES
MOD_opna_MK := build/opna-module.mk

MODULES += pcm86
MOD_pcm86_ON := pc98
MOD_pcm86_NEED := FM
MOD_pcm86_MK := build/pcm86-module.mk

MODULES += pcm
MOD_pcm_ON := pc98
MOD_pcm_NEED := PCM
MOD_pcm_MK := build/pcm-module.mk

MODULES += v86
MOD_v86_ON := pc98
MOD_v86_NEED := V86
MOD_v86_MK := build/v86-module.mk

MODULES += lan
MOD_lan_ON := pc98
MOD_lan_NEED := LAN
MOD_lan_MK := build/lan-module.mk

MODULES += cirrus
MOD_cirrus_ON := pc98
MOD_cirrus_NEED := CIRRUS
MOD_cirrus_MK := build/cirrus-module.mk

MODULES += geforce
MOD_geforce_ON := pc98
MOD_geforce_NEED := GEFORCE
MOD_geforce_MK := build/geforce-module.mk

MODULES += trident
MOD_trident_ON := pc98
MOD_trident_NEED := TRIDENT
MOD_trident_MK := build/trident-module.mk

MODULES += usb
MOD_usb_ON := pc98
MOD_usb_MK := build/usb-module.mk

MODULES += awacs
MOD_awacs_ON := powermac
MOD_awacs_NEED := EXEC
MOD_awacs_SRCS := $(addprefix sys/dev/sound/awacs/,awacs_body.c awacs_codec.c awacs_hw.c)
MOD_awacs_LDFLAGS := --gc-sections -u awacs_module_ops
MOD_awacs_RESIDENT := sys/platform/powermac/snd_boot.c
