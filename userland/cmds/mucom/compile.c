#include "compile.h"
#include "msg/os32_msg.h"
#include "msg_mucom.h"
#include <unistd.h>

#include <fcntl.h>
#include <string.h>

/* Reset loads bin_17/bin_voice.h before the CLI selects external files. */
__asm__(".pushsection .rodata\n"
        ".type mucom_voice17,@object\n"
        "mucom_voice17: .incbin \"userland/cmds/mucom/voice17.dat\"\n"
        ".size mucom_voice17,.-mucom_voice17\n"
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

#ifdef MUCOM_COMMAND
    if (voice_file && !strcmp(voice_file, "voice.dat") && bank == mucom_voice17)
        bank = select_bank("/sys/share/mucom88/voice.dat", bank);
#endif
    uint8_t path[512];
    if (mucom_voice_filename(src, len, path, sizeof(path)))
        bank = select_bank((char *)path, bank);
    return bank;
}

static int stderr_tty;
static int stdout_tty;

const char *mucom_stderr(unsigned long id, const char *en)
{
    return stderr_tty ? os32_msg(id, en) : en;
}

static int32_t bad_voice(void)
{
    const char *message = mucom_stderr(M_VOICE);
    write(2, message, strlen(message));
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

typedef uint8_t *(*pcm_reserve)(uint8_t *, uint32_t, int, uint32_t *);

static int32_t compile_buffer(const uint8_t *src, uint32_t len, const char *voice_file,
                          uint8_t *tags, uint32_t tag_cap,
                          uint8_t **buffer, uint32_t cap, mucom_diag diag, pcm_reserve reserve)
{
    uint8_t *out = *buffer;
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
#ifdef MUCOM_COMMAND
        if (fd < 0 && !strcmp((const char *)info.pcm_name, "mucompcm.bin"))
            fd = open("/sys/share/mucom88/mucompcm.bin", O_RDONLY);
#endif
        if (fd < 0) {
            const char *prefix = mucom_stderr(M_PCM);
            write(2, prefix, strlen(prefix));
            write(2, info.pcm_name, strlen((char *)info.pcm_name));
            write(2, "\n", 1);
            return MUCOM_INVALID;
        }
        if (reserve) {
            out = reserve(out, pcm_offset, fd, &cap);
            if (!out) { close(fd); return MUCOM_INVALID; }
            *buffer = out;
        }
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

int32_t mucom_compile_mub(const uint8_t *src, uint32_t len, const char *voice_file,
                          uint8_t *tags, uint32_t tag_cap,
                          uint8_t *out, uint32_t cap, mucom_diag diag)
{
    return compile_buffer(src, len, voice_file, tags, tag_cap, &out, cap, diag, NULL);
}

#ifdef MUCOM_COMMAND
#include <stdlib.h>
#include <stdio.h>
#include <sys/stat.h>
#undef st_atime
#undef st_mtime
#undef st_ctime
#include "os32api.h"

void mucom_bind(KernelAPI *api)
{
    stdout_tty = api->sys_isatty(1);
    stderr_tty = api->sys_isatty(2);
    if (stdout_tty || stderr_tty)
        os32_msg_bind("app:mucom", api->mem_alloc, MSG_MUCOM_BUF_BYTES);
}

const char *mucom_stdout(unsigned long id, const char *en)
{
    return stdout_tty ? os32_msg(id, en) : en;
}

static uint8_t *reserve_pcm(uint8_t *out, uint32_t offset, int fd, uint32_t *cap)
{
    struct stat st;
    if (fstat(fd, &st) || st.st_size < 0 || (uint64_t)st.st_size > INT32_MAX - offset)
        return NULL;
    *cap = offset + (uint32_t)st.st_size;
    return realloc(out, *cap);
}

static int transfer(int fd, uint8_t *buf, uint32_t size, int saving)
{
    while (size) {
        int n = saving ? write(fd, buf, size) : read(fd, buf, size);
        if (n <= 0) return -1;
        size -= n;
        buf += n;
    }
    return 0;
}

static const char *diagnostic_path;

static void compile_error(int32_t code, uint32_t line, uint32_t byte)
{
    (void)code;
    printf("mucom: %s:%lu:%lu: %s", diagnostic_path,
           (unsigned long)line, (unsigned long)byte, mucom_stdout(M_INPUT));
}

int mucom_load_song(const char *path, int binary, KernelAPI *api, uint8_t **song, uint32_t *length)
{
    struct stat st;
    int fd = open(path, O_RDONLY);
    if (fd < 0) { printf(mucom_stdout(M_OPEN), path); return 1; }
    int rc = 1;
    uint8_t *source = NULL, *out = NULL, *tags = NULL;
    if (fstat(fd, &st) || st.st_size <= 0 || st.st_size > (INT32_MAX - 65743) / 2)
        goto done;
    uint32_t len = st.st_size, tag_cap = 2 * len + 128, cap = tag_cap + 65535 + 80;
    source = malloc(len);
    if (binary) {
        if (!source || transfer(fd, source, len, 0)) goto done;
        *song = source;
        *length = len;
        source = NULL;
        rc = 0;
        goto done;
    }
    tags = malloc(tag_cap);
    out = malloc(cap);
    if (!source || !tags || !out || transfer(fd, source, len, 0)) goto done;
    close(fd);
    fd = -1;
    char saved[OS32_MAX_PATH], directory[OS32_MAX_PATH];
    const char *slash = strrchr(path, '/');
    if (slash) {
        size_t prefix = slash - path + 1;
        const char *cwd = api->sys_getcwd();
        if (!cwd || strlen(cwd) >= sizeof(saved) || prefix >= sizeof(directory)) goto done;
        strcpy(saved, cwd);
        memcpy(directory, path, prefix);
        directory[prefix] = 0;
        if (api->sys_chdir(directory)) goto done;
    }
    diagnostic_path = path;
    int32_t size = compile_buffer(source, len, "voice.dat", tags, tag_cap,
                                  &out, cap, compile_error, reserve_pcm);
    if (slash && api->sys_chdir(saved)) goto done;
    if (size < 0) goto done;
    *song = out;
    *length = size;
    out = NULL;
    rc = 0;
done:
    if (fd >= 0) close(fd);
    free(out);
    free(tags);
    free(source);
    return rc;
}

#ifndef MUCOM_PLAYER
static int play_child(const char *path, KernelAPI *api)
{
    char command[2 * OS32_MAX_PATH + 32] = "/bin/mucomplay.bin \"";
    OS32_Stat entry;
    if (api->sys_stat("/sys/lib/libos32snd.shlib", &entry) < 0) {
        const char *msg = mucom_stderr(M_NO_SOUND);
        write(2, msg, strlen(msg));
        return 1;
    }
    size_t used = strlen(command);
    while (*path) {
        if (used + 4 > sizeof(command)) return 1;
        if (*path == '"' || *path == '\\') command[used++] = '\\';
        command[used++] = *path++;
    }
    command[used++] = '"';
    command[used] = 0;
    /* CUI rejects launch_req with INVAL. A GUI command over the request
     * limit is also rejected by exec_run (no nested GUI execution). */
    int token = api->launch_req(command);
    if (token != OS32_ERR_INVAL) {
        int rc = token;
        while (token > 0) {
            i32 status = 0;
            api->sys_yield();
            rc = api->launch_poll(token, &status);
            if (rc < 0) break;
            if ((status & 0xF00) == LAUNCH_ST_DONE) return 0;
            if ((status & 0xF00) == LAUNCH_ST_FAILED) {
                rc = -(status & 0xFF);
                break;
            }
        }
        const char *msg = rc == OS32_ERR_FULL ? mucom_stderr(M_SLOTS_FULL)
                                               : mucom_stderr(M_LAUNCH);
        write(2, msg, strlen(msg));
        return 1;
    }
    int kind = EXEC_KIND_NONE, code;
    api->exec_run(command);
    if (!api->exec_last_result(&kind, &code)) {
        if (kind == EXEC_KIND_EXITED) return code;
        // Match the shell's status for an interrupted or faulted foreground job.
        if (kind == EXEC_KIND_ABORTED) return 130;
        if (kind == EXEC_KIND_FAULT) {
            const char *msg = mucom_stderr(M_FAULT);
            write(2, msg, strlen(msg));
            return 139;
        }
    }
    const char *msg = mucom_stderr(M_LAUNCH);
    write(2, msg, strlen(msg));
    return 1;
}

int main(int argc, char **argv, KernelAPI *api)
{
    mucom_bind(api);
    if (argc == 3 && !strcmp(argv[1], "play")) return play_child(argv[2], api);
    if (argc != 5 || strcmp(argv[1], "compile") || strcmp(argv[3], "-o")) {
        static const char usage[] = "mucom compile file.muc -o file.mub\nmucom play file.muc|file.mub\n";
        write(2, usage, sizeof(usage)-1);
        return 1;
    }
    uint8_t *out;
    uint32_t size;
    if (mucom_load_song(argv[2], 0, api, &out, &size)) return 1;
    int rc = 1;
    int fd = open(argv[4], O_WRONLY | O_CREAT | O_TRUNC, 0666);
    if (fd >= 0) {
        rc = transfer(fd, out, size, 1) != 0;
        if (close(fd)) rc = 1;
        if (rc) api->sys_unlink(argv[4]);
    }
    if (rc) printf(mucom_stdout(M_SAVE), argv[4]);
    free(out);
    return rc;
}
#endif
#endif
