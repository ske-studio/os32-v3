#include "ppc_oea.h"
.text
.globl ppc_7400_sr_sdr1_load
ppc_7400_sr_sdr1_load:
    sync
    li 5,0
    li 6,PPC_SR_COUNT
    mtctr 6
1:  lwz 6,0(3)
    mtsrin 6,5
    addis 5,5,0x1000
    addi 3,3,4
    bdnz 1b
    sync
    isync
    sync
    mtsdr1 4
    sync
    isync
    blr

.globl ppc_7400_mmu_enable
ppc_7400_mmu_enable:
    mfmsr 3
    ori 3,3,(PPC_MSR_IR|PPC_MSR_DR)
    dssall
    sync
    mtmsr 3
    sync
    isync
    blr
.section .note.GNU-stack,"",@progbits
