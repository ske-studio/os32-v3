#include "kpeek.h"
#include "hwb_wire.h"
#ifdef INPUT_MEASURE_DIAG
#include "input_measure.inc"
#endif

static i32 diag_common_call(u32 op, void *buf, u32 size, int paused)
{
#ifdef USB_STAT_DIAG
    if (op == USB_STAT_OP) return usb_stat_read(buf, size);
#endif
#ifdef INPUT_MEASURE_DIAG
    if (op == INPUT_MEASURE_USB || op == INPUT_MEASURE_FG1)
        return input_measure_record(op, buf, size);
#endif
    if (op == HW_OP) return hwb_access(buf, size);
    /* PC-98 の復帰一時停止中も上の診断は使える。 */
    if (paused) return -1;
    return kpeek_call(op, buf, size);
}
