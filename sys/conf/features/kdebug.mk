# feature/kdebug owns this selection.
C_FEATURES += sys/kern/kdebug/kdebug_module.c
ifeq ($(PLATFORM),pc98)
C_FEATURES += sys/kern/module/debug_probe.c
endif
