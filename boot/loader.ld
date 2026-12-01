/* ============================================================
 * loader.ld — HDD新ローダー用リンカスクリプト
 *
 * 0x8000 に配置。ASMエントリが先頭に来るようにする。
 * BSS は NOLOAD (バイナリに含まれない)。
 * ASM側で __bss_start 〜 __bss_end をゼロクリアする。
 * ============================================================ */

/* Canonical: sys/include/memmap.h; checked by test_boot_named_constants.py. */
MEM_LOADER_START = 0x8000;

ENTRY(loader_entry)

SECTIONS
{
    . = MEM_LOADER_START;

    .text : {
        boot/loader_hdd.o(.text)
        *(.text)
        *(.text.*)
    }

    .data : {
        *(.data)
        *(.data.*)
        *(.rodata)
        *(.rodata.*)
    }

    .bss (NOLOAD) : {
        __bss_start = .;
        *(.bss)
        *(.bss.*)
        *(COMMON)
        __bss_end = .;
    }

    ASSERT(__bss_end <= 0x10000, "HDD loader overlaps compressed input")

    /DISCARD/ : {
        *(.note*)
        *(.eh_frame)
        *(.comment)
    }
}
