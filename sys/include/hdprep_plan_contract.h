#ifndef HDPREP_PLAN_CONTRACT_H
#define HDPREP_PLAN_CONTRACT_H

#include "platform_install_layout.h"

#define HDPREP_MAX_MB           131072UL
#define HDPREP_MIN_MB           8UL
#define HDPREP_SECTORS_PER_MB   2048UL     /* 1MiB / 512B */

#define HDPREP_DRIVE_DEFAULT (-1)
enum {
    HDPREP_E_NO_HDD = -20, HDPREP_E_AMBIGUOUS = -21, HDPREP_E_UNSUPPORTED = -22,
    HDPREP_E_DENIED = -23, HDPREP_E_BUSY = -24, HDPREP_E_IO = -25, HDPREP_E_INVAL = -26
};

/* argc excludes the command name. Outputs are valid on success. */
int hdprep_parse_args(int argc, const char *const argv[], int *requested, unsigned long *mb);

/* 書く範囲を決める。g は hdprep_check_geom を通っていること。 */
int hdprep_plan(const HdprepGeom *g, unsigned long mb, HdprepPlan *out);

#endif
