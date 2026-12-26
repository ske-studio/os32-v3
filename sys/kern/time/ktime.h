/* Microsecond clock retry limit and diagnostic counters. */
#ifndef __KTIME_H
#define __KTIME_H

/* Three failed snapshots exhaust one call. */
#define TIME_RETRY_MAX 3

/* The diagnostic image counts strictly backward samples. */
#if defined(WORK_TIME_DIAG) || defined(SPLASH_RASTER_DIAG)
#define KTIME_CLAMP_DIAG 1
extern u32 ktime_clamp_count;
#endif

#endif /* __KTIME_H */
