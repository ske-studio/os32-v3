# feature/fep owns this selection.
C_FEATURES += sys/kern/fep_boot.c sys/kern/ime/fep_module.c
INCLUDE_FEATURES += sys/kern/ime
ifeq ($(ARCH),ppc)
C_FEATURES += sys/platform/powermac/fep_imports.c sys/kern/time/ktime_ticks.c
endif
