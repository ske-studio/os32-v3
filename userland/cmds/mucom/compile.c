#include "../../../lib/mucom88/mucom.h"
#include <unistd.h>

#include <fcntl.h>
#include <string.h>

static int load_bank(const char *path, uint8_t *bank)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    unsigned used = 0;
    while (used < 8192) {
        int count = read(fd, bank + used, 8192 - used);
        if (count <= 0)
            break;
        used += count;
    }
    close(fd);
    return used == 8192;
}

_Noreturn void mucom_abort(void)
{
    _exit(1);
}

int32_t mucom_compile_input(const uint8_t *src, uint32_t len, uint8_t *out,
                            uint32_t cap, mucom_diag diag)
{
    uint8_t zero = 0;
    static uint8_t original[8192], temporary[8192];
    uint8_t path[512 + 4];
    const uint8_t *bank = NULL;
    unsigned n = mucom_voice_filename(src, len, path, 512);
    if (n && load_bank((char *)path, original)) {
        memcpy(path + n, "_tmp", 5);
        bank = load_bank((char *)path, temporary) ? temporary : original;
    }
    int32_t size = mucom_compile_bank(src, len, out, cap, diag, &zero, bank);
    if (size >= 0 && zero) {
        static const char message[] = "mucom: FM voice @0 cannot be used.\n";
        write(2, message, sizeof(message) - 1);
        return MUCOM_INVALID;
    }
    return size;
}
