#include "cd_int.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

enum { BINARY, MOTOROLA, WAVE, FLAC, EXTERNAL };

typedef struct {
    CdSpan span;
    CD_Track track;
    u32 index0, index1;
    int has0, has1;
} CueTrack;

static int mode(CueTrack *q, const char *name, int type)
{
    static const struct { const char *name; int kind, form, stride; } modes[] = {
        {"AUDIO", CD_AUDIO, CD_S_AUDIO, 2352},
        {"CDG", CD_AUDIO, CD_S_AUDIO, 2448},
        {"MODE1/2048", CD_MODE1, CD_S_2048, 2048},
        {"MODE1/2352", CD_MODE1, CD_S_RAW, 2352},
        {"MODE2/2336", CD_MODE2, CD_S_2336, 2336},
        {"MODE2/2352", CD_MODE2, CD_S_RAW, 2352},
        {"CDI/2352", CD_MODE2, CD_S_RAW, 2352}
    };
    if (!name || (type >= WAVE && strcasecmp(name, "AUDIO"))) return -1;
    for (unsigned i = 0; i < sizeof(modes) / sizeof(*modes); i++) {
        if (strcasecmp(name, modes[i].name)) continue;
        q->track.kind = q->span.mode = modes[i].kind;
        q->span.form = type == FLAC ? CD_S_FLAC : modes[i].form;
        q->span.stride = modes[i].stride;
        q->span.swap = type == MOTOROLA && modes[i].kind == CD_AUDIO;
        return 0;
    }
    return -1;
}

static u32 begin(const CueTrack *q)
{
    return q->has0 ? q->index0 : q->index1;
}

static int external_track(CD *cd, int file, CueTrack *q, int count)
{
    if (count != 1 || !q->has1 || q->index1 || q->track.kind != CD_AUDIO)
        return OS32_ERR_NOSYS;
    cd->ext[q->track.number] = file + 1;
    cd->ext_count++;
    return 0;
}

/* INDEX はファイル内の時刻。区画の幅が変わるのでバイト位置は曲ごとに積む。 */
static int finish(CD *cd, int file, int type, CueTrack *tracks, int count)
{
    if (!count) return OS32_ERR_IO;
    if (type == EXTERNAL) return external_track(cd, file, tracks, count);
    CdFile *f = &cd->file[file];
    u64 off = 0;
    if (type == WAVE) {
        u32 bytes;
        int rc = cd_wave_open(f->name, &off, &bytes);
        if (rc == OS32_ERR_NOSYS) return external_track(cd, file, tracks, count);
        if (rc) return rc;
        if (off + bytes > f->size) return OS32_ERR_IO;
        f->size = off + bytes;  /* 後続のチャンクは音に含めない */
    } else if (type == FLAC) {
        u32 frames;
        int rc = cd_flac_open(cd, file, &frames);
        if (rc == OS32_ERR_NOSYS) return external_track(cd, file, tracks, count);
        if (rc) return rc;
        cd_flac_close(cd);
        f->size = frames;
    }
    for (int i = 0; i < count; i++) {
        CueTrack *q = &tracks[i];
        CD_Track *t = &q->track;
        CdSpan *s = &q->span;
        u32 unit = type == FLAC ? 588 : s->stride;
        u32 first = begin(q);
        if (!q->has1 || first > q->index1) return OS32_ERR_IO;
        if (!i) off += (u64)first * unit;
        if (off >= f->size) return OS32_ERR_IO;
        if (i + 1 < count) {
            u32 next = begin(q + 1);
            if (next <= q->index1) return OS32_ERR_IO;
            s->count = next - first;
        } else {
            u64 rest = f->size - off;
            if (type < WAVE && rest % unit) return OS32_ERR_IO;
            s->count = (rest + unit - 1) / unit;
        }
        u32 recorded = q->index1 - first;
        if (s->count <= recorded) return OS32_ERR_IO;
        s->file = file;
        s->track = t->number;
        s->off = off;
        if (!cd->toc.tracks && t->kind != CD_AUDIO) t->pregap = 0;
        s->lba = cd->toc.leadout + t->pregap;
        /* 1 ファイル内のセッション間は像に収録済み。 */
        if (!i && cd->toc.tracks && cd->toc.sessions != t->session)
            s->lba += cd_session_gap(cd);
        t->pregap += recorded;
        t->start = s->lba + recorded;
        t->length = s->count - recorded;
        if (cd_track_add(cd, t) || cd_span_add(cd, s)) return OS32_ERR_IO;
        off += (u64)s->count * unit;
    }
    return 0;
}

static int parse(CD *cd, const char *path, char *text, CueTrack *tracks)
{
    int file = -1, type = BINARY, count = 0, session = 1, previous = 0;
    char *save;
    for (char *line = strtok_r(text, "\r\n", &save); line;
         line = strtok_r(NULL, "\r\n", &save)) {
        char *cmd = cd_word(&line);
        if (!cmd) continue;
        char *arg = cd_word(&line);
        CueTrack *q = count ? &tracks[count - 1] : NULL;
        if (!strcasecmp(cmd, "REM")) {
            if (arg && !strcasecmp(arg, "SESSION")) {
                int n = cd_number(cd_word(&line), 99);
                if (n < session) return OS32_ERR_IO;
                session = n;
            }
        } else if (!strcasecmp(cmd, "FILE")) {
            /* INDEX 00 から旧ファイルの末尾までは前の曲に含める。 */
            int carry = q && q->has0 && !q->has1;
            if (file >= 0 && count > carry) {
                int rc = finish(cd, file, type, tracks, count - carry);
                if (rc) return rc;
            }
            char *fmt = cd_word(&line);
            if (!arg || !fmt) return OS32_ERR_IO;
            if (!strcasecmp(fmt, "BINARY")) type = BINARY;
            else if (!strcasecmp(fmt, "MOTOROLA")) type = MOTOROLA;
            else if (!strcasecmp(fmt, "WAVE")) type = WAVE;
            else if (!strcasecmp(fmt, "FLAC")) type = FLAC;
            else type = EXTERNAL;
            file = cd_name_add(cd, path, arg);
            if (file < 0) return file;
            count = carry;
            if (carry) {
                q->has0 = 0;
                tracks[0] = *q;
            }
        } else if (!strcasecmp(cmd, "TRACK")) {
            int n = cd_number(arg, 99);
            if (file < 0 || n <= previous) return OS32_ERR_IO;
            previous = n;
            q = &tracks[count++];
            *q = (CueTrack){0};
            q->track.number = n;
            q->track.session = session;
            if (mode(q, cd_word(&line), type)) return OS32_ERR_IO;
        } else if (!strcasecmp(cmd, "INDEX")) {
            int idx = cd_number(arg, 99);
            u32 pos;
            if (!q || idx < 0 || cd_timestamp(cd_word(&line), &pos)) return OS32_ERR_IO;
            if (idx == 0) {
                if (q->has0 || q->has1) return OS32_ERR_IO;
                q->has0 = 1;
                q->index0 = pos;
            } else if (idx == 1) {
                if (q->has1) return OS32_ERR_IO;
                q->has1 = 1;
                q->index1 = pos;
            }
        } else if (!strcasecmp(cmd, "PREGAP")) {
            u32 gap;
            if (!q || cd_timestamp(arg, &gap)) return OS32_ERR_IO;
            q->track.pregap = gap;
        }
    }
    return finish(cd, file, type, tracks, count);
}

int cd_open_cue(CD *cd, const char *path)
{
    u32 len;
    char *text = cd_text_load(path, &len);
    if (!text) return OS32_ERR_IO;
    CueTrack *tracks = malloc(99 * sizeof(*tracks));
    int rc = tracks ? parse(cd, path, text, tracks) : OS32_ERR_IO;
    free(tracks);
    free(text);
    return rc;
}
