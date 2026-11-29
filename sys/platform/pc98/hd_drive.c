#include "sys/include/platform_hd_drive.h"

int platform_hd_drive_lookup(int number, HdDriveTarget *out)
{
    (void)number;
    (void)out;
    return HD_DRIVE_UNSUPPORTED;
}
