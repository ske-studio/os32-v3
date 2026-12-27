/* KAPI kdebug_call の受け口 (TASK_KPEEK §2-3)。本体は起動時に読む部品
 * (kdebug.bin の ops slot 18)。部品が無ければ OS32_ERR_NOSYS。 */
#include "module.h"
#include "platform_host_emu.h"
#include "platform_device.h"
#include "kdebug_measure.h"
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

const char *kdebug_state_name(int state)
{
    static const char *const names[] = {
        "OFF", "RUNNING", "NOT_FOUND", "BAD_HEADER", "PAIR_MISMATCH",
        "NO_IMAGE_CRC", "ABI_MISMATCH", "NO_PAGES", "SHORT_READ",
        "BAD_CRC", "INIT_FAILED", "RELOC_INVALID", "IMPORT_INVALID",
        "RECORD_FULL", "BAD_DEPENDENCY", "BUSY", "QUARANTINED"
    };
    if (state < 0 || (u32)state >= sizeof(names) / sizeof(names[0]))
        return "UNKNOWN";
    return names[state];
}

/* 並びは kdebug 部品・shell と共有 (os32_kapi_shared.h)。 */
STATIC_ASSERT(sizeof(KdebugPeek) == 40 + KDEBUG_PEEK_CHUNK, kdebug_peek_layout);

i32 kdebug_call(u32 op, void *buf, u32 size)
{
    if (op == KDEBUG_OP_HOST_EMU) {
#if PLATFORM_HOST_NP2
        if (!buf || !size) return OS32_ERR_INVAL;
        ((char *)buf)[0] = 0;
        if (!platform_np2_detect()) return 0;
        platform_np2_get_version(buf, size < 64 ? (int)size : 64);
        return 1;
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
