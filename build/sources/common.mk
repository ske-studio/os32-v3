SOFT_OPNA_SOURCES = sys/dev/sound/soft_opna/soft_opna_chip.c sys/dev/sound/soft_opna/soft_opna_run.c sys/dev/sound/soft_opna/soft_opna.c sys/dev/sound/soft_opna/opna_module.c
SND2_SOURCES = $(addprefix sys/hal/sound/snd2_,caps.c chip.c dsp.c pos.c reg.c seg.c stg.c stream.c v1.c) \
    sys/kapi/kapi_snd2.c sys/kapi/kapi_snd2_chip.c

# 共通の場所の持ち物を像の機能ごとの組で宣言する (docs/design/build/select.md §3-2)。
# 核: 両方の arch の全部の像に入る。
C_COMMON_CORE = sys/kern/machcfg.c sys/kern/init/kernel_start.c sys/kern/init/boot_mark.c sys/kern/boot_token.c sys/kern/mm/paging.c sys/kern/mm/physmem.c sys/kern/mm/pgalloc.c sys/kern/mm/memory_boot.c sys/kern/mm/shm.c sys/kern/mm/kmalloc.c sys/kern/sys.c sys/kern/idle_work.c sys/kern/io_work.c sys/kern/io_policy.c sys/kern/irq/tick_budget.c sys/kern/irq/tick.c sys/hal/time/tick.c sys/fs/fd_redirect.c sys/kern/kprintf.c lib/divdi3.c $(KSTRING_C_SRC) sys/net/nic.c
C_COMMON_CORE += sys/kern/mm/dma_pool.c sys/kern/mm/dma_pool_math.c lib/dma_contract.c
C_COMMON_CORE += sys/kern/irq/irq.c sys/kern/irq/irq_math.c
C_COMMON_LINK = sys/kern/dev/device_host.c sys/net/link.c sys/net/link_notify.c sys/net/host_mailbox.c sys/net/nic_rx.c sys/net/rx_work.c
C_COMMON_EXEC = sys/kern/dev/ram_ro.c sys/kern/init/boot_root.c sys/fs/ramfs/ramfs.c sys/kern/machcfg_root.c sys/kern/init/sysconfig.c lib/bootjson.c lib/corejson/core_json.c sys/kern/ver_collect.c sys/kern/ver_format.c sys/kern/dev/device_fs.c sys/kern/time/ktime.c sys/kern/time/time_math.c sys/kern/time/wall_time.c sys/kern/time/time_sync.c sys/kern/init/bootinfo.c sys/kern/console/font_guard.c sys/kern/time/cpu_calibrate_math.c sys/kern/mm/paging_app.c sys/kern/mm/shlib.c sys/hal/input/in2_dev.c sys/hal/input/in2_state.c sys/hal/input/mouse_ext.c sys/hal/input/pointer_state.c sys/hal/input/mouse_pointer.c sys/hal/input/kbd_merge.c sys/hal/input/input_work.c sys/input/input_policy.c sys/input/input_delivery.c sys/input/input_context.c sys/input/input_interrupt.c sys/input/input_ime_gate.c sys/hal/input/legacy_keymap.c sys/hal/input/keymap_registry.c sys/hal/input/keymap_eval.c sys/hal/input/keymap_state.c sys/hal/input/in2_ring.c sys/hal/input/in2_export.c sys/hal/input/in2_excl.c sys/hal/input/in2_reclaim.c sys/hal/input/in2_time.c sys/kapi/kapi_in2.c sys/kapi/input_policy_provider.c $(SND2_SOURCES) sys/kern/av_focus.c sys/kern/input_legacy.c sys/kern/input_wait.c sys/kern/input_bridge.c sys/hal/time/clock_service.c sys/kern/console/console.c sys/kern/console/console_dual.c sys/kern/console/con_sink.c sys/kern/init/bootlog.c sys/kern/init/bootlog_save.c sys/kern/kbd_inject.c sys/kern/io_kapi.c sys/kern/console/font_source.c sys/kern/console/font_source_kcg.c lib/lz4.c sys/kern/console/unicode_file.c sys/hal/gfx/gfx_core.c sys/hal/gfx/gfx_module.c sys/hal/gfx/provider.c sys/hal/gfx/pc98_display.c sys/hal/gfx/gfx_dirty.c sys/hal/gfx/gfx_hw_submit.c sys/hal/gfx/gfx_hw_mono_cpu.c sys/hal/gfx/gfx_present.c sys/hal/gfx/gfx_policy.c sys/hal/gfx/gfx_scroll.c sys/hal/gfx/palette.c sys/fs/vfs.c sys/fs/vfs_fd.c sys/fs/pipe_buffer.c sys/kern/exec/exec.c sys/kern/exec/shell_service.c sys/kern/exec/appmem.c sys/kern/exec/appmem_map.c sys/kern/exec/appmem_unmap.c sys/kern/exec/ring3_ls.c sys/kern/exec/redir_access.c sys/kern/exec/dma_pages.c sys/kern/exec/access_walk.c sys/kern/exec/surface_query.c sys/kern/exec/system_surface.c sys/kern/exec/lease.c sys/kern/exec/exec_heap.c sys/kern/exec/appslot.c sys/kern/exec/launch.c sys/kern/exec/ring3_str.c sys/kern/exec/os32x_hdr.c sys/kapi/kapi_print.c sys/kapi/kapi_strings.c sys/kapi/syscall_layout.c sys/kapi/kapi_sysinfo.c sys/kapi/kapi_port.c sys/kapi/kapi_host.c sys/kapi/kapi_host_notice.c lib/path.c lib/utf8.c sys/kern/kprintf_attr.c sys/kern/console/console_attr.c lib/os_time.c sys/kern/kstring.c $(filter-out sys/hal/gfx/v2/a0_weak.c sys/hal/gfx/sync/a0_weak.c,$(wildcard sys/hal/gfx/v2/*.c) $(wildcard sys/hal/gfx/sync/*.c)) sys/hal/block/dev.c sys/kern/dev/dev.c sys/hal/input/legacy_ring.c sys/hal/input/legacy_mode.c sys/kern/port_service.c sys/kern/serial_diag.c lib/crc32.c sys/hal/gfx/gfx_emergency.c sys/kern/exec/shell_extent.c
C_COMMON_USERSHELL = sys/fs/serialfs/sfs_lan_config.c sys/fs/serialfs/sfs_proto.c sys/fs/serialfs/sfs_client.c sys/fs/serialfs/serialfs.c sys/fs/serialfs/serialfs_session.c sys/fs/serialfs/serialfs_persistent.c
C_COMMON_USERSHELL += $(if $(filter 1,$(FEATURE_LINK)),sys/fs/serialfs/sfs_bulk.c sys/fs/serialfs/sfs_link_io.c sys/dev/block/netcd.c)
C_COMMON_USERSHELL += sys/input/keymaps/hid_jp.c sys/dev/usb/usb_parts.c sys/dev/usb/usb_load.c sys/dev/usb/usb_shell.c sys/dev/usb/ohci_takeover.c sys/dev/usb/ehci_quiesce.c sys/dev/usb/ehci_handoff.c sys/hal/input/usb_input.c
# 共通の場所にあるが PowerPC の像にまだ入っていない物。include を直した順に本来の組へ移し、空になったら消す。
# PC-98 keeps the EXEC monitor immediately after the V86 adapter.
C_COMMON_EXEC_MONITOR = sys/hal/gfx/monitor.c
C_COMMON_EXEC += $(if $(filter 0,$(FEATURE_PC98_PENDING)),$(C_COMMON_EXEC_MONITOR))
C_COMMON_PC98_PENDING = sys/kern/v86/a0_weak.c $(if $(filter 1,$(FEATURE_PC98_PENDING)),$(C_COMMON_EXEC_MONITOR)) sys/fs/fat/fatfs/ff.c sys/fs/fat/fatfs_vfs.c sys/fs/serialfs/sfs_session_fg.c sys/kapi/kapi_generated.c sys/kapi/kapi_sys.c lib/kutf16.c lib/kmath.c
C_COMMON_EXEC += sys/dev/pci/pci.c sys/dev/pci/pci_barsize.c sys/dev/pci/pci_decode.c sys/dev/pci/pci_bind.c sys/dev/pci/pci_bind_match.c sys/dev/pci/device_pci.c
C_EXT2_FORMATTER := sys/fs/ext2/ext2_fmt.c sys/fs/ext2/ext2_layout.c sys/fs/ext2/ext2_time.c
C_COMMON_EXEC += sys/hal/input/pad2_core.c sys/kern/kselftest_report.c
C_COMMON_EXEC += sys/kern/init/shell_loop.c sys/kern/init/boot_usr.c sys/kern/init/boot_fsck.c sys/kern/init/gui_fallback.c sys/kern/gui.c sys/kern/module/module_image.c sys/kern/module/module_runtime.c sys/kern/module/module_part.c
C_COMMON_EXEC += sys/kern/module/kdebug_call.c sys/fs/isofs/iso9660.c sys/fs/isofs/iso9660_media.c sys/kern/gfx/osri/gfx_osri.c sys/kern/gfx/osri/gfx_osri_view.c sys/kapi/kapi_osri.c $(if $(filter 1,$(FEATURE_LINK)),sys/net/nic_module.c)
C_COMMON_IDE = sys/dev/block/ext2_medium_ide.c sys/dev/ata/atapi_module.c sys/fs/ext2/ext2_raw.c sys/fs/ext2/ext2_super.c sys/fs/ext2/ext2_inode.c sys/fs/ext2/ext2_dir.c sys/fs/ext2/ext2_file.c sys/fs/ext2/ext2_vfs.c $(C_EXT2_FORMATTER) sys/dev/ata/ide_device.c sys/dev/ide/device_ide.c sys/dev/ata/ide.c sys/dev/ata/ide_addr.c
C_COMMON_LOOP = sys/dev/loop/device_loop.c sys/dev/block/loop_dev.c
ifeq ($(FEATURE_LOOP),1)
C_COMMON_LOOP += sys/fs/fat/fatx_module.c sys/dev/block/ext2_medium_loop.c sys/dev/block/ext2_medium_usb.c
endif
C_COMMON = $(C_COMMON_CORE) $(foreach f,$(IMAGE_FEATURES),$(if $(filter 1,$(FEATURE_$(f))),$(C_COMMON_$(f))))
INCLUDE_COMMON += sys/hal/input sys/kern sys/hal/gfx sys/hal/sound sys/hal/time sys/include sys/kern/init sys/kern/console sys/kern/irq sys/kern/module sys/kern/time sys/kern/mm sys/dev/ide sys/dev/kcg sys/dev/loop sys/dev/pci sys/hal/block sys/kern/dev sys/dev/block sys/fs/ext2 sys/fs/fat sys/fs/isofs sys/fs/serialfs sys/kern/ime

# リンクと -I の順は宣言の順。入口はリンカスクリプトが先頭に置く。
C_SELECTED = $(C_COMMON) $(C_COMMON_EXEC_HOOKS) $(C_ARCH) $(C_PLATFORM) $(C_FEATURES)
C_KERNEL = $(C_SELECTED) $(C_DIAGNOSTICS)
ASM_KERNEL = $(ASM_ARCH) $(ASM_FEATURES)
KERNEL_SRC_DIRS = $(filter-out $(if $(filter pc98,$(INC_MACHINE)),,sys/platform/pc98 sys/platform/pc98/%),$(INCLUDE_COMMON) $(INCLUDE_ARCH) $(INCLUDE_PLATFORM) $(INCLUDE_FEATURES))
