#include "userland/cmds/mucom/compile.h"
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <stdlib.h>
#include <sys/stat.h>
#undef st_atime
#undef st_mtime
#undef st_ctime
#include "os32api.h"

int main(int, char **, KernelAPI *);
#define OFFSET(field) offsetof(struct mucom_event, field)
__attribute__((section(".mucom_c"), used))
const uint8_t layout[] = {sizeof(struct mucom_event), _Alignof(struct mucom_event),
    OFFSET(tick), OFFSET(cursor), OFFSET(bank), OFFSET(reg), OFFSET(value), OFFSET(reserved),
    sizeof(struct mucom_pcm_voice), _Alignof(struct mucom_pcm_voice),
    offsetof(struct mucom_pcm_voice, start), offsetof(struct mucom_pcm_voice, end),
    offsetof(struct mucom_pcm_voice, volume)};

#define INFO(field) offsetof(struct mucom_compile_info, field)
__attribute__((section(".mucom_info_c"), used))
const uint16_t info_layout[] = {sizeof(struct mucom_compile_info), _Alignof(struct mucom_compile_info),
    INFO(size), INFO(version), INFO(jump_count), INFO(jump_line), INFO(channels), INFO(voice_count),
    INFO(voices), INFO(tag_size), INFO(pcm_name)};

__asm__(".pushsection .rodata\nmetadata_mub: .incbin \"tests/support/fixtures/mucom88/metadata.mub\"\n.popsection");
extern const uint8_t metadata_mub[288];

extern int32_t mucom_play_empty(void *, uint32_t);
static int diagnosed;
static void diagnostic(int32_t code, uint32_t line, uint32_t byte)
{
    diagnosed = code == MUCOM_INVALID && line == 1 && byte == 1;
}

static const uint8_t outside[] = "A c\r\n10'E  @16c\r\n";
static char cli_error[128];
static size_t cli_used;
static int running_cli;

// One command invocation without PCM. Its three allocations live until exit.
static _Alignas(16) uint8_t heap[68 * 1024];
static size_t allocated;
void *malloc(size_t size)
{
    size_t start = (allocated + 15) & ~(size_t)15;
    if (size > sizeof(heap) - start)
        return NULL;
    allocated = start + size;
    return heap + start;
}
void free(void *p) { (void)p; }
void *realloc(void *p, size_t size) { (void)p; (void)size; return NULL; }

int fstat(int fd, struct stat *st)
{
    if (fd != 5)
        return -1;
    st->st_size = sizeof(outside) - 1;
    return 0;
}

static unsigned voice_errors;
__typeof__(write(2, NULL, 0)) write(int fd, const void *buf, size_t len)
{
    static const char expected[] = "mucom: FM voice @0 cannot be used.\n";
    if (running_cli) {
        if (fd != 2 || len >= sizeof(cli_error) - cli_used)
            return -1;
        memcpy(cli_error + cli_used, buf, len);
        cli_used += len;
        return len;
    }
    const char *message = buf;
    if (fd != 2 || len != sizeof(expected) - 1)
        return -1;
    for (size_t i = 0; i < len; ++i)
        if (message[i] != expected[i])
            return -1;
    ++voice_errors;
    return len;
}

/* In-memory filesystem for the freestanding CPUs. Read in short chunks. */
__asm__(".pushsection .rodata\n"
        "fixture_bank: .incbin \"lib/mucom88/voice.dat\"\n"
        "internal17: .incbin \"tests/support/fixtures/mucom88/internal17.data\"\n"
        "standard: .incbin \"tests/support/fixtures/mucom88/standard.data\"\n"
        "alternate: .incbin \"tests/support/fixtures/mucom88/alternate.data\"\n.popsection");
extern const uint8_t fixture_bank[8192], standard[94], alternate[94], internal17[94];
static unsigned position;
static int temporary, tagged, default_missing;
static unsigned bank_size = 8192;
static int same_path(const char *a, const char *b)
{
    while (*a && *a == *b) { ++a; ++b; }
    return *a == *b;
}

int open(const char *path, int flags, ...)
{
    (void)flags;
    position = 0;
    if (running_cli && same_path(path, "score.muc"))
        return 5;
    if (same_path(path, "voice.dat"))
        return default_missing ? -1 : 3;
    if (tagged && same_path(path, "named.dat"))
        return 3;
    if (same_path(path, "trail.dat\201\r") || same_path(path, "alternate.dat") || (temporary && same_path(path, "voice.dat_tmp")))
        return 4;
    return -1;
}

__typeof__(read(0, NULL, 0)) read(int fd, void *buffer, size_t len)
{
    unsigned count = len > 31 ? 31 : len;
    if (fd == 5) {
        if (count > sizeof(outside) - 1 - position)
            count = sizeof(outside) - 1 - position;
        memcpy(buffer, outside + position, count);
        position += count;
        return count;
    }
    if (count > bank_size - position) count = bank_size - position;
    memcpy(buffer, fixture_bank + position, count);
    if (fd == 4 && position <= 33 && 33 < position + count)
        ((uint8_t *)buffer)[33 - position] ^= 1;
    position += count;
    return count;
}

int close(int fd) { (void)fd; return 0; }

static int matches_song(const char *source, const uint8_t *expected)
{
    uint8_t data[128];
    unsigned length = 0;
    while (source[length]) ++length;
    return mucom_compile_input((const uint8_t *)source, length, data, sizeof(data), NULL) == 94
        && memcmp(data, expected, 94) == 0;
}

/* Linux qemu-user exit, only in the freestanding link fixture. */
_Noreturn void _exit(int rc)
{
#ifdef __i386__
    __asm__ volatile("int $0x80" :: "a"(1), "b"(rc));
#else
    register int call __asm__("r0") = 1;
    register int status __asm__("r3") = rc;
    __asm__ volatile("sc" :: "r"(call), "r"(status) : "memory");
#endif
    __builtin_unreachable();
}

/* Link the captured raw DATA into this freestanding probe on both CPUs. */
__asm__(".pushsection .rodata\n"
        "note_data: .incbin \"tests/support/fixtures/mucom88/reference/note.data\"\n"
        ".popsection");
extern const uint8_t note_data[];

void _start(void)
{
    static _Alignas(16) uint8_t state[65536 + 2048];
    if (mucom_state_size() > sizeof(state) || mucom_state_align() > 16 ||
        mucom_play_empty(state, sizeof(state)) != 0 ||
        mucom_stop(state, NULL, 0) != 0 ||
        mucom_compile_input(NULL, 0, NULL, 0, diagnostic) != MUCOM_INVALID || !diagnosed)
        _exit(1);
    uint8_t data[67];
    if (mucom_compile((const uint8_t *)"A c", 3, data, sizeof(data), NULL) != sizeof(data) ||
        data[52] != 24 || data[53] != 0x50)
        _exit(2);
    uint8_t song[128];
    const uint8_t zero[] = "A @0c", wrapped[] = "A @256c", ssg[] = "D @0c";
    if (mucom_compile(zero, sizeof(zero)-1, song, sizeof(song), NULL) <= 0 ||
        mucom_compile(wrapped, sizeof(wrapped)-1, song, sizeof(song), NULL) <= 0 ||
        mucom_compile_input(zero, sizeof(zero)-1, song, sizeof(song), NULL) != MUCOM_INVALID ||
        mucom_compile_input(wrapped, sizeof(wrapped)-1, song, sizeof(song), NULL) != MUCOM_INVALID ||
        mucom_compile_input(ssg, sizeof(ssg)-1, song, sizeof(song), NULL) <= 0 ||
        voice_errors != 2)
        _exit(3);
    if (!matches_song("#voice alternate.dat\nA @1c\n", alternate) ||
        !matches_song("#voice voice.dat\nA @1c\n", standard) ||
        !matches_song("#voice *1{}\n10'#VoIcE\talternate.dat\n#voice missing.dat\nA @1c\n", alternate))
        _exit(4);
    temporary = 1;
    if (!matches_song("#voice voice.dat\nA @1c\n", alternate))
        _exit(5);
    temporary = 0;
    bank_size = 8191;
    if (!matches_song("#voice alternate.dat\nA @1c\n", alternate))
        _exit(6);
    const uint8_t trail[] = "#voice trail.dat\201\0\nA @1c\n";
    if (mucom_compile_input(trail, sizeof(trail)-1, song, sizeof(song), NULL) != 94 ||
        memcmp(song, alternate, 94))
        _exit(7);
    bank_size = 8192;
    for (temporary = 0; temporary <= 1; ++temporary) {
        const uint8_t *preload = temporary ? alternate : standard;
        for (tagged = 0; tagged <= 1; ++tagged) {
            if (!matches_song("A @1c\n", preload) ||
                !matches_song("#voice named.dat\nA @1c\n", tagged ? standard : preload))
                _exit(8);
        }
    }
    temporary = 1;
    default_missing = 1;
    if (!matches_song("A @1c\n", internal17))
        _exit(9);
    default_missing = 0;
    const uint8_t plain[] = "A @1c\n";
    const char *options[] = {NULL, "", "alternate.dat", "missing.dat"};
    const uint8_t *expected[] = {internal17, alternate, alternate, internal17};
    for (unsigned i = 0; i < 4; ++i) {
        if (mucom_compile_with_voice(plain, sizeof(plain)-1, song, sizeof(song),
                                     NULL, options[i]) != 94 || memcmp(song, expected[i], 94))
            _exit(10);
    }

    const uint8_t metadata_src[] = "#title\t \x82\xa0\t\rA @31s2cd\\=2,3\\Jd\r\nB @4c\r\n";
    uint8_t mub[sizeof(metadata_mub)], tags[75];
    temporary = 0;
    if (mucom_compile_mub(metadata_src, sizeof(metadata_src)-1, "", tags, sizeof(tags),
                          mub, sizeof(mub), NULL) != sizeof(mub) || memcmp(mub, metadata_mub, sizeof(mub)))
        _exit(11);
    if (mucom_compile_mub(metadata_src, sizeof(metadata_src)-1, "", tags, sizeof(tags)-1,
                          mub, sizeof(mub), NULL) >= 0)
        _exit(12);
    struct mucom_compile_info info = { .size = sizeof(info)-1, .version = 1 };
    if (mucom_compile_info(plain, sizeof(plain)-1, song, sizeof(song), NULL, NULL, &info, NULL, 0) >= 0)
        _exit(13);
    info.size++;
    info.version++;
    if (mucom_compile_info(plain, sizeof(plain)-1, song, sizeof(song), NULL, NULL, &info, NULL, 0) >= 0)
        _exit(13);

    const uint8_t pcm_src[] = "#pcm named.dat\nK c";
    uint8_t embedded[512], pcm_tags[128];
    tagged = 1;
    bank_size = 65;
    int total = mucom_compile_mub(pcm_src, sizeof(pcm_src)-1, NULL, pcm_tags, sizeof(pcm_tags),
                                  embedded, sizeof(embedded), NULL);
    if (total < 65 || total > (int)sizeof(embedded) || embedded[24] != 65 ||
        embedded[20] + 256 * embedded[21] != total - 65 || memcmp(embedded + total - 65, fixture_bank, 65))
        _exit(14);
    tagged = 0;
    if (mucom_compile_mub(pcm_src, sizeof(pcm_src)-1, NULL, pcm_tags, sizeof(pcm_tags),
                          embedded, sizeof(embedded), NULL) >= 0)
        _exit(15);

    struct mucom_event row;
    if (mucom_init(state, sizeof(state), note_data, 67) != 0)
        _exit(2);
    for (unsigned i = 0; i < 37; i++)
        if (mucom_next(state, 0, &row, 1) != 1 || row.cursor != i || row.tick != 0)
            _exit(3);
    if (mucom_next(state, 1, NULL, 0) != MUCOM_PENDING ||
        mucom_stop(state, NULL, 0) != MUCOM_PENDING)
        _exit(4);
    for (unsigned i = 0; i < 10; i++)
        if (mucom_stop(state, &row, 1) != 1 || row.tick != 0 || row.cursor != 37 + i ||
            row.bank || row.reg != (i < 7 ? 0x28 : i + 1) || row.value != (i < 7 ? i : 0))
            _exit(5);
    if (mucom_stop(state, NULL, 0) != 0)
        _exit(6);
    running_cli = 1;
    char *args[] = {"mucom", "compile", "score.muc", "-o", "score.mub"};
    if (main(5, args, NULL) != 1 ||
        strcmp(cli_error, "mucom: score.muc:2:7: part E: SSG voice must be 0..15\n"))
        _exit(16);
    /* Route the first note to K, selecting the first entry of a caller-owned bank. */
    uint8_t pcm[1024 + 12] = { [0] = 'x', [26] = 17, [27] = 1, [28] = 1, [30] = 8 };
    struct mucom_pcm_voice voices[32];
    if (mucom_pcm_table(pcm, sizeof(pcm), voices) || voices[0].start != 1 ||
        voices[0].end != 3 || voices[0].volume != 273 || voices[31].end ||
        mucom_pcm_table(pcm, sizeof(pcm) - 1, voices) != MUCOM_INVALID || voices[0].end != 3)
        _exit(11);
    uint8_t k_song[72] = {0};
    memcpy(k_song, note_data, 67);
    k_song[46] = 62; /* K start, relative to DATA+5 */
    k_song[50] = 67; /* end */
    memcpy(k_song + 67, (uint8_t[]){0xf0, 1, 1, 0, 0}, 5);
    if (mucom_init(state, sizeof(state), k_song, sizeof(k_song)) || mucom_set_pcm(state, voices))
        _exit(12);
    voices[0].end = 0;
    while (mucom_next(state, 1, &row, 1) == 1)
        if (row.bank == 1 && row.reg == 4)
            _exit(row.value == 3 ? 0 : 13);
    _exit(14);
}
