#ifndef OS32_POWERMAC_KBOOT_LOG_H
#define OS32_POWERMAC_KBOOT_LOG_H
#include "types.h"
#define PM_LOG_SINK_MAX 2
struct pm_log_sink { int (*write)(void *, const char *, u32); void *ctx; };
/* CPU0, initialization only, static lifetime. No registration during writes.
 * write returns 0 on success, nonzero on failure. */
int pm_log_add_sink(const struct pm_log_sink *sink);
void pm_log_write(const char *bytes, u32 n);
/* Both addresses are mapped I/G VAs, never raw PA. Caller has DR=1,
 * EE=0, and a live root; use the fixed ESCC aperture from design section 4.
 * Returns failure if unavailable or registry full. Owns a static sink. */
int pm_log_escc_init(u32 csr_alias, u32 data_alias);
void pm_log_escc_write(const void *bytes, u32 len);
#endif
