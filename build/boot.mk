# ============================================================================
#  boot.mk — ブートローダーのビルドルール
# ============================================================================

# === スタンドアロン ASM (flat binary) ===
BOOT_OUT = $(if $(filter-out build/out,$(BUILD_OUT)),$(BUILD_OUT)/boot,boot)

ASM_STANDALONE = boot/boot_fat.asm boot/loader_fat_new.asm boot/boot_hdd.asm boot/loader_hdd.asm
BIN_STANDALONE = $(patsubst boot/%.asm,$(BOOT_OUT)/%.bin,$(ASM_STANDALONE))

# ブート情報域 (0x7E00) の NASM 側。2 本のローダが %include するので、
# 変えたら両方を組み直す (票 TASK_HDD_INSTALL 段 0)。
BOOTINFO_INC = boot/bootinfo.inc boot/bootinfo_rm.inc
$(BOOT_OUT)/loader_fat_new.bin $(BOOT_OUT)/loader_fat144.bin $(BOOT_OUT)/loader_hdd.o: $(BOOTINFO_INC)

# C の正典の値を写した NASM の .inc (FD ローダと共有する BIOS の補助を含む)。変えたら読む側を組み直す。
BOOT_NAMED_COMMON_INC = boot/memmap_defs.inc boot/pc98_defs.inc boot/realmode_defs.inc
$(BOOT_OUT)/boot_fat.bin $(BOOT_OUT)/boot_fat144.bin: $(BOOT_NAMED_COMMON_INC) boot/fat12_defs.inc
$(BOOT_OUT)/boot_hdd.bin: $(BOOT_NAMED_COMMON_INC) boot/bootinfo.inc
$(BOOT_OUT)/loader_hdd.o: $(BOOT_NAMED_COMMON_INC) boot/gdt_defs.inc boot/hex_defs.inc boot/boot_probe.inc
$(BOOT_OUT)/loader_fat_new.bin $(BOOT_OUT)/loader_fat144.bin: $(BOOT_NAMED_COMMON_INC) boot/fat12_defs.inc boot/gdt_defs.inc boot/hex_defs.inc boot/boot_probe.inc boot/vk32_defs.inc boot/lz4_defs.inc boot/crc32_defs.inc

# === 新HDDローダー (ASM + C リンク) ===
CFLAGS_BOOT = $(C_STD) $(C_DIALECT_ERRORS) -m32 -march=i386 -ffreestanding -fno-pie \
              -fno-stack-protector -nostdlib -mno-red-zone -Os -Wall -fcommon \
              -Iboot -I$(BUILD_OUT) -include $(LAYOUT_HEADER)

BOOT_C_SRC = boot/boot_main.c boot/ext2_mini.c boot/lz4_mini.c boot/vk32_boot.c
# 区画表の共有部 (sys/fs/pc98pt.c) を**写さずに**ローダにも組む
# (票 TASK_HDD_INSTALL 段 1-4)。カーネル・シェル・nhd_deploy.py と同じ配置で読む。
BOOT_PT_OBJ = $(BOOT_OUT)/pc98pt_boot.o
BOOT_C_OBJ = $(patsubst boot/%.c,$(BOOT_OUT)/%.o,$(BOOT_C_SRC)) $(BOOT_PT_OBJ)
BOOT_ASM_OBJ = $(BOOT_OUT)/loader_hdd.o
BOOT_ALL_OBJ = $(BOOT_ASM_OBJ) $(BOOT_C_OBJ)

$(BOOT_OUT)/loader_hdd.o: boot/loader_hdd.asm
	@mkdir -p $(@D)
	$(AS) -f elf32 -o $@ $<

$(BOOT_OUT)/boot_main.o: boot/boot_main.c boot/boot_defs.h sys/platform/pc98/pc98.h sys/fs/pc98pt.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_BOOT) -Ifs -Isys/fs -c -o $@ $<

$(BOOT_PT_OBJ): sys/fs/pc98pt.c sys/fs/pc98pt.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_BOOT) -Ifs -Isys/fs -c -o $@ $<

$(BOOT_OUT)/ext2_mini.o: boot/ext2_mini.c boot/boot_defs.h sys/include/memmap.h sys/platform/pc98/pc98.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_BOOT) -c -o $@ $<

$(BOOT_OUT)/lz4_mini.o: boot/lz4_mini.c boot/boot_defs.h lib/lz4_decode_core.inc
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_BOOT) -c -o $@ $<

# VK32 v2 の検査と展開 (票 TASK_SERIAL_HOSTFS A-4)。CRC32 の核は
# lib/crc32_core.inc (カーネル・hsync と同じ) を #include する。
$(BOOT_OUT)/vk32_boot.o: boot/vk32_boot.c boot/boot_defs.h lib/crc32_core.inc lib/le_internal.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_BOOT) -c -o $@ $<

# The FD includes the HDD loader itself. An absolute linker symbol changes
# only its immediate operands, so measure a first link of exactly the same size.
$(BUILD_OUT)/loader_hdd_measure.bin: $(BOOT_ALL_OBJ) boot/loader.ld build/boot.mk
	$(LD) -m elf_i386 --defsym=hdd_image_limit=0 -T boot/loader.ld -o $(@:.bin=.elf) $(BOOT_ALL_OBJ)
	$(OBJCOPY) -O binary $(@:.bin=.elf) $@

HDD_BUDGET = python3 -B tools/hdd_image_budget.py
.SECONDEXPANSION:
$(BOOT_OUT)/loader_hdd.elf: $(BOOT_ALL_OBJ) boot/loader.ld build/boot.mk $(BUILD_OUT)/vmkernel.lz4 \
    $$(shell $$(HDD_BUDGET) --inputs $$(BUILD_OUT) $$(BOOT_OUT)) \
    build/packages.yaml build/core.yaml userland/deploy.yaml tools/mkpkg.py tools/mkfat12.py tools/hdd_image_budget.py
	@budget=$$($(HDD_BUDGET) --budget $(BUILD_OUT) $(BOOT_OUT)) && \
	$(LD) -m elf_i386 --defsym=hdd_image_limit=$$budget -T boot/loader.ld -Map=$(@:.elf=.map) -o $@ $(BOOT_ALL_OBJ)

$(BOOT_OUT)/loader_hdd.bin: $(BOOT_OUT)/loader_hdd.elf
	$(OBJCOPY) -O binary $< $@.tmp
	@test "$$(wc -c < $@.tmp)" = "$$(wc -c < $(BUILD_OUT)/loader_hdd_measure.bin)"
	@SIZE=$$(wc -c < $@.tmp); \
	if [ $$SIZE -gt 8192 ]; then \
		echo "ERROR: loader_hdd.bin is $$SIZE bytes (max 8192)"; \
		exit 1; \
	else \
		echo "loader_hdd.bin: $$SIZE / 8192 bytes"; \
	fi
	@mv $@.tmp $@

# === 1.44MB (2HD 512B/sector) 版 ===
# 同じソースを `-DFD144` で組み直す。**別ファイルに写さない** — 写すと
# ジオメトリ定数が片方だけ直されて静かにずれる。
# 値の正典は tools/mkfat12.py の GEOMETRIES。
# boot_fat144.bin は 512B ちょうど (nasm の times が溢れを止める)。
BIN_FD144 = $(BOOT_OUT)/boot_fat144.bin $(BOOT_OUT)/loader_fat144.bin

$(BOOT_OUT)/boot_fat144.bin: boot/boot_fat.asm
	@mkdir -p $(@D)
	$(AS) -f bin -DFD144 $< -o $@

$(BOOT_OUT)/loader_fat144.bin: boot/loader_fat_new.asm $(LAYOUT_HEADER)
	$(LAYOUT_CPP) -traditional-cpp $< -o $(BUILD_OUT)/loader_fat144.asm
	@mkdir -p $(@D)
	$(AS) -f bin -DFD144 $(BUILD_OUT)/loader_fat144.asm -o $@

# === 統合ターゲット ===
boot: $(BIN_STANDALONE) $(BIN_FD144) $(BOOT_OUT)/loader_hdd.bin

# === クリーン ===
clean-boot:
	rm -f $(BUILD_OUT)/loader_hdd_measure.bin $(BUILD_OUT)/loader_hdd_measure.elf $(BIN_STANDALONE) $(BIN_FD144) $(BOOT_ALL_OBJ) $(BOOT_OUT)/loader_hdd.elf $(BOOT_OUT)/loader_hdd.bin
	# 削除済みの旧 FAT ローダの成果物も掃除する。
	rm -f $(BOOT_OUT)/loader_fat.bin

# === デバッグ版HDDローダー (ext2読み出しステップ確認用) ===
BOOT_DBG_C_SRC = boot/boot_debug.c
BOOT_DBG_C_OBJ = $(patsubst boot/%.c,$(BOOT_OUT)/%.o,$(BOOT_DBG_C_SRC))
BOOT_DBG_ALL_OBJ = $(BOOT_ASM_OBJ) $(BOOT_DBG_C_OBJ) $(BOOT_PT_OBJ)

$(BOOT_OUT)/boot_debug.o: boot/boot_debug.c boot/boot_defs.h sys/fs/pc98pt.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS_BOOT) -Ifs -Isys/fs -c -o $@ $<

$(BOOT_OUT)/loader_hdd_debug.elf: $(BOOT_DBG_ALL_OBJ) boot/loader.ld
	$(LD) -m elf_i386 -T boot/loader.ld -Map=$(@:.elf=.map) -o $@ $(filter %.o,$^)

$(BOOT_OUT)/loader_hdd_debug.bin: $(BOOT_OUT)/loader_hdd_debug.elf
	$(OBJCOPY) -O binary $< $@
	@SIZE=$$(wc -c < $@); \
	if [ $$SIZE -gt 8192 ]; then \
		echo "ERROR: loader_hdd_debug.bin is $$SIZE bytes (max 8192)"; \
		exit 1; \
	else \
		echo "loader_hdd_debug.bin: $$SIZE / 8192 bytes"; \
	fi

boot-debug: $(BOOT_OUT)/loader_hdd_debug.bin

clean-boot-debug:
	rm -f $(BOOT_OUT)/boot_debug.o $(BOOT_OUT)/loader_hdd_debug.elf $(BOOT_OUT)/loader_hdd_debug.bin

.PHONY: boot clean-boot boot-debug clean-boot-debug

$(BOOT_C_OBJ) $(BOOT_DBG_C_OBJ): $(LAYOUT_HEADER)
$(BOOT_OUT)/loader_fat_new.bin: boot/loader_fat_new.asm $(LAYOUT_HEADER)
	$(LAYOUT_CPP) -traditional-cpp $< -o $(BUILD_OUT)/loader_fat_new.asm
	@mkdir -p $(@D)
	$(AS) -f bin $(BUILD_OUT)/loader_fat_new.asm -o $@

$(BOOT_OUT)/%.bin: boot/%.asm $(LAYOUT_HEADER)
	@mkdir -p $(@D)
	$(AS) -f bin $< -o $@
