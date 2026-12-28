# feature/fep owns this selection.
C_FEATURES += sys/kern/fep_boot.c sys/kern/ime/fep_module.c
ifeq ($(ARCH),ppc)
C_FEATURES += sys/platform/powermac/fep_imports.c
endif
