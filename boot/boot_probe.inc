; Named constants; C mirrors are checked by test_boot_named_constants.py.
%ifndef OS32_BOOT_BOOT_PROBE_INC
%define OS32_BOOT_BOOT_PROBE_INC
; Current RAM probe policy (512 KiB stride, two alternating patterns).
BOOT_PROBE_STEP_KIB EQU 512
BOOT_PROBE_PATTERN_A EQU 0xAA55AA55
BOOT_PROBE_PATTERN_B EQU 0x55AA55AA
; Emit the same flat-mode test in the FD loader and the HDD testable section.
%macro BOOT_A20_COMPARE 0
boot_a20_compare:
        mov     al, [ecx]
        mov     ah, [edx]
        not     ah
        mov     [ecx], ah
        cmp     [ecx], ah
        jne     .restore
        not     ah
        cmp     [edx], ah
        sete    dl
        jmp     .finish
.restore:
        xor     dl, dl
.finish:
        mov     [ecx], al
        cmp     [ecx], al
        sete    al
        and     al, dl
        movzx   eax, al
        ret
%endmacro
%endif
