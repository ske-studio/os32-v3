# ============================================================================
#  sdk-target.mk — SDK の target の選択 (分離の第 5 段 S1)
#
#  CRT・link script・Rust target・ELF emulation・call ABI を sdk/target_profile.py
#  からひと組で引く (python の起動は make 1 回につき 1 回)。値の正は profile で、
#  ここと build/config.mk は写しを持たない。
#  override: コマンド行・MAKEFLAGS・環境変数 (-e) の SDK_TARGET_*=... や、この
#  ファイルの一覧・補助の変数の上書きで選択をすり替えさせない。
# ============================================================================
override SDK_TARGET := $(ARCH)-$(PLATFORM)
override SDK_TARGET_TOKENS := $(shell python3 -B sdk/target_profile_cli.py --target $(SDK_TARGET) --make --root sdk 2>/dev/null)
override SDK_TARGET_STATUS := $(.SHELLSTATUS)
ifneq ($(SDK_TARGET_STATUS),0)
$(error sdk target profile query failed for $(SDK_TARGET) (status $(SDK_TARGET_STATUS)): python3 -B sdk/target_profile_cli.py)
endif
override sdk_target_comma := ,
override sdk_target_name = $(word 1,$(subst =, ,$(1)))
override sdk_target_value = $(subst $(sdk_target_comma), ,$(patsubst $(call sdk_target_name,$(1))=%,%,$(1)))
$(foreach token,$(SDK_TARGET_TOKENS),$(eval override $(call sdk_target_name,$(token)) := $(call sdk_target_value,$(token))))
ifneq ($(SDK_TARGET_ELF_EMULATION),$(ELF_EMULATION))
$(error sdk target profile and build/arch disagree on the ELF emulation: $(SDK_TARGET_ELF_EMULATION) / $(ELF_EMULATION))
endif

SDK_CRT_ROOT = $(dir $(firstword $(SDK_TARGET_CRT_USER)))
sdk_crt_source = $(patsubst $(SDK_CRT_ROOT)%,$(APP_CRT_DIR)/%,$(1))
