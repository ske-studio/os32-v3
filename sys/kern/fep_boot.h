#ifndef OS32_FEP_BOOT_H
#define OS32_FEP_BOOT_H

#include "module/module_runtime.h"

void fep_boot_user_path_set(const char *path);
void fep_boot_user_rc_set(int rc);

int fep_boot_start(const struct module_handle *sqlite, int *budget);
int fep_boot_rollback(void);
int fep_module_load_after_sql(const struct module_handle *sqlite);
void fep_module_publish(void);
#endif
