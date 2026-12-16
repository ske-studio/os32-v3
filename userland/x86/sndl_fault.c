void sndl_raise_fault(void)
{
    __asm__ __volatile__(
        "movl $1, %%eax\n\t"
        "xorl %%edx, %%edx\n\t"
        "xorl %%ecx, %%ecx\n\t"
        "divl %%ecx"
        : : : "eax", "ecx", "edx", "cc", "memory");
}
