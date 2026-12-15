.section .rodata
.global pad2_table
pad2_table:
.incbin "padmap.bin"
.section .note.GNU-stack,"",@progbits
