#ifndef OS32_MSG_H
#define OS32_MSG_H

/* Bind once at startup. The allocation lives until process exit. */
void os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap);
int os32_msg_load(void);
const char *os32_msg(unsigned long id, const char *en) __attribute__((format_arg(2)));

#endif
