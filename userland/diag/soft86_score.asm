; PC-98 2HD IPL. 52 phrases, 5616 timer B interrupts.
; With timely delivery: 52 * 54 * 2304 * (33 + 42) / 7987200 = 60.75 s.
%define PHRASE_COUNT 52
bits 16
org 0

; AL selects the register, AH is its data byte.
%macro fm 2
    mov ax, (((%2) << 8) | (%1))
    call opna
%endmacro

start:
    cli
    mov ax, cs
    mov ss, ax
    mov sp, 400h
    xor ax, ax
    mov ds, ax
    mov word [8*4], tick
    mov [8*4+2], cs
    mov word [14h*4], sound
    mov [14h*4+2], cs
    mov bx, 6000h
    test byte [501h], 80h
    jz .pit
    mov bx, 4e00h
.pit:
    mov al, 34h
    out 77h, al
    mov ax, bx
    out 71h, al
    mov al, ah
    out 71h, al
    push cs
    pop ds
    cld
    mov ax, 0a000h
    mov es, ax
    mov si, ready
    call show
    fm 27h, 30h                 ; stop and clear both flags
    fm 29h, 02h                 ; only B drives IRQ
    fm 26h, 0ddh
    mov al, 7eh                 ; IRQ0 and slave cascade only
    out 02h, al
    mov al, 0efh                ; slave IR4 = INT5
    out 0ah, al
    mov si, tone
    mov cx, (key_on-tone)/2
.patch:
    lodsw
    call opna
    loop .patch
    sti
.key:
    in al, 43h
    test al, 2
    jz .key
    in al, 41h
    test al, 80h
    jnz .key
    cli
    lodsw                       ; initial pitch, key-on at the input
    call opna
    mov word [ticks], 0
    fm 27h, 0ah                 ; LOAD B + enable flag B
    sti
.wait:                          ; no I/O between IRQ entries
    cmp byte [phrases], PHRASE_COUNT
    je .pass
    mov bx, [last_irq]
    mov ax, [ticks]
    sub ax, bx
    cmp ax, 200
    jae .timeout
    cmp word [ticks], 7500
    jb .wait
.timeout:
    mov si, failed
    jmp .end
.pass:
    mov si, passed
.end:
    cli
    fm 27h, 30h
    fm 29h, 0
    fm 28h, 0
    call show
    hlt

tick:
    push ax
    inc word [ticks]
    mov al, 20h
    out 00h, al
    pop ax
    iret

sound:
    push ax
    push dx
    mov ax, [ticks]
    mov [last_irq], ax
    inc byte [beat]
    mov al, [beat]
    cmp al, 27
    je .higher
    cmp al, 54
    je .rest
    cmp al, 81
    je .replay
    cmp al, 108
    jne .ack
    mov byte [beat], 0
    inc byte [phrases]
    cmp byte [phrases], PHRASE_COUNT
    je .finish
    fm 26h, 0ddh
    fm 0a4h, 22h
    fm 0a0h, 69h
    jmp .ack
.higher:
    fm 0a4h, 23h
    fm 0a0h, 08h
    jmp .ack
.rest:
    fm 28h, 0
    fm 26h, 0d6h
    jmp .ack
.replay:
    fm 0a4h, 23h
    fm 0a0h, 9ch
    fm 28h, 10h
.ack:
    fm 27h, 2ah                 ; clear B, leave it running
    jmp .eoi
.finish:
    fm 28h, 0
    fm 27h, 20h                 ; clear B and stop
.eoi:
    mov al, 20h
    out 08h, al
    out 00h, al
    pop dx
    pop ax
    iret

opna:
    mov dx, 188h
    out dx, al
    inc dx
    inc dx
    mov al, ah
    out dx, al
    ret

show:
    xor di, di
.next:
    lodsb
    xor ah, ah
    stosw
    test al, al
    jnz .next
    ret

tone: db 30h,1, 40h,12, 50h,31, 80h,15, 0b0h,7, 0b4h,80h, 0a4h,22h, 0a0h,69h
key_on: db 28h,10h
ready: db 'PRESS KEY',0
failed: db 'FAIL TIMEOUT',0
passed: db 'PASS 5616',0
ticks: dw 0
last_irq: dw 0
phrases: db 0
beat: db 0
times 1024-64-($-$$) db 0
times 64 db 0
times 77*2*8*1024-($-$$) db 0
