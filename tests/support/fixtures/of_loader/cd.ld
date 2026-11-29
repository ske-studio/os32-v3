ENTRY(cd_entry)
PHDRS { image PT_LOAD FLAGS(7); root PT_LOAD FLAGS(4); ofw PT_NOTE FLAGS(4); }
SECTIONS {
    .text 0x100000 : { *(.text*) } :image
    .rodata : { *(.rodata*) } :image
    .note.ofw : { *(.note.ofw) } :image :ofw
    .bss : { *(.bss*) } :image
    .root 0x500000 : { *(.root) } :root
}
