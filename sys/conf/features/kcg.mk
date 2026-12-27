# feature/kcg owns this selection.
C_FEATURES += sys/dev/video/kcg/kcg.c sys/dev/kcg/device_kcg.c
INCLUDE_FEATURES += sys/dev/video/kcg
ifeq ($(PLATFORM),pc98)
C_FEATURES += sys/dev/video/kcg/kcg_module.c
endif
