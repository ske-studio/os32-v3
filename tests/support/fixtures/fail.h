#ifndef TESTS_FIXTURES_FAIL_H
#define TESTS_FIXTURES_FAIL_H

#if !defined(__i386__) && !defined(__powerpc__) && !defined(__PPC__)
#include <unistd.h>
#endif

static __attribute__((noreturn)) void fixture_fail(const char *message, unsigned length)
{
#if defined(__i386__)
    __asm__ volatile("int $0x80" :: "a"(4), "b"(2), "c"(message), "d"(length) : "memory");
    __asm__ volatile("int $0x80" :: "a"(1), "b"(199));
#elif defined(__powerpc__) || defined(__PPC__)
    register unsigned call __asm__("r0") = 4;
    register unsigned arg __asm__("r3") = 2;
    register const char *buf __asm__("r4") = message;
    register unsigned len __asm__("r5") = length;
    __asm__ volatile("sc" : "+r"(arg) : "r"(call), "r"(buf), "r"(len) : "memory", "cr0");
    call = 1;
    arg = 199;
    __asm__ volatile("sc" :: "r"(call), "r"(arg));
#else
    ssize_t written = write(2, message, length);
    (void)written;
    _exit(199);
#endif
    __builtin_unreachable();
}

#define FAIL(name) fixture_fail("FAIL " name "\n", sizeof("FAIL " name "\n") - 1)
#define FAIL_IF(cond, name) do { if (cond) FAIL(name); } while (0)

#endif
