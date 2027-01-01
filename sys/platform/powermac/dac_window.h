#ifndef PM_DAC_WINDOW_H
#define PM_DAC_WINDOW_H
#include "pci_capture.h"

int pm_pci_translate(const struct pm_pci_capture *c, int bridge, unsigned space,
                     unsigned long long base, unsigned long long bytes, u32 *pa);
const struct pm_of_assignment *pm_pci_window(const struct pm_pci_capture *c,
    int function, unsigned reg, unsigned space, u32 *pa, u32 *bytes);
int pm_dac_window(const struct pm_pci_capture *c, int node, u32 *pa);
#endif
