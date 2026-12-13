#ifndef DEVICE_RESERVATION_H
#define DEVICE_RESERVATION_H

#include "types.h"

#define DEVRES_MAX_DEVICE_RES 6U
#define DEVRES_DEVICE_PCI(bdf) (0x10000U | (u32)(u16)(bdf))
#define DEVRES_GROUP_FIXED 1U
#define DEVRES_GROUP_PCI(bdf) (0x20000U | (u32)(u16)(bdf))
enum devres_result {
    DEVRES_OK = 0, DEVRES_E_INVAL = -1, DEVRES_E_CTX = -2,
    DEVRES_E_UNVERIFIED = -3, DEVRES_E_CHANGED = -4,
    DEVRES_E_CAPACITY = -5, DEVRES_E_CONFLICT = -6,
    DEVRES_E_STATE = -8
};

#endif /* DEVICE_RESERVATION_H */
