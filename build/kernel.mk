# x86 kernel products; source selection belongs to build/select.mk.

$(BUILD_ID_OBJ): $(BUILD_ID_SRC)
	$(CC) $(CFLAGS_BASE) -Iinclude -Isys/include -Isys/hal/time -Isys/hal/gfx -Isys/hal/input -Isys/platform/pc98 -Isys/hal/sound -Isys/arch/x86 -c $< -o $@

# kapi/ モジュール
KAPI_GENERATED := sys/include/kapi_call_generated.h sys/kapi/kapi_generated.c sys/kern/exec/exec_kapi_init.inc \
    sdk/include/os32/os32_kapi_generated.h sdk/include/os32/os32_kapi_slots.h \
    sdk/include/os32/os32_generations.h sdk/include/os32/os32_unit_stamp.h \
    sdk/os32_generations.py sdk/rust/os32api/src/generations.rs \
    sdk/crt/generations.inc sdk/link/generations.ld \
    sdk/link/app.ld sdk/link/app_sys.ld sdk/link/shlib.ld build/os32.ld
$(KAPI_GENERATED) &: sdk/kapi.json sdk/gen_kapi.py sdk/kapi_abi_x86.py sdk/target_profile.py
	python3 sdk/gen_kapi.py

# GCC honors SOURCE_DATE_EPOCH for __DATE__/__TIME__ in kapi_sysinfo.c.
# Without that environment variable the normal wall-clock build date remains.
.FORCE:

$(BUILD_OUT)/kernel.elf: $(BUILD_OUT)/os32.ld $(ASM_KERNEL_OBJ) $(C_KERNEL_OBJ) $(BUILD_ID_OBJ)
	$(LD) $(LDFLAGS) -o $@ $(ASM_KERNEL_OBJ) $(C_KERNEL_OBJ) $(BUILD_ID_OBJ) $(OPNA_KERNEL_LINK)

$(BUILD_OUT)/kernel.bin: $(BUILD_OUT)/kernel.elf
	$(OBJCOPY) -O binary $< $@

# VK32 now contains only the resident core; SQLite is a paired /boot module.
$(BUILD_OUT)/vmkernel.lz4: $(BUILD_OUT)/kernel.bin $(BUILD_OUT)/kernel.elf tools/mkvmkernel.py tools/gen_memmap.py sys/include/memmap.h boot/boot_defs.h
	python3 tools/mkvmkernel.py --layout-header $(LAYOUT_HEADER) \
		--elf $(BUILD_OUT)/kernel.elf --kernel $(BUILD_OUT)/kernel.bin -o $@

# === カーネル単独ターゲット ===
# ELF → bin → VK32 → 世代 → 配置の順。配備だけの再リンクでも照合表を更新する。
$(BUILD_OUT)/generations-manifest.json: $(BUILD_OUT)/vmkernel.lz4 tools/gen_generation_manifest.py sdk/kapi.json .FORCE
	python3 tools/gen_generation_manifest.py

$(BUILD_OUT)/layout-manifest.json: $(BUILD_OUT)/generations-manifest.json tools/gen_memmap.py $(LAYOUT_HEADER)
	python3 tools/gen_memmap.py --manifest --write

# カーネルを運ぶ経路は、再リンク後の世代表・配置表まで確定してから配備する。
# 生成規則と一緒に結線し、deploy.mk 単独の利用者には生成済み成果物を渡せる。
deploy deploy-u3 deploy-kernel deploy-nhd nhd-migrate-pt deploy-fd: $(BUILD_OUT)/layout-manifest.json

# 像の CRC (pair) を埋める部品の一覧。T4c-1 で SQLite、T5 で起動時の部品を足す。
KERNEL_PAIRED_MODULES := $(BUILD_OUT)/kdebug.bin $(BUILD_OUT)/sqlite.mod $(BUILD_OUT)/fep.mod $(BUILD_OUT)/cd.mod $(BUILD_OUT)/kcg.mod $(BUILD_OUT)/fm.mod $(BUILD_OUT)/pcm.mod $(BUILD_OUT)/pcm86.mod $(BUILD_OUT)/v86.mod $(BUILD_OUT)/lan.mod $(BUILD_OUT)/cirrus.mod $(BUILD_OUT)/hwdev.mod $(BUILD_OUT)/geforce.mod $(BUILD_OUT)/trident.mod $(BUILD_OUT)/usb.mod
kernel: $(BUILD_OUT)/kernel.bin $(BUILD_OUT)/vmkernel.lz4 $(BUILD_OUT)/layout-manifest.json $(KERNEL_PAIRED_MODULES)

# === カーネルクリーン ===
clean-kernel:
	rm -f $(ASM_KERNEL_OBJ) $(C_KERNEL_OBJ) $(ASM_KERNEL:.asm=.o) $(C_KERNEL:.c=.o) arch/x86/kernel/ring3_ls_shim.o $(BUILD_ID_SRC) $(BUILD_ID_OBJ) $(BUILD_OUT)/kernel.elf $(BUILD_OUT)/kernel.bin $(BUILD_OUT)/vmkernel.lz4 $(BUILD_OUT)/kernel.map

.PHONY: kernel clean-kernel

# LAN (LGY-98) 有効カーネル。emu_agent の許可リストから呼べる 1 語ターゲット。
# スタンプ (build/config.mk LGY98_STAMP) を置いてからビルドするので、以後の
# make kernel / deploy-nhd も LAN 有効のまま。kernel-nolgy98 で無効化する (stamp 無しの既定は有効)。
kernel-lgy98:
	@mkdir -p $(BUILD_OUT)
	@echo 5 > $(LGY98_STAMP)
	$(MAKE) kernel

# リンク層 L0 試験用 (DIAG 1 + LINKTEST 8 = 9、反射なし)。Host Agent
# (tools/host_agent.py) を先に起動しておくこと。
kernel-lgy98-link:
	@mkdir -p $(BUILD_OUT)
	@echo 9 > $(LGY98_STAMP)
	$(MAKE) kernel

kernel-nolgy98:
	@mkdir -p $(BUILD_OUT)
	@echo off > $(LGY98_STAMP)
	$(MAKE) kernel

.PHONY: kernel-lgy98 kernel-lgy98-link kernel-nolgy98

$(R1_OUT)/os32.ld: $(BUILD_OUT)/os32.raw.ld
	@mkdir -p $(@D)
	sed -E 's@([a-zA-Z0-9_/]+\.o)@$(R1_OBJ)/\1@g' $< > $@

$(R1_OUT)/kernel.elf: $(R1_OBJECTS) $(R1_OUT)/os32.ld
	$(LD) $(filter-out -Map=% -T $(BUILD_OUT)/os32.ld,$(LDFLAGS)) -T $(R1_OUT)/os32.ld -Map=$(R1_OUT)/kernel.map -o $@ $(R1_OBJECTS) $(OPNA_KERNEL_LINK)

$(R1_OUT)/kernel.bin: $(R1_OUT)/kernel.elf
	$(OBJCOPY) -O binary $< $@

$(R1_OUT)/vmkernel.lz4: $(R1_OUT)/kernel.bin $(R1_OUT)/kernel.elf tools/mkvmkernel.py tools/gen_memmap.py sys/include/memmap.h boot/boot_defs.h
	python3 tools/mkvmkernel.py --layout-header $(LAYOUT_HEADER) --elf $(R1_OUT)/kernel.elf --kernel $(R1_OUT)/kernel.bin -o $@

R1_PAIRED_MODULES := $(patsubst $(BUILD_OUT)/%,$(R1_OUT)/%,$(KERNEL_PAIRED_MODULES))
kernel-r1: $(R1_OUT)/vmkernel.lz4 $(R1_PAIRED_MODULES)
	python3 tools/r1_manifest.py $(R1_OUT)

-include $(R1_OBJECTS:.o=.d)
.PHONY: kernel-r1

# One generated header drives C, ld and NASM; FORCE re-runs the generator
# while write-if-changed keeps an unchanged build incremental.
$(LAYOUT_HEADER): sys/include/memmap.h tools/gen_memmap.py .FORCE
	@python3 tools/gen_memmap.py --layout-header $@

$(BUILD_OUT)/os32.raw.ld: build/os32.ld $(LAYOUT_HEADER)
	$(LAYOUT_CPP) $< -o $@

$(BUILD_OUT)/os32.ld: $(BUILD_OUT)/os32.raw.ld build/config.mk build/kernel.mk
	sed -E 's@([a-zA-Z0-9_/]+\.o)@$(KERNEL_OBJ_PREFIX)\1@g' $< > $@

$(ASM_KERNEL_OBJ) $(C_KERNEL_OBJ) $(BUILD_ID_OBJ) $(R1_OBJECTS): $(LAYOUT_HEADER) build/kernel.mk build/config.mk

# Finish every paired image before snapshotting the boot distribution.
$(BUILD_OUT)/generations-manifest.json: $(KERNEL_PAIRED_MODULES)

.PHONY: kernel-usb-stat-diag usb-stat-diag-image
kernel-usb-stat-diag:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/usb-stat-diag USB_STAT_DIAG_BUILD=1 usb-stat-diag-image
usb-stat-diag-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES)

.PHONY: kernel-gfx-measure-diag gfx-measure-diag-image
kernel-gfx-measure-diag:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/gfx-measure-diag GFX_MEASURE_DIAG_BUILD=1 gfx-measure-diag-image

gfx-measure-diag-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES)

# Raster diagnostics have their own object tree, map, image and paired modules.
# Normal make kernel/all never defines SPLASH_RASTER_DIAG.
.PHONY: kernel-splash-diag
kernel-splash-diag:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/splash-diag SPLASH_DIAG_BUILD=1 splash-diag-image

# The normal manifest generators describe build/out, not alternate images.
# Keep this diagnostic target confined to its image and matching modules.
.PHONY: splash-diag-image
splash-diag-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES)

# Observation has a separate type capacity, image, map and paired modules.
.PHONY: kernel-splash-obs splash-obs-image
kernel-splash-obs:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/splash-obs SPLASH_OBS_BUILD=1 splash-obs-image

splash-obs-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES)

# Match splash diagnostics: isolated objects/image and CRC-paired modules.
.PHONY: kernel-pcm-e4-diag pcm-e4-diag-image
kernel-pcm-e4-diag:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/pcm-e4-diag PCM_E4_DIAG_BUILD=1 pcm-e4-diag-image
pcm-e4-diag-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES)

# Isolated PC-98 kdebug capture, paired modules and foreground exporter.
.PHONY: kernel-snd-gap snd-gap-image
kernel-snd-gap:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/snd-gap SND_GAP_BUILD=1 snd-gap-image

ifeq ($(SND_GAP_BUILD),1)
snd-gap-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES) $(BUILD_OUT)/snd_gap.bin

$(BUILD_OUT)/snd_gap.elf: userland/diag/snd_gap/main.c sys/include/snd_gap_contract.h sdk/link/app.ld $(CRT0_OBJ) $(BUILD_OUT)/lib/libos32nano.a
	$(CC) $(PROGRAM_FLAGS) -c $< -o $(BUILD_OUT)/snd_gap.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(BUILD_OUT)/snd_gap.o -lc -lgcc
$(BUILD_OUT)/snd_gap.raw: $(BUILD_OUT)/snd_gap.elf
	$(OBJCOPY) -O binary $< $@
$(BUILD_OUT)/snd_gap.bin: $(BUILD_OUT)/snd_gap.raw $(BUILD_OUT)/snd_gap.elf
	python3 sdk/mkos32x.py $< $@ --elf $(BUILD_OUT)/snd_gap.elf --api 78 --cui-only
endif

# A1 remains 100Hz; all objects and paired modules live under tick-probe/.
.PHONY: kernel-tick-probe tick-probe-image
kernel-tick-probe:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/tick-probe TICK_PROBE_BUILD=1 tick-probe-image
tick-probe-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES) $(BUILD_OUT)/tickprobe.bin $(BUILD_OUT)/snd2_test_diag.bin

ifeq ($(TICK_PROBE_BUILD),1)
$(BUILD_OUT)/snd2_test_diag.elf: userland/diag/snd2_test.c sys/include/snd_writer_probe.h sys/hal/sound/snd2_refill_diag.h sdk/link/app.ld $(CRT0_OBJ) $(BUILD_OUT)/lib/libos32nano.a
	$(CC) $(PROGRAM_FLAGS) -DSND2_WRITER_DIAG -c $< -o $(BUILD_OUT)/snd2_test_diag.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(BUILD_OUT)/snd2_test_diag.o -lc -lgcc
$(BUILD_OUT)/snd2_test_diag.raw: $(BUILD_OUT)/snd2_test_diag.elf
	$(OBJCOPY) -O binary $< $@
$(BUILD_OUT)/snd2_test_diag.bin: $(BUILD_OUT)/snd2_test_diag.raw $(BUILD_OUT)/snd2_test_diag.elf
	python3 sdk/mkos32x.py $< $@ --elf $(BUILD_OUT)/snd2_test_diag.elf --api 91
endif

$(BUILD_OUT)/snd2_test.bin: userland/diag/snd2_test.bin build/kernel.mk
	@mkdir -p $(dir $@)
	cp $< $@

$(BUILD_OUT)/tickprobe.elf: userland/diag/tickprobe.c sys/kern/time/tick_probe.h sdk/link/app.ld $(CRT0_OBJ) $(BUILD_OUT)/lib/libos32nano.a
	$(CC) $(PROGRAM_FLAGS) -c $< -o $(BUILD_OUT)/tickprobe.o
	$(LD) $(PROGRAM_LDFLAGS) -o $@ $(CRT0_OBJ) $(BUILD_OUT)/tickprobe.o -lc -lgcc
$(BUILD_OUT)/tickprobe.raw: $(BUILD_OUT)/tickprobe.elf
	$(OBJCOPY) -O binary $< $@
$(BUILD_OUT)/tickprobe.bin: $(BUILD_OUT)/tickprobe.raw $(BUILD_OUT)/tickprobe.elf
	python3 sdk/mkos32x.py $< $@ --elf $(BUILD_OUT)/tickprobe.elf --api 78 --cui-only

$(C_KERNEL_OBJ) $(filter %.o,$(R1_OBJECTS)): sys/include/kapi_call_generated.h

# Acceptance path (b): hardware FPU, all user x87/WAIT routed through #NM.
# Keep objects, maps, compressed image and CRC-paired modules together.
.PHONY: kernel-testnofpu testnofpu-image
kernel-testnofpu:
	$(MAKE) BUILD_OUT=$(BUILD_OUT)/testnofpu SQLITE_PROTO_OUT=$(BUILD_OUT)/testnofpu/sqlite-proto TEST_NOFPU_BUILD=1 testnofpu-image
testnofpu-image: $(BUILD_OUT)/vmkernel.lz4 $(KERNEL_PAIRED_MODULES)
