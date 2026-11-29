ENTRY(_start)
PHDRS { low PT_LOAD FLAGS(7); root PT_LOAD FLAGS(6); client PT_LOAD FLAGS(7); }
SECTIONS {
    .low 0x100000 : { *(.low) } :low
    .root 0x500000 : { *(.root) } :root
    .text 0x1000000 : { *(.text*) } :client
    .rodata : { *(.rodata*) } :client
    .data : { *(.data*) } :client
    .bss : { *(.bss*) } :client
}
