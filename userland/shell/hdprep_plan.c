/* Shared size parsing, mount checks and refusal messages for hdprep. */

#include "hdprep_plan.h"
#include "sys/include/platform_hd_drive.h"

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


int hdprep_parse_args(int argc, const char *const argv[], int *requested, unsigned long *mb)
{
    if (!requested || !mb || argc < 0 || argc > 2) return HDPREP_E_ARG;
    int drive = HDPREP_DRIVE_DEFAULT;
    unsigned long size = HDPREP_DEFAULT_MB;
    if (argc) {
        if (!argv || !argv[0] || !*argv[0]) return HDPREP_E_ARG;
        drive = hd_drive_number(argv[0]);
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
    case HDPREP_E_SIZE:          return "size must be 8..131072 (MiB)";
    case HDPREP_E_TOO_SMALL:     return "insufficient space";
    case HDPREP_E_CYL:           return "invalid partition or length";
    case HDPREP_E_STILL_MOUNTED: return "device busy or reservation unavailable (-17)";
    case HDPREP_E_NO_TOTAL:      return "drive capacity unavailable";
    default:                     return "bad argument";
    }
}
