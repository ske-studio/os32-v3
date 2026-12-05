/* Freestanding i386 host runtime for the SDK. Each allocation has its own mapping. */
typedef unsigned int size_t;
void *malloc(size_t n)
{
    unsigned int bytes = n+16, args[] = {0,bytes,3,0x22,~0u,0};
    int address;
    __asm__ volatile("int $0x80" : "=a"(address) : "0"(90), "b"(args) : "memory");
    if ((unsigned int)address >= (unsigned int)-4095) return 0;
    unsigned int *p = (void *)address;
    p[0] = bytes;
    return p+4;
}
void *calloc(size_t n,size_t size) { return malloc(n*size); }
void free(void *ptr)
{
    if (ptr) {
        unsigned int *p = (unsigned int *)ptr-4;
        int rc;
        __asm__ volatile("int $0x80" : "=a"(rc) : "0"(91), "b"(p), "c"(*p) : "memory");
    }
}
void *memcpy(void *dst,const void *src,size_t n)
{
    for (size_t i=0; i<n; i++) ((char *)dst)[i]=((const char *)src)[i];
    return dst;
}
void *memset(void *dst,int val,size_t n)
{
    for (size_t i=0; i<n; i++) ((char *)dst)[i]=val;
    return dst;
}
