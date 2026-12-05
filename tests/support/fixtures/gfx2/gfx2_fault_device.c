/* Connect the product GeForce entry points to the host device callbacks. */
#include "sys/dev/video/geforce/gf_v2_ops.c"

void fault_device_ops(GfxBackendV2 *ops)
{
    ops->check = check;
    ops->readback = readback;
    ops->emit = emit;
    ops->kick = kick;
}
