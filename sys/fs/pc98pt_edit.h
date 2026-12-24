#ifndef PC98PT_EDIT_H
#define PC98PT_EDIT_H
#include "platform_fdisk.h"
#include "pc98pt.h"

void pc98pt_free_runs(FdiskTable *t, const unsigned char *sector, unsigned reserve);
void pc98pt_type_name(FdiskPart *p, const PC98PartEntry *e);
#endif
