    .text
    .globl _start
_start:
    mr 11,1
    mflr 12
    lis 1,__stack_top@ha
    addi 1,1,__stack_top@l
    stwu 11,-32(1)
    stw 12,24(1)
    mr 3,5
    bl powermac_boot
    lwz 12,24(1)
    mtlr 12
    lwz 1,0(1)
    blr
    .section .note.GNU-stack,"",@progbits
