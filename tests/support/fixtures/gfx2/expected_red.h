#ifndef GFX2_EXPECTED_RED_H
#define GFX2_EXPECTED_RED_H

/* Emit only after checking the exact current failure and its side effects. */
#define EXPECTED_RED(message) do { \
    static const char red[] = "XFAIL " message "\n"; \
    __asm__ volatile("int $0x80" :: "a"(4), "b"(1), "c"(red), "d"(sizeof(red) - 1) : "memory"); \
} while (0)

#endif
