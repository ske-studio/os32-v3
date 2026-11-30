/* ======================================================================== */
/*  KTIME.H — µs 時計の退役した私有 import (票 TASK_HAL_WIRING §1-5)       */
/*                                                                          */
/*  時計そのもの (`sys_time_now`) の宣言は sys/include/sys.h。                   */
/*  起動時の注入試験はホストへ移設済み。ここは私有 import の互換口。       */
/*  型・保存領域・get/set/clear は残すが、値を書いても時計には影響しない。  */
/* ======================================================================== */

#ifndef __KTIME_H
#define __KTIME_H

/* Three failed snapshots exhaust one call; shared with the retained array. */
#define TIME_RETRY_MAX 3

struct time_test_feed {
    int p1;      /* 0 / 1 */
    int p2;      /* 0 / 1 */
    int count;   /* 旧注入値。現在は時計に使わない */
};

/* 保存領域だけを保持する。clear は n を 0 に戻す。 */
/* Import ABI hashes this declaration spelling; the C definition uses
 * TIME_RETRY_MAX and the compiler checks that both array bounds agree. */
extern struct time_test_feed time_test_feed[3];
extern volatile int time_test_feed_n;

void time_test_feed_clear(void);

/* The diagnostic image counts strictly backward samples. */
#if defined(WORK_TIME_DIAG) || defined(SPLASH_RASTER_DIAG)
#define KTIME_CLAMP_DIAG 1
extern u32 ktime_clamp_count;
#endif

#endif /* __KTIME_H */
