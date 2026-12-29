#ifndef MPEG_MMX_H
#define MPEG_MMX_H

static int cpu_mmx(void)
{
    unsigned a, d, f, g;
    __asm__("pushfl; popl %0; movl %0,%1; xorl $0x200000,%1; pushl %1; popfl;"
            "pushfl; popl %1; pushl %0; popfl" : "=&r"(f), "=&r"(g) : : "cc");
    if (!((f ^ g) & 0x200000)) return 0;
    __asm__("cpuid" : "=a"(a), "=d"(d) : "a"(1) : "ebx", "ecx");
    return d >> 23 & 1;
}

#endif
