/* KAPI kdebug_call の受け口 (TASK_KPEEK §2-3)。本体は起動時に読む部品
 * (kdebug.bin の ops slot 19)。部品が無ければ OS32_ERR_NOSYS。 */
#include "module.h"
#include "kdebug_measure.h"
#include "perf_contract.h"
#include "sys/net/nic.h"
#include "platform_usb_stat.h"
#include "io.h"
#ifdef INPUT_MEASURE_DIAG
#include "input_measure.h"
#endif
#include "gfx_measure_wire.h"
#ifdef KDEBUG_MEASURE
#include "gfx.h"
#endif
#include "platform_hwb_session.h"
#ifdef SND_GAP_DIAG
#include "snd_gap_contract.h"
#endif
#ifdef PM_KDEBUG
struct kdebug kdebug;
#endif
#ifdef PCM_E4_DIAG
#include "pcm_e4_diag.h"
#include "pcm_e4_wire.h"
#endif

/* 並びは kdebug 部品・shell と共有 (os32_kapi_shared.h)。 */
STATIC_ASSERT(sizeof(struct perf_info) == 10 * sizeof(u32), perf_info_layout);
STATIC_ASSERT(sizeof(KdebugPeek) == 40 + KDEBUG_PEEK_CHUNK, kdebug_peek_layout);

i32 kdebug_call(u32 op, void *buf, u32 size)
{
#ifdef LANBENCH_MEASURE
    if (op >= LANBENCH_START && op <= LANBENCH_READ)
        return kdebug_measure_running() ? bulk_call(op, buf, size) : OS32_ERR_NOSYS;
#endif
    if (op == PERF_QUERY) {
#if !defined(PM_KDEBUG) || (PM_LOAD_KDEBUG && KBOOT_LINK)
        if (!kdebug.ops.dbg_call) return OS32_ERR_NOSYS;
        struct perf_info *out = buf;
        if (!out || size != sizeof(*out) || out->version != PERF_VERSION ||
            out->size != sizeof(*out)) return OS32_ERR_INVAL;
        struct perf_view view = { .out = out, .info = net_perf() };
        return kdebug.ops.dbg_call(op, &view, sizeof(view));
#else
        return OS32_ERR_NOSYS;
#endif
    }
#ifdef KDEBUG_MEASURE
    if (op == GFX_STATS_QUERY) return size == sizeof(GFX_Stats) ? gfx_stats(buf) : OS32_ERR_INVAL;
#endif
#ifdef SND_GAP_DIAG
    if (op == SND_GAP_ARM || op == SND_GAP_INFO || op == SND_GAP_READ)
        return snd_gap_call(op, buf, size);
#endif
#ifdef INPUT_MEASURE_DIAG
    if (op == INPUT_MEASURE_USB || op == INPUT_MEASURE_FG1) return OS32_ERR_INVAL;
#endif
#ifdef GFX_MEASURE_DIAG
    if (op == GFX_MAP_AUDIT_DONE) return OS32_ERR_INVAL;
#endif
    if (op == GFX_TRACE_EVENT || op == GFX_TRACE_POLICY) return OS32_ERR_INVAL; /* kernel observation only */
#ifdef PCM_E4_DIAG
    if (op == PCM_E4_OP_RUN) {
        if (buf || size) return OS32_ERR_INVAL;
        return pcm_e4_run();
    }
#endif
#if PLATFORM_HWB_SESSION
    if (op == PLATFORM_HWB_ENTER || op == PLATFORM_HWB_LEAVE)
        return buf || size ? OS32_ERR_INVAL : exec_hwb_session(op);
#endif
#ifdef USB_STAT_DIAG
    if (op == USB_STAT_OP && kdebug.ops.dbg_call) {
        if (!buf || size != sizeof(struct usb_stat)) return OS32_ERR_INVAL;
        struct usb_stat_view view = {.out = buf};
        unsigned flags = irq_save();
        platform_usb_stat_view(&view);
        i32 rc = kdebug.ops.dbg_call(op, &view, sizeof(view));
        irq_restore(flags);
        return rc;
    }
#endif
    return kdebug.ops.dbg_call ? kdebug.ops.dbg_call(op, buf, size)
                               : OS32_ERR_NOSYS;
}
