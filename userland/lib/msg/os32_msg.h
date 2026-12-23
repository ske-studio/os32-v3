#ifndef OS32_MSG_H
#define OS32_MSG_H

/* Bind once at startup. The allocation lives until process exit. */
void os32_msg_bind(const char *scope, void *(*alloc)(unsigned long), unsigned long cap);
int os32_msg_load(void);
const char *os32_msg(unsigned long id, const char *en) __attribute__((format_arg(2)));

#include <stdarg.h>

typedef union { long i; const char *s; } OS32_MsgArg;
typedef struct {
    void (*text)(void *ctx, const char *p, unsigned len);
    void (*arg)(void *ctx, const char *spec, char conv, OS32_MsgArg a);
} OS32_MsgSink;

int os32_msg_collect(const char *en, va_list ap, OS32_MsgArg *a);
void os32_msg_walk(const char *fmt, const OS32_MsgArg *a, int n,
                   const OS32_MsgSink *sink, void *ctx);
int os32_msg_printf(unsigned long id, const char *en, ...)
    __attribute__((format(printf, 2, 3)));

#endif
