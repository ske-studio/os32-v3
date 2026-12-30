/* GENERATED GENERATION REF BEGIN */
__os32_abi_12_mem_4_fmt_5 = 0;
/* GENERATED GENERATION REF END */
OUTPUT_FORMAT("elf32-powerpc")
OUTPUT_ARCH(powerpc:common)
ENTRY(__os32_shlib_header)
SECTIONS
{
    . = DEFINED(__os32_shlib_base) ? __os32_shlib_base : 0;
    __shlib_base = .;
    .shlib_hdr : {
        KEEP(*(.shlib_hdr))
        . = ALIGN(4096);
    }
    ASSERT(SIZEOF(.shlib_hdr) == 4096, "invalid table page")
    .text : { *(.text*) }
    .rodata : { *(.rodata*) *(.sdata2*) . = ALIGN(4096); }

    . = ALIGN(4096);
    __shlib_data_start = .;
    .data : {
        __os32_imports_start = .; *(.os32_imports) __os32_imports_end = .;
        *(.data*) *(.sdata*) *(.got .got.* .got2 .fixup) }
    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss*) *(.sbss*) *(COMMON)
        __bss_end = .;
    }
    . = ALIGN(4096);
    __shlib_data_end = .;
    _end = .;
    __shlib_text_pages = ABSOLUTE((__shlib_data_start - __shlib_base) / 4096);
    __shlib_data_pages = ABSOLUTE((__shlib_data_end - __shlib_data_start) / 4096);

    .os32_kapi_layout 0 (INFO) : { KEEP(*(.os32_kapi_layout)) }
    .os32_generations 0 (INFO) : { KEEP(*(.os32_generations)) }
    .os32_generation_ref 0 (INFO) : { KEEP(*(.os32_generation_ref)) }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
