#include "sys/net/nic.h"
#include "e82557.h"
#include "sys/dev/net/e82557/e82557_module.h"
#include "sys/dev/net/e82557/e82557_regs.h"
#include "os32/os32_kapi_shared.h"

static int nic_result(int rc)
{
    return rc == OS32_ERR_NOSYS ? OS32_ERR_HOSTDOWN : rc;
}

static int nic_tx(const void *frame, u32 len)
{
    return nic_result(e82557_send(frame, len));
}

static int nic_rx(void *frame, u32 cap, u32 *len)
{
    return nic_result(e82557_recv_ready(frame, cap, len));
}


static u32 nic_credit(void)
{
    return e82557_rx_free() * E82557_FRAME_MAX;
}

static const struct NetNicOps nic_ops = {
    nic_tx, nic_rx, e82557_get_mac, 0, nic_credit, e82557_fg_service, 1
};

static int nic_acquire(const struct NetNicOps **out)
{
    if (!out) return OS32_ERR_INVAL;
    int state = e82557_state();
    if (state != E82557_RUNNING && state != E82557_RX_WAIT &&
        state != E82557_RECOVER) {
        return OS32_ERR_NOSYS;
    }
    *out = &nic_ops;
    return 0;
}

static void nic_release(void) { }

const struct NetAdapter net_e82557_adapter = {
    nic_acquire, nic_release
};
