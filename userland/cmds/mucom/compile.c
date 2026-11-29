#include "compile.h"
#include <unistd.h>

#include <fcntl.h>
#include <string.h>

/* Reset loads bin_17/bin_voice.h before the CLI selects external files. */
__asm__(".pushsection .rodata\n"
        "mucom_voice17: .incbin \"userland/cmds/mucom/voice17.dat\"\n"
        ".popsection");
extern const uint8_t mucom_voice17[8192];

static int load_bank(const char *path, uint8_t *bank)
{
    int fd = open(path, O_RDONLY);
    if (fd < 0)
        return 0;
    unsigned used = 0;
    int count = 0;
    while (used < 8192) {
        count = read(fd, bank + used, 8192 - used);
        if (count <= 0)
            break;
        used += count;
    }
    close(fd);
    if (count < 0 || used == 0)
        return 0;
    /* LoadAlloc appends NUL. Give its unspecified tail a defined guest value. */
    memset(bank + used, 0, 8192 - used);
    return 1;
}

/* Keep the selected table intact until its replacement has been read. */
static uint8_t banks[2][8192];

static const uint8_t *select_bank(const char *path, const uint8_t *selected)
{
    uint8_t *original = selected == banks[0] ? banks[1] : banks[0];
    if (!load_bank(path, original))
        return selected;

    char temporary[512 + 4];
    size_t length = 0;
    while (length <= sizeof(temporary) - sizeof("_tmp") && path[length])
        ++length;
    if (length > sizeof(temporary) - sizeof("_tmp"))
        return original;
    memcpy(temporary, path, length);
    memcpy(temporary + length, "_tmp", sizeof("_tmp"));
    uint8_t *scratch = original == banks[0] ? banks[1] : banks[0];
    return load_bank(temporary, scratch) ? scratch : original;
}

_Noreturn void mucom_abort(void)
{
    _exit(1);
}

int32_t mucom_compile_with_voice(const uint8_t *src, uint32_t len, uint8_t *out,
                                 uint32_t cap, mucom_diag diag, const char *voice_file)
{
    uint8_t zero = 0;
    const uint8_t *bank = mucom_voice17;
    if (voice_file)
        bank = select_bank(*voice_file ? voice_file : "voice.dat", bank);

    uint8_t path[512];
    if (mucom_voice_filename(src, len, path, sizeof(path)))
        bank = select_bank((char *)path, bank);
    int32_t size = mucom_compile_bank(src, len, out, cap, diag, &zero, bank);
    if (size >= 0 && zero) {
        static const char message[] = "mucom: FM voice @0 cannot be used.\n";
        write(2, message, sizeof(message) - 1);
        return MUCOM_INVALID;
    }
    return size;
}

int32_t mucom_compile_input(const uint8_t *src, uint32_t len, uint8_t *out,
                            uint32_t cap, mucom_diag diag)
{
    return mucom_compile_with_voice(src, len, out, cap, diag, "voice.dat");
}
