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
MOD_sqlite_ON := pc98 powermac
MOD_sqlite_NEED := SQLITE
ifeq ($(FEATURE_SQLITE),1)
include build/sqlite-gen.mk
endif
MOD_sqlite_GEN_EXTRA := os32_sqlite_vfs.c
MOD_sqlite_SRCS := lib/sqlite3/sqlite3.c $(MOD_OUT)/sqlite/os32_sqlite_vfs.c lib/sqlite3/os32_sqlite_module.c \
    sys/kern/kstring.c sys/kern/kstring_c.c lib/kmath.c lib/divdi3.c lib/softfloat_abi.c $(SQLITE_FP_SRCS)
MOD_sqlite_CFLAGS := $(SQLITE_FP_CFLAGS) -Ilib/sqlite3 -Ilib/softfloat -Ifs -Isys/fs -ffunction-sections -fdata-sections
MOD_sqlite_LDFLAGS := --gc-sections -u sqlite_module_ops
MOD_sqlite_OWNER := 共通実装|-
MOD_sqlite_RESIDENT := sys/kern/fep_boot.c sys/kern/sqlite_engine.c sys/kern/sqlite_outer.c
$(MOD_OUT)/sqlite/sqlite3.o $(MOD_OUT)/sqlite/os32_sqlite_vfs.o: private MOD_sqlite_CFLAGS += $(C_STD_SQLITE) -DNDEBUG -Wno-long-long -include lib/sqlite3/os32_sqlite_config.h
$(MOD_OUT)/sqlite/sqlite3.o: private MOD_sqlite_CFLAGS += -w

MODULES += fep
MOD_fep_ON := pc98 powermac
MOD_fep_NEED := FEP
MOD_fep_SRCS := $(addprefix sys/kern/ime/,fep_body.c ime.c ime_dict.c ime_conn.c ime_user_store.c \
    ime_dict_info.c ime_suspend.c ime_kkc.c ime_romkana.c ime_display.c)
MOD_fep_PRE_OBJS := $(FEP_ARCH_OBJS)
MOD_fep_CFLAGS := -DOS32_FEP_MODULE -Ilib/sqlite3
MOD_fep_GEN_EXTRA := fep_resident.h fep_providers.h
MOD_fep_EXPORT_OWNER := 共通実装|-
MOD_fep_LDFLAGS := --gc-sections --defsym memcpy=kmemcpy --defsym memset=kmemset -u fep_module_ops
MOD_fep_LIBS = $(KKC_KEEP) $(KKC_ARCHIVE)
MOD_fep_RESIDENT := sys/kern/ime/fep_module.c $(FEP_RESIDENT_PLATFORM)

MODULES += fatx
MOD_fatx_ON := pc98 powermac
MOD_fatx_NEED := LOOP
MOD_fatx_OWNER := 共通実装|-
MOD_fatx_SRCS := sys/fs/fat/fatfs/ff.c sys/fs/fat/fatfs/ffunicode.c sys/fs/fat/fatx_vfs.c sys/fs/fat/fatx_diskio.c
MOD_fatx_CFLAGS := -DOS32_FATX -DOS32_FATX_EXFAT=$(FEATURE_EXFAT) -Isys/fs/fat/fatfs
MOD_fatx_RESIDENT := sys/fs/fat/fatx_module.c
ifeq ($(FEATURE_EXFAT),1)
MOD_fatx_SRCS += lib/divdi3.c
endif

MODULES += atapi
MOD_atapi_ON := pc98 powermac
MOD_atapi_NEED := IDE
MOD_atapi_SRCS := sys/dev/ata/atapi_body.c sys/dev/ata/atapi.c
MOD_atapi_RESIDENT := sys/dev/ata/atapi_module.c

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
MOD_opna_ON := pc98 powermac
MOD_opna_NEED := $(if $(filter powermac,$(PLATFORM)),USERSHELL,PC98_DEVICES)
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
MOD_e82557_CFLAGS := -DOS32_LAN_MODULE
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
MOD_geforce_ON := pc98 powermac
MOD_geforce_SHIP := pc98
MOD_geforce_NEED := $(if $(filter powermac,$(PLATFORM)),EXEC,GEFORCE)
MOD_geforce_SRCS := $(addprefix sys/dev/video/geforce/,geforce_body.c backend_geforce.c gf_present.c \
    gf_hook.c gf_direct.c gf_present_m2mf.c gf_draw_transfer.c gf_draw_bind.c layer_cursor.c \
    gf_v2_alloc.c gf_v2_display.c gf_v2_enum.c gf_v2_fence.c gf_v2_gart.c gf_v2_life.c gf_v2_ops.c \
    gf3d_objects.c gf3d_list.c gf3d_target.c gf3d_draw.c gf3d_state.c \
    gf3d_texture.c gf3d_fragment.c gf3d_program.c gf3d_layout.c gf3d_copy.c \
    gf3d_query.c gf3d_quad.c gf_mpeg.c gf_vdec.c gf_vdec_fp.c gf_prop.c \
    gf_v2_preflight.c gf_v2_tables.c)
# Keep the service subdirectories (both fifo.c and display/fifo.c are linked).
MOD_geforce_TREE_SRCS := sys/dev/pci/pci_locate.c sys/platform/pc98/geforce/resources.c \
    $(addprefix sys/dev/video/geforce/,edid.c tv_data.c diag/recover_gf_locate.c accel_copy.c accel_fill.c accel_ifc.c accel_m2mf.c \
    accel_mono.c accel_objects.c accel_rop.c accel_rop3.c accel_scale.c accel_surface.c \
    accel_transfer.c bus.c clock.c command_test.c devinit.c engine_stop.c feature5_links.c \
    feature5_rom.c feature5_service.c foundation.c foundation_test.c instmem.c instmem_map.c irq.c \
    master.c mc.c native.c perf.c pll.c ramclock.c runner.c save.c service.c state.c therm.c tile.c \
    volt.c vram_view.c fifo.c push.c dmaobj.c ramht.c grctx.c gr.c fence.c fault.c \
    command_platform.c command.c display/baseline.c display/blank.c display/calc.c \
    display/cursor.c display/dac_format.c display/dcb.c display/ddc.c display/dpms.c \
    display/extended.c display/fifo.c display/flip.c display/format.c display/gamma.c \
    display/heads.c display/links.c display/modes.c display/modeset.c \
    display/output.c display/palette.c display/pitch.c display/pll_program.c display/quiesce.c \
    display/recover.c display/save.c display/scan.c display/service.c display/start.c \
    display/timing.c display/tmds.c display/transaction.c display/tv.c op/op/compute_mem.c \
    op/op/condition.c op/op/copy.c op/op/copy_nv_reg.c op/op/cr.c op/op/cr_index_address_latched.c \
    op/op/done.c op/op/end_repeat.c op/op/index_io.c op/op/io_flag_condition.c \
    op/op/io_restrict_pll2.c op/op/io_restrict_prog.c op/op/macro.c op/op/not.c op/op/nv_reg.c \
    op/op/pll2.c op/op/repeat.c op/op/reset.c op/op/resume.c op/op/sub.c op/op/sub_direct.c \
    op/op/time.c op/op/tmds_reg.c op/op/zm_cr.c op/op/zm_cr_group.c op/op/zm_index_io.c \
    op/op/zm_reg.c op/op/zm_reg_sequence.c op/op/zm_tmds_group.c display/hw_state.c \
    display/hw_state_crtc.c display/hw_fonts.c display/hw_load.c display/hw_pll.c \
    display/enc_state.c gf_load_state.c diag/gfinit_decode.c diag/gfinit_pll.c \
    diag/gfinit_resources.c)
MOD_geforce_CFLAGS := -DOS32_GEFORCE_MODULE
ifeq ($(PLATFORM),powermac)
MOD_geforce_TREE_SRCS := $(filter-out sys/platform/pc98/%,$(MOD_geforce_TREE_SRCS))
MOD_geforce_LDFLAGS := --defsym memcpy=kmemcpy --defsym memset=kmemset
endif
$(addprefix $(MOD_OUT)/geforce/,$(MOD_geforce_TREE_SRCS:.c=.o)): private MOD_geforce_CFLAGS := -DGF_PRODUCTION_MODULE -DGF_PRODUCTION -DGF_PRODUCTION_DECODE
MOD_geforce_RESIDENT := sys/dev/video/geforce/geforce_module.c

MODULES += trident
MOD_trident_ON := pc98
MOD_trident_NEED := TRIDENT
MOD_trident_SRCS := $(addprefix sys/dev/video/trident/,trident_body.c trident_draw.c backend_trident.c \
    probe.c regs.c default_dac.c state_save.c state_restore.c pc98_init.c vram.c mode_640.c) \
    sys/platform/pc98/video/route_ra266.c sys/platform/pc98/ra266_bwce.c \
    $(addprefix sys/dev/video/trident/,present.c palette.c screen.c video.c accel.c cursor.c \
    layer_cursor.c layer_video.c ddc1.c dpms.c lifecycle.c)
MOD_trident_RESIDENT := sys/dev/video/trident/trident_module.c

MODULES += usb
MOD_usb_ON := pc98 powermac
MOD_usb_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_usb_LDFLAGS := $(if $(filter powermac,$(PLATFORM)),--defsym memcpy=kmemcpy)
MOD_usb_OWNER := デバイス固有実装|usb
MOD_usb_SRCS := $(addprefix sys/dev/usb/,usb_core_body.c usb_cfgparse.c usb_class.c usb_detach.c usb_enum.c \
    usb_explore.c usb_hc_dead.c usb_hub.c usb_req.c usb_service.c usb_xfer.c hid_report.c)
MOD_usb_RESIDENT := sys/dev/usb/usb_load.c

MODULES += awacs
MOD_awacs_ON := powermac
MOD_awacs_NEED := EXEC
MOD_awacs_SRCS := $(addprefix sys/dev/sound/awacs/,awacs_body.c awacs_codec.c awacs_hw.c)
MOD_awacs_LDFLAGS := --gc-sections -u awacs_module_ops
MOD_awacs_RESIDENT := sys/platform/powermac/snd_boot.c
MODULES += es1370
MOD_es1370_ON := pc98 powermac
MOD_es1370_SHIP := powermac
MOD_es1370_CFLAGS := -DPM_PCI_IO
MOD_es1370_NEED := EXEC
MOD_es1370_SRCS := $(addprefix sys/dev/sound/es1370/,es1370_body.c es1370_hw.c)
MOD_es1370_LDFLAGS := --gc-sections -u es1370_module_ops
MOD_es1370_RESIDENT := sys/platform/powermac/es1370_boot.c
MODULES += rage128
MOD_rage128_ON := pc98 powermac
MOD_rage128_SHIP := powermac
MOD_rage128_NEED := EXEC
MOD_rage128_SRCS := $(addprefix sys/dev/video/rage128/,rage128_body.c r128_clock.c r128_mode.c r128_snapshot.c r128_v1.c r128_v2.c r128_draw.c r128_dac.c \
    r128_ddc.c r128_cursor.c r128_pkt.c r128_send_mmio.c \
    r128_2d.c r128_send_cce.c r128_send_ring.c r128_irq.c \
    r128_overlay.c r128_scale.c r128_3d.c r128_3d_draw.c \
    r128_3d_tex.c r128_3d_state.c)
MOD_rage128_LDFLAGS := --gc-sections -u rage128_module_ops
MOD_rage128_RESIDENT := sys/dev/video/rage128/rage128_module.c sys/platform/powermac/rage128_boot.c

MODULES += gem
MOD_gem_ON := powermac
MOD_gem_NEED := GEM_MODULE
MOD_gem_SRCS := $(C_GEM) sys/dev/net/gem/nic_gem.c
MOD_gem_CFLAGS := -DOS32_GEM_MODULE
MOD_gem_LDFLAGS := --gc-sections -u gem_module_ops --defsym memcpy=kmemcpy --defsym memset=kmemset
MOD_gem_RESIDENT := sys/platform/powermac/gem_boot.c

MODULES += ohci
MOD_ohci_ON := pc98 powermac
MOD_ohci_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_ohci_OWNER := デバイス固有実装|usb
MOD_ohci_SRCS := $(addprefix sys/dev/usb/,ohci_body.c ohci_dmamem.c ohci_done.c ohci_init.c ohci_roothub.c ohci_sched.c ohci_unlink.c)
MOD_ohci_RESIDENT := sys/dev/usb/usb_load.c

MODULES += ehci
MOD_ehci_ON := pc98 powermac
MOD_ehci_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_ehci_OWNER := デバイス固有実装|usb
MOD_ehci_SRCS := $(addprefix sys/dev/usb/,ehci_body.c ehci_dmamem.c ehci_done.c ehci_init.c ehci_roothub.c ehci_sched.c ehci_unlink.c)
MOD_ehci_RESIDENT := sys/dev/usb/usb_load.c

MODULES += xgip
MOD_xgip_ON := pc98 powermac
MOD_xgip_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_xgip_LDFLAGS := $(if $(filter powermac,$(PLATFORM)),--defsym memset=kmemset)
MOD_xgip_OWNER := デバイス固有実装|usb
MOD_xgip_SRCS := $(addprefix sys/dev/usb/,xgip_body.c xgip_pad.c)
MOD_xgip_RESIDENT := sys/dev/usb/usb_load.c

MODULES += hidpad
MOD_hidpad_ON := pc98 powermac
MOD_hidpad_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_hidpad_LDFLAGS := $(if $(filter powermac,$(PLATFORM)),--defsym memset=kmemset)
MOD_hidpad_OWNER := デバイス固有実装|usb
MOD_hidpad_SRCS := $(addprefix sys/dev/usb/,hidpad_body.c hid_pad.c pad2_map.c pad2_table.S)
MOD_hidpad_RESIDENT := sys/dev/usb/usb_load.c

MODULES += usbmouse
MOD_usbmouse_ON := pc98 powermac
MOD_usbmouse_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_usbmouse_OWNER := デバイス固有実装|usb
MOD_usbmouse_SRCS := $(addprefix sys/dev/usb/,usbmouse_body.c hid_mouse.c)
MOD_usbmouse_RESIDENT := sys/dev/usb/usb_load.c

MODULES += usbkbd
MOD_usbkbd_ON := pc98 powermac
MOD_usbkbd_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_usbkbd_OWNER := デバイス固有実装|usb
MOD_usbkbd_SRCS := $(addprefix sys/dev/usb/,usbkbd_body.c hid_kbd.c hid_kbd_map.c)
MOD_usbkbd_RESIDENT := sys/dev/usb/usb_load.c
MODULES += usbstor
MOD_usbstor_ON := pc98 powermac
MOD_usbstor_NEED := $(if $(filter powermac,$(PLATFORM)),USB EXEC)
MOD_usbstor_OWNER := デバイス固有実装|usb
MOD_usbstor_SRCS := $(addprefix sys/dev/usb/,usbstor_body.c usb_blkdev.c umass_bbb.c scsi_cmd.c)
MOD_usbstor_RESIDENT := sys/dev/usb/usb_load.c
