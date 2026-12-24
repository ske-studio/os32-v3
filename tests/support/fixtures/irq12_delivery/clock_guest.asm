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
%macro write_ext 2
    mov dx, 018ch
    mov al, %1
    out dx, al
    mov dx, 018eh
    mov al, %2
    out dx, al
%endmacro
%macro expect_data 1
    in al, dx
    cmp al, %1
    je short %%ok
    ud2
%%ok:
%endmacro
clock_start:
    ; An upload crosses a batch boundary before the synthesis clock starts.
    write_reg 0eh, 0
    expect_data 0ffh
    write_reg 0ffh, 0
    expect_data 1
    write_reg 029h, 0
    write_ext 010h, 0
    mov dx, 018ch
    expect_data 8
%assign planar 0
%rep 2
    write_ext 1, planar
    write_ext 2, 0
    write_ext 3, 0
    write_ext 0, 060h
    write_ext 8, 05ah
    mov al, 0a5h
    times 130 out dx, al
    mov al, 03ch
    out dx, al
    write_ext 2, 0
    write_ext 0, 020h
    mov dx, 018ch
    mov al, 8
    out dx, al
    mov dx, 018eh
    in al, dx
    in al, dx
    expect_data 05ah
    expect_data 0a5h
    times 129 in al, dx
    expect_data 03ch
%assign planar 2
%endrep
    write_ext 010h, 080h
    mov dx, 018ch
    in al, dx
    in al, dx
    write_ext 010h, 01ch
    write_reg 029h, 31
    write_reg 7, 03eh
    write_reg 8, 15
    write_reg 0, 83
    write_reg 026h, 210
    write_reg 027h, 07ah
    mov dx, 0188h
    cmp bh, 2
    jne ordinary
    mov al, 0ffh
    out 0ah, al
global clock_wait_mask, clock_unmasked
clock_wait_mask:
    in al, 08h
    cmp al, 010h
    jne bad_status
    cli
    mov al, 0efh
    out 0ah, al
    in al, 08h
    cmp al, 010h
    jne bad_status
    sti
    in al, dx
clock_unmasked:
    test bl, bl
    jz bad_status
    mov bl, 0
ordinary:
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
    times 16 in al, dx
    cmp al, 2
    jne bad_status
    mov dx, 0188h
    mov al, 0
    out dx, al
    mov dx, 018ah
    mov al, 37
global clock_pitch_write
clock_pitch_write:
    out dx, al
    in al, dx
    cmp al, 37
    jne bad_status
    mov dx, 0188h
    in al, dx
    mov al, 027h
    out dx, al
    in al, dx
    mov dx, 018ah
    mov al, 078h
    out dx, al
    mov dx, 0188h
    in al, dx
    cmp al, 0
    jne bad_status
    mov al, 027h
    out dx, al
    in al, dx
    mov dx, 018ah
    mov al, 07ah
    out dx, al
    mov al, 020h
    out 08h, al
    out 00h, al
    mov bl, 1
    iret
bad_status:
    ud2

; Both IRQs enabled: Timer B runs continuously, with no foreground I/O.
global clock_dual_start, clock_dual_busy, clock_dual_timer, clock_dual_sound
clock_dual_start:
    write_reg 029h, 31
    write_reg 026h, 221
    write_reg 027h, 02ah
clock_dual_busy:
    jmp short clock_dual_busy
    hlt
clock_dual_timer:
    mov al, 020h
    out 00h, al
    iret
clock_dual_sound:
    write_reg 027h, 02ah
global clock_no_ack_sound
clock_no_ack_sound:
    mov al, 020h
    out 08h, al
    out 00h, al
    iret

; Unused services reached only by physical boot or a different KAPI slot.
section .text
%macro unused_service 1
global %1
%1:
    ud2
%endmacro
unused_service shell_print
unused_service appslot_abort_request
unused_service v86_bios_attach_second
unused_service exec_ledger_owner
unused_service v86_mem_setup
unused_service v86_bios_boot_daua
unused_service platform_loop_dev_read_chs
unused_service platform_loop_dev_get_geometry
unused_service platform_loop_dev_read_lba
unused_service v86_mem_teardown
unused_service v86_bios_detach_disk
unused_service v86_bios_call_count
unused_service v86_io_trap_count
unused_service v86_io_last_port
unused_service v86_gdc_capture
