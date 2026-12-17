#ifndef OS32_PERF_CONTRACT_H
#define OS32_PERF_CONTRACT_H

/* Private kdebug payload, native 32-bit words on both machines. */
#define PERF_QUERY 0x50455201u
#define PERF_VERSION 1u
#define PERF_DMA 1u
#define PERF_RFD_RECYCLE 2u
enum perf_reason {
    PERF_COMPAT, PERF_OFFLINE, PERF_NO_DMA, PERF_AUTO_UNKNOWN, PERF_STANDARD
};
enum perf_unit { PERF_TICKS = 1 };
struct perf_deadline { unsigned unit, value; };
struct perf_info {
    unsigned version, size, request, bound, caps, standard, scan;
    struct perf_deadline deadline;
    unsigned reason;
};

/* Resident to paired module only. */
struct perf_view {
    struct perf_info *out;
    struct perf_info info;
};
#endif
