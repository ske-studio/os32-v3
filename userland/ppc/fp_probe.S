.text
.align 2
.globl ppc_fp_load
.type ppc_fp_load,@function
ppc_fp_load:
    li 4,784
    lvx 0,3,4
    mtvscr 0
    lwz 4,264(3)
    mtvrsave 4
    .irp reg,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    li 4,272+16*\reg
    lvx \reg,3,4
    .endr
    lfd 0,256(3)
    mtfsf 255,0
    .set fp_offset,0
    .irp reg,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    lfd \reg,fp_offset(3)
    .set fp_offset,fp_offset+8
    .endr
    blr
.size ppc_fp_load,.-ppc_fp_load
.globl ppc_fp_store
.type ppc_fp_store,@function
ppc_fp_store:
    .set fp_offset,0
    .irp reg,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    stfd \reg,fp_offset(3)
    .set fp_offset,fp_offset+8
    .endr
    .irp reg,0,1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31
    li 4,272+16*\reg
    stvx \reg,3,4
    .endr
    mfvrsave 4
    stw 4,264(3)
    mfvscr 0
    li 4,784
    stvx 0,3,4
    li 4,272
    lvx 0,3,4
    mffs 0
    stfd 0,256(3)
    lfd 0,0(3)
    blr
.size ppc_fp_store,.-ppc_fp_store
.globl ppc_fp_zero
.type ppc_fp_zero,@function
ppc_fp_zero:
    lis 3,.Luser_zero@ha
    addi 3,3,.Luser_zero@l
    b ppc_fp_load
.size ppc_fp_zero,.-ppc_fp_zero
.section .rodata
.balign 16
.Luser_zero:
    .zero 796
    .long 0x00010000
.Ldenormal:
    .long 1,1,1,1
.text
.globl ppc_fp_denormal
.type ppc_fp_denormal,@function
ppc_fp_denormal:
    lis 3,.Ldenormal@ha
    addi 3,3,.Ldenormal@l
    lvx 0,0,3
    vaddfp 0,0,0
    blr
.size ppc_fp_denormal,.-ppc_fp_denormal
.section .note.GNU-stack,"",@progbits
