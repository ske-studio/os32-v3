#ifndef OS32_V86_CALL_H
#define OS32_V86_CALL_H
#include "../../include/types.h"
struct kapi_arg_source;
/* Core admission/staging for the four public V86 calls. Low mappings remain
 * the session's responsibility. The caller is stopped until checked copyout. */
int v86_call_init(void);
void *v86_call_mailbox(void);
int v86_call_admit(void);
int v86_call_pinned(void);
/* 0: other slot, 1: handled, -1: bad caller memory (cleaned before FAULT). */
int v86_call_dispatch(u32 slot, void *target, struct kapi_arg_source *src, unsigned count,
                      u32 *result);
int v86_soft_in(u16 port, u8 *value);
int v86_soft_out(u16 port, u8 value);
void v86_call_cleanup(void);
#endif
