#ifndef LANBENCH_SESSION_H
#define LANBENCH_SESSION_H

#include "os32api.h"

int lanbench_start(KernelAPI *api, const char *args);
void lanbench_step(void);
int lanbench_report(char *buf, unsigned cap);
int lanbench_active(void);
void lanbench_cancel(void);

#endif
