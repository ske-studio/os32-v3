#ifndef DISPLAY_PROBE_STATS_H
#define DISPLAY_PROBE_STATS_H

#include "os32api.h"

/* The drawing probes accept an unavailable counter pair on a product kernel. */
typedef struct {
    GFX_Stats before;
    int status;
} DisplayProbeStats;

static inline void probe_stats_begin(KernelAPI *api, DisplayProbeStats *s)
{
    s->status = api->gfx_stats(&s->before);
#ifdef KDEBUG_MEASURE
    if (s->status == OS32_ERR_NOSYS) {
        MemStat mem;
        if (api->mem_stat(0, &mem, sizeof(mem)) != sizeof(mem) || mem.kdebug_state == 1)
            s->status = OS32_ERR_IO;
    }
#endif
}

static inline int probe_stats_end(KernelAPI *api, const DisplayProbeStats *s, GFX_Stats *delta)
{
    GFX_Stats after;
    int rc = api->gfx_stats(&after);
    if (rc != s->status) return OS32_ERR_IO;
    if (rc) return rc;
    delta->present_bytes = after.present_bytes - s->before.present_bytes;
    delta->commits = after.commits - s->before.commits;
    return 0;
}

static inline int probe_stats_match(KernelAPI *api, const DisplayProbeStats *s,
                                    u32 bytes, u32 commits)
{
    GFX_Stats delta;
    int rc = probe_stats_end(api, s, &delta);
    return rc == OS32_ERR_NOSYS ||
           (!rc && delta.present_bytes == bytes && delta.commits == commits);
}

#endif
