BITS 32
%include "sys/arch/x86/kernel/entry_layout.inc"
section .text
extern inp, outp
%define IRQ_ENTER
%define IRQ_LEAVE
%define IRETD_USER ret
%macro out 2
    pushad
    movzx eax, %2
    push eax
    push dword %1
    call outp
    add esp, 8
    popad
%endmacro
%macro in 2
    push dword %2
    call inp
    add esp, 4
%endmacro
