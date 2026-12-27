#ifndef PLATFORM_HD_DRIVE_H
#define PLATFORM_HD_DRIVE_H

/* A partition suffix is canonical decimal, p1 through p63. */
static inline int hd_partition_number(const char *s)
{
    if (*s++ != 'p' || *s < '1' || *s > '9') return -1;
    int n = *s++ - '0';
    if (*s >= '0' && *s <= '9') n = n * 10 + *s++ - '0';
    return !*s && n <= 63 ? n : -1;
}

static inline int hd_drive_number(const char *s)
{
    if (s[0] >= '0' && s[0] <= '3' && !s[1]) return s[0] - '0';
    if (s[0] != 'h' || s[1] != 'd' || s[2] < '1' || s[2] > '9')
        return -1;
    int drive = 0;
    for (s += 2; *s; ++s) {
        int digit = *s - '0';
        if (digit < 0 || digit > 9 || drive > (2147483647 - digit) / 10)
            return -1;
        drive = drive * 10 + digit;
    }
    return drive >= 4 ? drive : -1;
}

#endif
