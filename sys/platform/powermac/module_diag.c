#include "sys/kern/module/module.h"

#include "diag_slots.h"
#include "kselftest.h"

static void selftest_run(void) { (void)kselftest_run(); }

struct pm_diag_slots kdebug_import_slots __attribute__((section(".data.kdebug_import_slots")));

#ifdef USB_STAT_DIAG
#include "sys/dev/usb/usb_stat.h"
#endif
#include "sys/kern/kdebug/diag_call.inc"

static i32 diag_call(u32 op, void *buf, u32 size)
{
    struct hw_req *req = buf;
    if (op == HW_OP && req && size >= HW_REQ_BYTES && req->version == HW_VERSION && req->action == 7) {
        if (size != HW_RANGE_REQ_BYTES) return OS32_ERR_INVAL;
        struct hw_range_req *range = buf;
        u32 pa = 0;
        if (req->width != 1 || req->bdf > HW_BDF_MASK || range->bar >= 6 ||
            (req->space != HW_IO && req->space != HW_PHYS) || !range->bytes ||
            req->value || req->status) req->status = HW_ARG;
        else req->status = kdebug_import_slots.bar(req->bdf, range->bar, req->space,
            req->addr, range->offset, range->bytes, &pa);
        req->value = req->status == HW_OK ? pa : 0;
        return 0;
    }
    return diag_common_call(op, buf, size, 0);
}

const struct kdebug_ops kdebug_ops = {
    .version = KDEBUG_OPS_VERSION, .selftest_run = selftest_run, .dbg_call = diag_call
};

int kdebug_init(struct kdebug_ops *candidate)
{
    for (u32 i = 0; i < sizeof(*candidate); i++)
        ((u8 *)candidate)[i] = ((const u8 *)&kdebug_ops)[i];
    return 0;
}
