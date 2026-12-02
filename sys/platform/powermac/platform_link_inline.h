/* Selected through the platform include path; PPC uses external boundaries. */
#ifndef OS32_POWERMAC_LINK_PLATFORM_INLINE_H
#define OS32_POWERMAC_LINK_PLATFORM_INLINE_H
#include "sys/hal/net/link_platform.h"
#include "platform_hwb_session.h"
#if PLATFORM_HWB_SESSION
void link_platform_session(u32 generation);
#else
static inline void link_platform_session(u32 generation) { (void)generation; }
#endif
#endif
