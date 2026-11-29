#ifndef PLATFORM_HD_DRIVE_H
#define PLATFORM_HD_DRIVE_H

#define HD_DRIVE_UNSUPPORTED (-1)
#define HD_DRIVE_CAN_HDPREP 1u
#define HD_DRIVE_CAN_FORMAT 2u

typedef struct {
    int device_id;
    unsigned capabilities;
} HdDriveTarget;

/* Extended numbers start at 4. Only success (0) supplies a target. */
int platform_hd_drive_lookup(int number, HdDriveTarget *out);

#endif
