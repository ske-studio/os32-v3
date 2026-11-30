; The model executes ordinary register operations and IRET. FM and PIC I/O
; goes through the production #GP handler, and IRQ0 through its IRQ frame.
bits 16
section .guest align=16
global clock_start, clock_isr, clock_busy, clock_poll, clock_poll_resume
%macro write_reg 2
    mov dx, 0188h
    mov al, %1
    out dx, al
    mov dx, 018ah
    mov al, %2
    out dx, al
%endmacro
clock_start:
    write_reg 7, 03eh
    write_reg 8, 15
    write_reg 0, 83
    write_reg 026h, 0f8h
    write_reg 027h, 00ah
    mov dx, 0188h
    test bh, bh
    jnz clock_poll
clock_busy:
    test bl, bl
    jz clock_busy
    hlt
clock_poll:
    in al, dx
clock_poll_resume:
    test bl, bl
    jz clock_poll
    hlt
clock_isr:
    mov dx, 0188h
    in al, dx
    cmp al, 2
    jne bad_status
    write_reg 0, 37
    in al, dx
    cmp al, 37
    jne bad_status
    write_reg 027h, 020h
    mov dx, 0188h
    in al, dx
    cmp al, 0
    jne bad_status
    mov al, 020h
    out 08h, al
    out 00h, al
    mov bl, 1
    iret
bad_status:
    ud2
