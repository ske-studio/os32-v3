#include "e82557_module.h"
#include "e82557.h"

static int e82557_rx_state(void)
{
    int state = e82557_state();
    if (state == E82557_RX_WAIT) return NET_RX_FULL;
    if (state != E82557_RUNNING) return NET_RX_DOWN;
    return e82557_rx_ready() ? NET_RX_READY : NET_RX_STARTING;
}

static const struct E82557Ops ops = {
    .send = e82557_send, .mac = e82557_get_mac,
    .state = e82557_state, .stat = e82557_stat
};

int e82557_module_init(struct NicDriver *out)
{
    *out = (struct NicDriver){
        .name = "82557", .priority = 1,
        .attach = e82557_attach, .tick = e82557_tick, .rx_state = e82557_rx_state,
        .adapter = &net_e82557_adapter, .dev = &ops
    };
    return 0;
}
const struct {
    u32 version;
    int (*initialize)(struct NicDriver *);
} e82557_module_ops = {E82557_MODULE_OPS_VERSION, e82557_module_init};
