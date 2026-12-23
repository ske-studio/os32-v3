# feature/sqlite owns this selection.
C_FEATURES += sys/kern/sqlite_engine.c sys/kern/sqlite_outer.c lib/sqlite3/os32_sqlite_test.c
ifeq ($(ARCH),ppc)
GAS_ARCH_EXEC += sys/arch/ppc/sqlite_stack_ppc.S
C_FEATURES += sys/kapi/kapi_db.c lib/shift_di.c lib/softfloat_bits.c $(SOFTFLOAT_RESIDENT_SOURCES)
else
C_FEATURES += sys/kern/time/ktime_ticks.c
ASM_FEATURES += lib/sqlite3/sqlite_stack.asm
endif
