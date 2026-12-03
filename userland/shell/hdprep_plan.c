/* Shared size parsing, mount checks and refusal messages for hdprep. */

#include "hdprep_plan.h"

int hdprep_check_mounts(int mount_count, int root_is_hd0)
{
    if (root_is_hd0) return HDPREP_E_ROOT;
    if (mount_count < 0) return HDPREP_E_ARG;
    if (mount_count > 0) return HDPREP_NEED_UMOUNT;
    return HDPREP_OK;
}

int hdprep_parse_mb(const char *s, unsigned long *out_mb)
{
    unsigned long v = 0;
    int n = 0;

    if (!out_mb) return HDPREP_E_ARG;
    if (!s || !*s) {
        *out_mb = HDPREP_DEFAULT_MB;
        return HDPREP_OK;
    }
    while (*s >= '0' && *s <= '9') {
        v = v * 10UL + (unsigned long)(*s - '0');
        if (v > HDPREP_MAX_MB) return HDPREP_E_SIZE;   /* 桁が増える前に止める */
        s++;
        n++;
    }
    if (*s != '\0' || n == 0) return HDPREP_E_SIZE;
    if (v < HDPREP_MIN_MB || v > HDPREP_MAX_MB) return HDPREP_E_SIZE;
    *out_mb = v;
    return HDPREP_OK;
}

static int parse_drive(const char *s)
{
    if (s[0] >= '0' && s[0] <= '3' && !s[1]) return s[0] - '0';
    if (s[0] != 'h' || s[1] != 'd' || s[2] < '1' || s[2] > '9')
        return HDPREP_DRIVE_DEFAULT;
    int drive = 0;
    for (s += 2; *s; ++s) {
        int digit = *s - '0';
        if (digit < 0 || digit > 9 || drive > (2147483647 - digit) / 10)
            return HDPREP_DRIVE_DEFAULT;
        drive = drive * 10 + digit;
    }
    return drive >= 4 ? drive : HDPREP_DRIVE_DEFAULT;
}

int hdprep_parse_args(int argc, const char *const argv[], int *requested, unsigned long *mb)
{
    if (!requested || !mb || argc < 0 || argc > 2) return HDPREP_E_ARG;
    int drive = HDPREP_DRIVE_DEFAULT;
    unsigned long size = HDPREP_DEFAULT_MB;
    if (argc) {
        if (!argv || !argv[0] || !*argv[0]) return HDPREP_E_ARG;
        drive = parse_drive(argv[0]);
        if (argc == 2 && drive == HDPREP_DRIVE_DEFAULT) return HDPREP_E_ARG;
        if (argc == 2 || drive == HDPREP_DRIVE_DEFAULT) {
            const char *word = argv[argc - 1];
            if (!word || !*word || hdprep_parse_mb(word, &size)) return HDPREP_E_SIZE;
        }
    }
    *requested = drive;
    *mb = size;
    return HDPREP_OK;
}

const char *hdprep_reason(int code)
{
    switch (code) {
    case HDPREP_E_NO_HDD:        return "no HDD found";
    case HDPREP_E_AMBIGUOUS:     return "multiple HDDs found; specify a drive";
    case HDPREP_E_UNSUPPORTED:   return "drive not supported";
    case HDPREP_E_DENIED:        return "disk write not allowed (-1)";
    case HDPREP_E_BUSY:          return "device busy or reservation unavailable (-17)";
    case HDPREP_E_INVAL:         return "invalid partition or length";
    case HDPREP_E_IO:            return "I/O error (-1)";
    case HDPREP_OK:              return "ok";
    case HDPREP_NEED_UMOUNT:     return "hd0 is mounted (will umount first)";
    case HDPREP_E_NO_ATA:        return "drive geometry unavailable";
    case HDPREP_E_NO_BIOS:       return "drive geometry unavailable";
    case HDPREP_E_SECLEN:        return "sector size must be 512 bytes";
    case HDPREP_E_ADDR:          return "unsupported addressing mode";
    case HDPREP_E_PT_USED:       return "disk layout is not usable";
    case HDPREP_E_MBR_SIG:       return "disk layout is not usable";
    case HDPREP_E_ROOT:          return "device busy or reservation unavailable (-17)";
    case HDPREP_E_SIZE:          return "size must be 8..256 (MiB)";
    case HDPREP_E_TOO_SMALL:     return "insufficient space";
    case HDPREP_E_CYL:           return "invalid partition or length";
    case HDPREP_E_STILL_MOUNTED: return "device busy or reservation unavailable (-17)";
    case HDPREP_E_NO_TOTAL:      return "drive capacity unavailable";
    default:                     return "bad argument";
    }
}

const char *hdprep_installer_reason(int code)
{
    switch (code) {
    case HDPREP_E_NO_ATA:        return "hd0 does not answer IDENTIFY";
    case HDPREP_E_NO_BIOS:       return "no BIOS geometry (INT 1Bh AH=84h) for DA 80h";
    case HDPREP_E_SECLEN:        return "BIOS sector length (BX) is not 512";
    case HDPREP_E_ADDR:          return "drive has neither LBA nor a current CHS translation";
    case HDPREP_E_PT_USED:       return "LBA 1 has a partition entry (disk is not empty)";
    case HDPREP_E_MBR_SIG:       return "LBA 0 ends with 55AA (disk is not empty)";
    case HDPREP_E_ROOT:          return "hd0 is the root file system";
    case HDPREP_E_TOO_SMALL:     return "disk is too small for the area";
    case HDPREP_E_CYL:           return "end cylinder does not fit in 16 bits";
    case HDPREP_E_STILL_MOUNTED: return "hd0 is still mounted after umount";
    case HDPREP_E_NO_TOTAL:      return "IDENTIFY reports no total sector count";
    default:                 return hdprep_reason(code);
    }
}
