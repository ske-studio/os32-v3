#pragma once

/* Command probes capture English output without a guest configuration or DB. */
static inline int redirected(int fd) { (void)fd; return 0; }
static inline const char *os32_msg(unsigned long id, const char *en)
{
    (void)id;
    return en;
}
static inline void os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap)
{
    (void)scope;
    (void)alloc;
    (void)cap;
}
