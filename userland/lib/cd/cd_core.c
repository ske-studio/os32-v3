#include "cd_int.h"
#include "../../../sys/include/endian_le.h"
#include "../../../sys/include/endian_be.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

extern KernelAPI *kapi;

int cd_name_add(CD *cd, const char *desc, const char *name)
{
    const char *slash = strrchr(desc, '/');
    size_t prefix = slash ? slash + 1 - desc : 0;
    const char *base = strrchr(name, '/');
    if (base) name = base + 1;
    base = strrchr(name, '\\');
    if (base) name = base + 1;
    char *path = malloc(prefix + strlen(name) + 1);
    if (!path) return OS32_ERR_IO;
    memcpy(path, desc, prefix);
    strcpy(path + prefix, name);
    for (u32 i = 0; i < cd->nfile; i++) {
        if (!strcmp(path, cd->file[i].name)) {
            free(path);
            return i;
        }
    }
    OS32_Stat64 st;
    if (kapi->sys_stat64(path, &st, sizeof(st)) < 0) {
        free(path);
        return OS32_ERR_IO;
    }
    CdFile *p = realloc(cd->file, (cd->nfile + 1) * sizeof(*p));
    if (!p) {
        free(path);
        return OS32_ERR_IO;
    }
    cd->file = p;
    p[cd->nfile] = (CdFile){path, ((u64)st.st_size_hi << 32) | st.st_size_lo};
    return cd->nfile++;
}

int cd_span_add(CD *cd, const CdSpan *s)
{
    if (!s->count || s->file >= cd->nfile) return OS32_ERR_IO;
    if (cd->nspan) {
        CdSpan *last = &cd->span[cd->nspan - 1];
        if (s->lba < last->lba + last->count) return OS32_ERR_IO;
    }
    CdSpan *p = realloc(cd->span, (cd->nspan + 1) * sizeof(*p));
    if (!p) return OS32_ERR_IO;
    cd->span = p;
    p[cd->nspan++] = *s;
    return 0;
}

int cd_track_add(CD *cd, const CD_Track *t)
{
    CD_Toc *toc = &cd->toc;
    if (!t->length || toc->tracks >= 99 || t->start < toc->leadout) return OS32_ERR_IO;
    toc->t[toc->tracks++] = *t;
    toc->leadout = t->start + t->length;
    toc->sessions = t->session;
    if (t->kind != CD_AUDIO) toc->data_end = toc->leadout;
    return 0;
}

void cd_close(CD *cd)
{
    if (!cd) return;
    cd_flac_close(cd);
    if (cd->fd >= 0) kapi->sys_close(cd->fd);
    for (u32 i = 0; i < cd->nfile; i++) free(cd->file[i].name);
    free(cd->file);
    free(cd->span);
    free(cd);
}

const char *cd_track_path(CD *cd, unsigned number)
{
    if (!cd || number > 99 || !cd->ext[number]) return NULL;
    return cd->file[cd->ext[number] - 1].name;
}

int cd_toc(CD *cd, CD_Toc *toc)
{
    if (!cd || !toc) return OS32_ERR_INVAL;
    *toc = cd->toc;
    return 0;
}

int cd_open_bare(CD *cd, const char *path)
{
    static const u8 sync[12] = {0,255,255,255,255,255,255,255,255,255,255,0};
    if (cd_name_add(cd, path, path) < 0) return OS32_ERR_IO;
    u64 size = cd->file[0].size;
    if (size < 2048) return OS32_ERR_IO;
    cd->fd = kapi->sys_open(path, O_RDONLY | KAPI_O_LARGEFILE);
    if (cd->fd < 0) return OS32_ERR_IO;
    cd->cur = 0;
    u8 head[2460];
    int n = size < sizeof(head) ? size : sizeof(head);
    if (kapi->sys_read(cd->fd, head, n) != n) return OS32_ERR_IO;
    CdSpan s = {.stride = 2048, .form = CD_S_2048, .mode = CD_MODE1, .track = 1};
    if (!memcmp(head, sync, 12)) {
        for (int step = 2352; step <= 2448; step += 96) {
            if (n >= step + 12 && !memcmp(head + step, sync, 12)) {
                s.stride = step;
                s.form = CD_S_RAW;
                if (head[15] == 2) s.mode = CD_MODE2;
                break;
            }
        }
    }
    if (size % s.stride) return OS32_ERR_IO;
    s.count = size / s.stride;
    CD_Track t = {1, 1, s.mode, 0, 0, s.count, 0};
    if (cd_track_add(cd, &t)) return OS32_ERR_IO;
    return cd_span_add(cd, &s);
}

int cd_open(const char *path, CD **out)
{
    static const struct {
        const char *ext;
        int (*open)(CD *, const char *);
    } formats[] = {
        {".cue", cd_open_cue}, {".toc", cd_open_toc}, {".ccd", cd_open_ccd},
        {".mds", cd_open_mds}, {".nrg", cd_open_nrg}, {".cdi", cd_open_cdi},
        {".gdi", cd_open_gdi}, {NULL, cd_open_bare}
    };
    if (!path || !*path || !out) return OS32_ERR_INVAL;
    *out = NULL;
    CD *cd = calloc(1, sizeof(*cd));
    if (!cd) return OS32_ERR_IO;
    cd->cur = cd->fd = -1;
    const char *ext = strrchr(path, '.');
    unsigned i = 0;
    while (formats[i].ext && (!ext || strcasecmp(ext, formats[i].ext))) i++;
    int rc = formats[i].open(cd, path);
    if (rc || (!cd->toc.tracks && !cd->ext_count)) {
        cd_close(cd);
        return rc ? rc : OS32_ERR_IO;
    }
    *out = cd;
    return 0;
}

/* 最後にデータを含むセッションの先頭。 */
static u32 session_start(const CD_Toc *toc)
{
    u32 start = 0, data = 0;
    for (u32 i = 0; i < toc->tracks; i++) {
        const CD_Track *t = &toc->t[i];
        if (!i || t->session != t[-1].session) start = t->start;
        if (t->kind != CD_AUDIO) data = start;
    }
    return data;
}

/* 読みと接続で同じ境界を使う。穴のときも次の境界まで一括で進める。 */
static CdSpan *range(CD *cd, u32 *x, u32 *n, u32 session)
{
    if (session && *x == 16) {
        *x += session;
        *n = 1;
    } else if (session && *x < 16 && *n > 16 - *x) {
        *n = 16 - *x;
    }
    for (u32 i = 0; i < cd->nspan; i++) {
        CdSpan *s = &cd->span[i];
        if (*x < s->lba) {
            if (*n > s->lba - *x) *n = s->lba - *x;
            break;
        }
        u32 end = s->lba + s->count;
        if (*x < end) {
            if (*n > end - *x) *n = end - *x;
            return s;
        }
    }
    return NULL;
}

static u64 position(const CdSpan *s, u32 x, int data)
{
    u64 off = s->off + (u64)(x - s->lba) * s->stride;
    if (data && s->form == CD_S_RAW) off += s->mode == CD_MODE2 ? 24 : 16;
    if (data && s->form == CD_S_2336) off += 8;
    return off;
}

void cd_swap_pcm(u8 *p, u32 bytes)
{
    while (bytes) {
        unsigned int v;
        __builtin_memcpy(&v, p, 4);
        v = ((v & 0xff00ff) << 8) | ((v >> 8) & 0xff00ff);
        __builtin_memcpy(p, &v, 4);
        p += 4;
        bytes -= 4;
    }
}

static int read_disc(CD *cd, u32 lba, u32 left, u8 *dst, int data)
{
    if (!cd || !dst || !left || left > 0x7fffffff / (data ? 2048 : 2352) ||
        lba >= cd->toc.leadout ||
        left > cd->toc.leadout - lba) return OS32_ERR_INVAL;
    u32 width = data ? 2048 : 2352;
    u32 session = data ? session_start(&cd->toc) : 0;
    while (left) {
        u32 x = lba, n = left;
        CdSpan *s = range(cd, &x, &n, session);
        if (!s || (data && s->mode == CD_AUDIO)) {
            memset(dst, 0, n * width);
        } else if (!data && (s->form == CD_S_2048 || s->form == CD_S_2336)) {
            return OS32_ERR_NOSYS;
        } else if (s->form == CD_S_FLAC) {
            u32 frame = s->off + (x - s->lba) * 588;
            if (cd->cur != s->file) {
                cd_flac_close(cd);
                if (cd->fd >= 0) kapi->sys_close(cd->fd);
                cd->fd = cd->cur = -1;
                u32 frames;
                int rc = cd_flac_open(cd, s->file, &frames);
                if (rc) return rc;
                cd->cur = s->file;
            }
            u32 frames = n * 588;
            u32 avail = cd->file[s->file].size - frame;
            if (frames > avail) {
                memset(dst + avail * 4, 0, (frames - avail) * 4);
                frames = avail;
            }
            int rc = cd_flac_read(cd, frame, frames, dst);
            if (rc) return rc;
        } else {
            CdFile *file = &cd->file[s->file];
            if (cd->cur != s->file) {
                cd_flac_close(cd);
                if (cd->fd >= 0) kapi->sys_close(cd->fd);
                cd->cur = -1;
                cd->fd = kapi->sys_open(file->name, O_RDONLY | KAPI_O_LARGEFILE);
                if (cd->fd < 0) return OS32_ERR_IO;
                cd->cur = s->file;
            }
            u32 fit = 1 + (left - 1) * width / s->stride;
            if (n > fit) n = fit;
            u64 off = position(s, x, data);
            OS32_Off64 pos = {off, off >> 32}, actual;
            u32 bytes = (n - 1) * s->stride + width;
            if (off + bytes > file->size) {
                if (s->form != CD_S_AUDIO || off >= file->size) return OS32_ERR_IO;
                u32 avail = file->size - off;
                memset(dst + avail, 0, bytes - avail);
                bytes = avail;
            }
            if (kapi->sys_lseek64(cd->fd, &pos, 0, &actual) ||
                kapi->sys_read(cd->fd, dst, bytes) != (int)bytes) return OS32_ERR_IO;
            if (s->stride != width)
                for (u32 i = 1; i < n; i++)
                    memmove(dst + i * width, dst + i * s->stride, width);
            if (s->swap && !data) cd_swap_pcm(dst, n * width);
        }
        dst += n * width;
        lba += n;
        left -= n;
    }
    return 0;
}

int cd_read_raw(CD *cd, unsigned long lba, unsigned long count, void *buf)
{
    return read_disc(cd, lba, count, buf, 0);
}

int cd_read_data(CD *cd, unsigned long lba, unsigned long count, void *buf)
{
    return read_disc(cd, lba, count, buf, 1);
}

int cd_data_map(CD *cd, char *path, unsigned long cap, OS32_LoopCdMap *map)
{
    if (!cd || !path || !map) return OS32_ERR_INVAL;
    u32 session = session_start(&cd->toc);
    int file = -1;
    u64 next = 0;
    map->n = 0;
    for (u32 lba = 0; lba < cd->toc.data_end;) {
        u32 x = lba, n = cd->toc.data_end - lba;
        CdSpan *s = range(cd, &x, &n, session);
        if (s && s->mode != CD_AUDIO) {
            if (file >= 0 && file != s->file) return OS32_ERR_NOSYS;
            file = s->file;
            u64 off = position(s, x, 1);
            OS32_LoopCdExtent *p = map->e + map->n;
            if (map->n && next == off && p[-1].stride == s->stride &&
                p[-1].lba + p[-1].count == lba) {
                p[-1].count += n;
            } else {
                if (map->n == 8) return OS32_ERR_NOSYS;
                *p = (OS32_LoopCdExtent){lba, n, {off, off >> 32}, s->stride};
                map->n++;
            }
            next = off + (u64)n * s->stride;
        }
        lba += n;
    }
    if (file < 0) return OS32_ERR_IO;
    if (strlen(cd->file[file].name) >= cap) return OS32_ERR_NAMETOOLONG;
    strcpy(path, cd->file[file].name);
    return 0;
}

int cd_companion(CD *cd, const char *path, const char *ext)
{
    char *name = malloc(strlen(path) + 1);
    if (!name) return OS32_ERR_IO;
    strcpy(name, path);
    char *suffix = strrchr(name, '.');
    if (suffix[1] >= 'A' && suffix[1] <= 'Z')
        ext = !strcmp(ext, ".img") ? ".IMG" : ".MDF";
    strcpy(suffix, ext);
    int file = cd_name_add(cd, path, name);
    free(name);
    return file;
}

u32 cd_session_gap(const CD *cd)
{
    return cd->toc.sessions == 1 ? 11400 : 6900;
}

/* s は像に収録された範囲。gap のうち recorded だけがこの範囲の先頭にある。 */
int cd_append(CD *cd, CdSpan s, int session, u32 gap, u32 recorded)
{
    if (!s.track || s.track > 99 || session < 1 || session > 99 ||
        (cd->toc.tracks && s.track <= cd->toc.t[cd->toc.tracks - 1].number) ||
        session < (int)cd->toc.sessions || recorded > gap || recorded >= s.count ||
        s.file >= cd->nfile || s.off + (u64)s.count * s.stride > cd->file[s.file].size)
        return OS32_ERR_IO;
    if ((s.stride == 2048 || s.stride == 2144) && s.mode != CD_AUDIO) s.form = CD_S_2048;
    else if ((s.stride == 2336 || s.stride == 2432) && s.mode == CD_MODE2) s.form = CD_S_2336;
    else if (s.stride == 2352 || s.stride == 2368 || s.stride == 2448)
        s.form = s.mode == CD_AUDIO ? CD_S_AUDIO : CD_S_RAW;
    else return OS32_ERR_IO;
    CD_Track t = {s.track, session, s.mode, 0, s.lba + recorded, s.count - recorded, gap};
    if (cd_track_add(cd, &t)) return OS32_ERR_IO;
    return cd_span_add(cd, &s);
}

/* MDS は全体、CDI・NRG は末尾で位置を確かめてから記述全体を読む。 */
u8 *cd_descriptor(const char *path, u64 size, int footer, u64 *start, u32 *len)
{
    int fd = kapi->sys_open(path, O_RDONLY | KAPI_O_LARGEFILE);
    if (fd < 0) return NULL;
    u8 tail[12], *buf = NULL;
    OS32_Off64 actual;
    *start = 0;
    if (footer) {
        u64 pos = size - footer;
        OS32_Off64 at = {pos, pos >> 32};
        if (size < (unsigned)footer || kapi->sys_lseek64(fd, &at, 0, &actual) ||
            kapi->sys_read(fd, tail, footer) != footer) goto done;
        if (footer == 4) *start = size - le32_rd(tail);
        else if (!memcmp(tail, "NER5", 4))
            *start = ((u64)be32(tail + 4) << 32) | be32(tail + 8);
        else if (!memcmp(tail + 4, "NERO", 4)) {
            *start = be32(tail + 8);
            footer = 8;
        } else goto done;
        size -= footer;
        at = (OS32_Off64){*start, *start >> 32};
        if (*start >= size || kapi->sys_lseek64(fd, &at, 0, &actual)) goto done;
    }
    if (!size || size - *start > 0x7fffffff) goto done;
    *len = size - *start;
    buf = malloc(*len);
    if (buf && kapi->sys_read(fd, buf, *len) != (int)*len) {
        free(buf);
        buf = NULL;
    }
done:
    kapi->sys_close(fd);
    return buf;
}
