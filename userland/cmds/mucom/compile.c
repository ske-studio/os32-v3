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

static const uint8_t *source_bank(const uint8_t *src, uint32_t len, const char *voice_file)
{
    const uint8_t *bank = mucom_voice17;
    if (voice_file)
        bank = select_bank(*voice_file ? voice_file : "voice.dat", bank);

    uint8_t path[512];
    if (mucom_voice_filename(src, len, path, sizeof(path)))
        bank = select_bank((char *)path, bank);
    return bank;
}

static int32_t bad_voice(void)
{
    static const char message[] = "mucom: FM voice @0 cannot be used.\n";
    write(2, message, sizeof(message) - 1);
    return MUCOM_INVALID;
}

int32_t mucom_compile_with_voice(const uint8_t *src, uint32_t len, uint8_t *out,
                                 uint32_t cap, mucom_diag diag, const char *voice_file)
{
    uint8_t zero = 0;
    const uint8_t *bank = source_bank(src, len, voice_file);
    int32_t size = mucom_compile_bank(src, len, out, cap, diag, &zero, bank);
    if (size >= 0 && zero)
        return bad_voice();
    return size;
}

int32_t mucom_compile_input(const uint8_t *src, uint32_t len, uint8_t *out,
                            uint32_t cap, mucom_diag diag)
{
    return mucom_compile_with_voice(src, len, out, cap, diag, "voice.dat");
}

static void put16(uint8_t *p, uint16_t v)
{
    p[0] = (uint8_t)v;
    p[1] = (uint8_t)(v >> 8);
}

static void put32(uint8_t *p, uint32_t v)
{
    put16(p, (uint16_t)v);
    put16(p + 2, (uint16_t)(v >> 16));
}

int32_t mucom_compile_mub(const uint8_t *src, uint32_t len, const char *voice_file,
                          uint8_t *tags, uint32_t tag_cap,
                          uint8_t *out, uint32_t cap, mucom_diag diag)
{
    const uint32_t header = 80;
    struct mucom_compile_info info = { .size = sizeof(info), .version = 1 };
    if (!out || !tags || cap < header)
        return MUCOM_INVALID;
    const uint8_t *bank = source_bank(src, len, voice_file);
    int32_t size = mucom_compile_info(src, len, out + header, cap - header, diag, bank,
                                      &info, tags, tag_cap);
    if (size < 0)
        return size;
    for (unsigned i = 0; i < info.voice_count; ++i)
        if (info.voices[i] == 1)
            return bad_voice();
    uint32_t tag_offset = header + (uint32_t)size;
    if (cap > INT32_MAX) cap = INT32_MAX;
    if (info.tag_size > cap - tag_offset)
        return MUCOM_INVALID;
    uint32_t pcm_offset = tag_offset + info.tag_size;
    uint32_t pcm_size = 0;
    memset(out, 0, header);
    memcpy(out, "MUB8", 4);
    put32(out + 4, header);
    put32(out + 8, size);
    put32(out + 12, tag_offset);
    put32(out + 16, info.tag_size);
    if (info.pcm_name[0]) {
        int fd = open((const char *)info.pcm_name, O_RDONLY);
        if (fd < 0) return MUCOM_INVALID;
        uint32_t room = cap - pcm_offset;
        int n = 0;
        while (pcm_size < room && (n = read(fd, out + pcm_offset + pcm_size, room - pcm_size)) > 0)
            pcm_size += (uint32_t)n;
        uint8_t extra;
        if (pcm_size == room) n = read(fd, &extra, 1);
        close(fd);
        if (n != 0) return MUCOM_INVALID;
        put32(out + 20, pcm_offset);
        put32(out + 24, pcm_size);
    }
    put16(out + 28, info.jump_count);
    put16(out + 30, info.jump_line);
    out[34] = 1; /* PC88 */
    out[35] = 2; /* YM2608 */
    put16(out + 36, info.channels);
    put16(out + 38, info.voice_count);
    memcpy(out + 48, info.voices, info.voice_count);
    memcpy(out + tag_offset, tags, info.tag_size);
    return pcm_offset + pcm_size;
}
