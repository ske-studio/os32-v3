%include "entry_layout.inc"
%include "cpu_flags.inc"
section .text
extern serial_irq_handler, ring3_abort_check, uart_out
%macro IRQ_ENTER 0
%endmacro
%macro IRQ_LEAVE 0
%endmacro
%macro RESTORE_KSEG 0
%endmacro
%macro IRETD_USER 0
        ret 8
%endmacro
%macro out 2
        movzx eax, %2
        push eax
        push dword %1
        call uart_out
        add esp, 8
%endmacro

; Model the interrupted frame; run the production entry and return checks.
global uart_fire_irq
uart_fire_irq:
        push dword [esp + 8]     ; EFLAGS
        push dword [esp + 8]     ; CS
        call irq_stub_4
        ret

%include "irq4_body.inc"

section .note.GNU-stack noalloc noexec nowrite progbits
