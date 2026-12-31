#include "cd_int.h"
#include <stdlib.h>
#include <string.h>

/* cdrdao の TRACK と FILE の欄は MAME cdrom.cpp (9ae08f81) を参照。 */
static int frames(char *arg, u32 *value)
{
    if (strchr(arg, ':')) return cd_timestamp(arg, value);
    int n = cd_number(arg, 0x7fffffff);
    if (n < 0) return -1;
    *value = n;
    return 0;
}

static int source(CD *cd, const char *path, CdSpan *s, char *line, int datafile)
{
    char *name = cd_word(&line);
    if (!name || s->count || !s->stride) return -1;
    int file = cd_name_add(cd, path, name);
    if (file < 0) return -1;
    s->file = file;
    s->swap = s->mode == CD_AUDIO;
    char *arg = cd_word(&line);
    if (arg && !strcmp(arg, "SWAP")) {
        s->swap = 0;
        arg = cd_word(&line);
    }
    if (arg && *arg == '#') {
        char *end;
        s->off = strtoul(arg + 1, &end, 10);
        if (end == arg + 1 || *end) return -1;
        arg = cd_word(&line);
    }
    if (!datafile && arg) {
        u32 start;
        if (frames(arg, &start)) return -1;
        s->off += (u64)start * s->stride;
        arg = cd_word(&line);
    }
    if (arg) {
        if (frames(arg, &s->count)) return -1;
    } else {
        u64 size = cd->file[file].size;
        if (size <= s->off || (size - s->off) % s->stride) return -1;
        s->count = (size - s->off) / s->stride;
    }
    return 0;
}

static int append_track(CD *cd, CdSpan s, u32 gap, u32 tail)
{
    /* START は曲頭から数える。像にない無音は、曲の前も後ろ (tail) も LBA の空きで表す。 */
    u32 silence = s.lba - cd->toc.leadout;
    if (gap < silence) return OS32_ERR_IO;
    if (cd_append(cd, s, 1, gap, gap - silence)) return OS32_ERR_IO;
    cd->toc.t[cd->toc.tracks - 1].length += tail;
    cd->toc.leadout += tail;
    return 0;
}

int cd_open_toc(CD *cd, const char *path)
{
    static const struct { const char *name; int mode, stride; } types[] = {
        {"AUDIO", CD_AUDIO, 2352}, {"MODE1", CD_MODE1, 2048},
        {"MODE1_RAW", CD_MODE1, 2352}, {"MODE2", CD_MODE2, 2336},
        {"MODE2_RAW", CD_MODE2, 2352}, {"MODE2_FORM1", CD_MODE2, 2048},
        {"MODE2_FORM_MIX", CD_MODE2, 2336}
    };
    u32 len, gap = 0, tail = 0;
    char *text = cd_text_load(path, &len), *save;
    if (!text) return OS32_ERR_IO;
    int rc = OS32_ERR_IO;
    CdSpan s = {0};
    for (char *line = strtok_r(text, "\r\n", &save); line;
         line = strtok_r(NULL, "\r\n", &save)) {
        char *comment = strstr(line, "//");
        if (comment) *comment = 0;
        char *cmd = cd_word(&line);
        if (!cmd) continue;
        if (!strcmp(cmd, "TRACK")) {
            if (s.track && append_track(cd, s, gap, tail)) goto done;
            s = (CdSpan){.track = cd->toc.tracks + 1, .lba = cd->toc.leadout};
            gap = tail = 0;
            char *kind = cd_word(&line);
            if (!kind) goto done;
            for (unsigned i = 0; i < sizeof(types) / sizeof(*types); i++) {
                if (strcmp(kind, types[i].name)) continue;
                s.mode = types[i].mode;
                s.stride = types[i].stride;
                break;
            }
            if (!s.stride) goto done;
            char *sub = cd_word(&line);
            if (sub) {
                if (strcmp(sub, "RW") && strcmp(sub, "RW_RAW")) goto done;
                s.stride += 96;
            }
        } else if (!strcmp(cmd, "START")) {
            char *at = cd_word(&line);
            if (!at) gap = s.lba - cd->toc.leadout + s.count;
            else if (frames(at, &gap)) goto done;
        } else if (!strcmp(cmd, "FILE") || !strcmp(cmd, "DATAFILE") ||
                   !strcmp(cmd, "AUDIOFILE")) {
            if (source(cd, path, &s, line, !strcmp(cmd, "DATAFILE"))) goto done;
        } else if (!strcmp(cmd, "PREGAP") || !strcmp(cmd, "SILENCE") ||
                   !strcmp(cmd, "ZERO")) {
            char *arg = cd_word(&line);
            while (!strcmp(cmd, "ZERO") && arg && *arg >= 'A' && *arg <= 'Z')
                arg = cd_word(&line);
            u32 n;
            if (!arg || frames(arg, &n)) goto done;
            if (s.count) {
                tail += n;
                continue;
            }
            s.lba += n;
            gap += n;
        }
    }
    rc = append_track(cd, s, gap, tail);
done:
    free(text);
    return rc;
}
