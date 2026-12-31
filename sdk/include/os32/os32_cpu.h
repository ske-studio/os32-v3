#ifndef OS32_CPU_H
#define OS32_CPU_H

/* 起動時に一度調べて変数に保存し、ループの中では呼ばない。
 * OS32 がアプリに許す能力だけを返す。SSE・SSE2 は OS が CR4.OSFXSR を立てない。
 * PowerPC の常駐シェルでも ALTIVEC を返すが、常駐とその呼出先では使わない。 */
#define OS32_CPU_FPU     (1UL << 0)  /* 浮動小数点の回路 (x86 で無い時は OS が代行) */
#define OS32_CPU_TSC     (1UL << 1)
#define OS32_CPU_CMOV    (1UL << 2)
#define OS32_CPU_MMX     (1UL << 3)
#define OS32_CPU_MMXEXT  (1UL << 4)  /* AMD の拡張の旗。Intel の CPU では立たない */
#define OS32_CPU_3DNOW   (1UL << 5)
#define OS32_CPU_ALTIVEC (1UL << 6)  /* PowerPC USER の MSR.VEC と退避 */

#ifdef __i386__
static __inline__ int os32_cpu_flag_writable(unsigned long mask)
{
    unsigned long original, changed;
    __asm__ volatile("pushfl; popl %0; movl %0,%1; xorl %2,%1;"
                     "pushl %1; popfl; pushfl; popl %1; pushl %0; popfl"
                     : "=&r"(original), "=&r"(changed) : "r"(mask) : "cc", "memory");
    return ((original ^ changed) & mask) != 0;
}

static __inline__ unsigned long os32_cpu_cpuid(unsigned long leaf, unsigned long *features)
{
    unsigned long edx;
    __asm__ volatile("cpuid" : "+a"(leaf), "=d"(edx) : : "ebx", "ecx");
    *features = edx;
    return leaf;
}
#endif

static __inline__ unsigned long os32_cpu_family(void)
{
#ifdef __i386__
    unsigned long signature, family, unused;
    if (!os32_cpu_flag_writable(1UL << 21))  /* ID */
        return os32_cpu_flag_writable(1UL << 18) ? 4 : 3;  /* AC */
    signature = os32_cpu_cpuid(1, &unused);
    family = (signature >> 8) & 15;
    if (family == 15) family += (signature >> 20) & 255;
    return family;
#else
    return 0;  /* PowerPC の PVR は特権命令で読む。 */
#endif
}

static __inline__ unsigned long os32_cpu_caps(void)
{
#ifdef __i386__
    unsigned short msw;
    unsigned long caps, features;
    __asm__ volatile("smsw %0" : "=r"(msw));
    caps = (msw & 4) ? 0 : OS32_CPU_FPU;  /* CR0.EM */
    if (!os32_cpu_flag_writable(1UL << 21)) return caps;
    os32_cpu_cpuid(1, &features);
    if (features & (1UL << 4)) caps |= OS32_CPU_TSC;
    if (features & (1UL << 15)) caps |= OS32_CPU_CMOV;
    /* MMX・3DNow! も CR0.EM が立つと使えない。 */
    if (!(caps & OS32_CPU_FPU)) return caps;
    if (features & (1UL << 23)) caps |= OS32_CPU_MMX;
    if (os32_cpu_cpuid(0x80000000UL, &features) >= 0x80000001UL) {
        os32_cpu_cpuid(0x80000001UL, &features);
        if (features & (1UL << 22)) caps |= OS32_CPU_MMXEXT;
        if (features & (1UL << 31)) caps |= OS32_CPU_3DNOW;
    }
    return caps;
#elif defined(__PPC__)
#ifndef _SOFT_FLOAT
    return OS32_CPU_ALTIVEC | OS32_CPU_FPU;
#else
    return OS32_CPU_ALTIVEC;
#endif
#else
    return 0;
#endif
}

#endif
