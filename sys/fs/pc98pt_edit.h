#ifndef PC98PT_EDIT_H
#define PC98PT_EDIT_H
#include "platform_fdisk.h"
#include "pc98pt.h"

/* bios と limit はシリンダ境界の排他端。 */
int pc98pt_make_ext(PC98PartEntry *e, unsigned long start, unsigned long len,
                    unsigned long heads, unsigned long spt,
                    unsigned long bios, unsigned long limit);

void pc98pt_free_runs(FdiskTable *t, const unsigned char *sector, unsigned reserve);
void pc98pt_type_name(FdiskPart *p, const PC98PartEntry *e);
#endif
