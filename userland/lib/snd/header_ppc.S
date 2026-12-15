.section .shlib_hdr,"a",@progbits
.globl __os32_shlib_header
__os32_shlib_header:
    .long 0x42494c53, 1, (entries_end - entries) / 4
    .long __shlib_data_start, __shlib_data_pages, __shlib_text_pages, 0, 0
entries:
.macro SND_ENTRY name
    .long \name
.endm
.macro SND_RESERVED name
    .long \name
    .pushsection .text
    .globl \name
\name:
    li 3,-10
    blr
    .popsection
.endm
.include "userland/lib/snd/entries.inc"
entries_end:
