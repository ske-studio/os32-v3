#include "cd_int.h"
#include <stdlib.h>
#include <string.h>

#define DR_FLAC_IMPLEMENTATION
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_OGG
#define DR_FLAC_NO_CRC
#define DR_FLAC_NO_SIMD
#define DRFLAC_ASSERT(x) ((void)0)
#include "dr_flac.h"

extern KernelAPI *kapi;

typedef struct {
    drflac *decoder;
    int fd;
    u64 size, base, pos;
    u32 used;
    u8 window[32768];
} Flac;

static size_t flac_read(void *user, void *out, size_t bytes)
{
    Flac *f = user;
    size_t done = 0;
    while (done < bytes && f->pos < f->size) {
        if (f->pos == f->base + f->used) {
            int n = kapi->sys_read(f->fd, f->window, sizeof(f->window));
            if (n <= 0) break;
            f->base = f->pos;
            f->used = n;
        }
        size_t offset = f->pos - f->base;
        size_t n = f->used - offset;
        if (n > bytes - done) n = bytes - done;
        memcpy((u8 *)out + done, f->window + offset, n);
        f->pos += n;
        done += n;
    }
    return done;
}

static drflac_bool32 flac_seek(void *user, int offset, drflac_seek_origin origin)
{
    Flac *f = user;
    u64 at = origin == DRFLAC_SEEK_SET ? 0 :
             origin == DRFLAC_SEEK_CUR ? f->pos : f->size;
    at += offset;
    if (at > f->size) return DRFLAC_FALSE;
    /* メタデータの長さ確認で末尾へ往復しても先頭の窓を残す。 */
    if (at != f->size && (at < f->base || at > f->base + f->used)) {
        OS32_Off64 pos = {at, at >> 32}, actual;
        if (kapi->sys_lseek64(f->fd, &pos, 0, &actual)) return DRFLAC_FALSE;
        f->base = at;
        f->used = 0;
    }
    f->pos = at;
    return DRFLAC_TRUE;
}

static drflac_bool32 flac_tell(void *user, drflac_int64 *pos)
{
    Flac *f = user;
    *pos = f->pos;
    return DRFLAC_TRUE;
}

void cd_flac_close(CD *cd)
{
    Flac *f = cd->flac;
    if (!f) return;
    if (f->decoder) drflac_close(f->decoder);
    if (cd->fd >= 0) kapi->sys_close(cd->fd);
    cd->fd = -1;
    cd->flac = NULL;
    free(f);
}

int cd_flac_open(CD *cd, unsigned file, u32 *frames)
{
    Flac *f = calloc(1, sizeof(*f));
    if (!f) return OS32_ERR_IO;
    cd->flac = f;
    cd->fd = f->fd = kapi->sys_open(cd->file[file].name, O_RDONLY);
    int rc = OS32_ERR_IO;
    OS32_Off64 zero = {0}, end;
    if (f->fd < 0 || kapi->sys_lseek64(f->fd, &zero, SEEK_END, &end)) goto fail;
    f->size = f->base = ((u64)end.hi << 32) | end.lo;
    if (!flac_seek(f, 0, DRFLAC_SEEK_SET)) goto fail;
    drflac *d = drflac_open(flac_read, flac_seek, flac_tell, f, NULL);
    f->decoder = d;
    if (!d || !d->totalPCMFrameCount || d->totalPCMFrameCount > 0xffffffffu) goto fail;
    if (d->sampleRate != 44100 || d->bitsPerSample != 16 || d->channels != 2) {
        rc = OS32_ERR_NOSYS;
        goto fail;
    }
    *frames = d->totalPCMFrameCount;
    return 0;
fail:
    cd_flac_close(cd);
    return rc;
}

int cd_flac_read(CD *cd, u32 frame, u32 frames, void *pcm)
{
    Flac *f = cd->flac;
    drflac *d = f->decoder;
    if (frame != d->currentPCMFrame && !drflac_seek_to_pcm_frame(d, frame))
        return OS32_ERR_IO;
    if (drflac_read_pcm_frames_s16(d, frames, pcm) != frames) return OS32_ERR_IO;
#if __BYTE_ORDER__ == __ORDER_BIG_ENDIAN__
    cd_swap_pcm(pcm, frames * 4);
#endif
    return 0;
}
