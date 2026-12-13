#include "device_reservation.h"
#include "device_reservation.h"
#include "../fm_control/check.h"

int main(void)
{
    check(DEVRES_MAX_DEVICE_RES == 6U, "devres:set capacity");
    check(DEVRES_OK == 0 && DEVRES_E_INVAL == -1 && DEVRES_E_CTX == -2 &&
          DEVRES_E_UNVERIFIED == -3 && DEVRES_E_CHANGED == -4 &&
          DEVRES_E_CAPACITY == -5 && DEVRES_E_STATE == -8, "devres:result codes");
    check(DEVRES_E_CONFLICT == -6, "devres:conflict code");

    check(DEVRES_DEVICE_PCI(0) == 0x10000U &&
          DEVRES_DEVICE_PCI(0xffff) == 0x1ffffU, "devres:PCI device");
    check(DEVRES_GROUP_PCI(0) == 0x20000U &&
          DEVRES_GROUP_PCI(0xffff) == 0x2ffffU, "devres:PCI group");
    check(DEVRES_GROUP_FIXED == 1U, "devres:fixed group");
    return 0;
}
