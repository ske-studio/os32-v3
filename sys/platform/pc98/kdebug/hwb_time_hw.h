#ifndef HWB_TIME_HW_H
#define HWB_TIME_HW_H

static inline unsigned long long hwb_stamp(void)
{
    unsigned long long stamp;
    /* TSC support (including CPUID) was checked before any I/O. */
    __asm__ volatile("cpuid; rdtsc" : "=A"(stamp) : "a"(0) : "ebx", "ecx", "memory");
    return stamp;
}

/* Keep the stores and loop control in the baseline. */
#define HWB_LOOP(input, store) \
    __asm__ volatile("xorl %%eax,%%eax; 1: " input store "; decl %%ecx; jnz 1b" \
                     : "+D"(dst), "+c"(count) : "d"(port) : "eax", "memory", "cc")
#define HWB_PAIR(input, store) do { \
    if (empty) HWB_LOOP("", store); else HWB_LOOP(input, store); \
} while (0)

static inline unsigned long long hwb_interval(void *dst, u16 port, u32 width, u32 count, int rep, int empty)
{
    unsigned long long start = hwb_stamp();
    if (rep) {
        if (empty) __asm__ volatile("xorl %%eax,%%eax" ::: "eax", "cc");
        else __asm__ volatile("xorl %%eax,%%eax; cld; rep insw"
                              : "+D"(dst), "+c"(count) : "d"(port) : "eax", "memory", "cc");
    } else if (width == 1) {
        HWB_PAIR("inb %%dx,%%al; ", "movb %%al,(%%edi); addl $1,%%edi");
    } else if (width == 2) {
        HWB_PAIR("inw %%dx,%%ax; ", "movw %%ax,(%%edi); addl $2,%%edi");
    } else {
        HWB_PAIR("inl %%dx,%%eax; ", "movl %%eax,(%%edi); addl $4,%%edi");
    }
    return hwb_stamp() - start;
}
#undef HWB_PAIR
#undef HWB_LOOP
#endif
