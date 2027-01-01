#include "media_int.h"

static int read_at(Mio *f, u64 off, void *dst, u32 n)
{
    OS32_Off64 pos = {off, off >> 32}, actual;
    if (kapi->sys_lseek64(f->fd, &pos, 0, &actual) ||
        MT(MT_READ, kapi->sys_read(f->fd, dst, n)) != (int)n) return OS32_ERR_IO;
    return 0;
}

const u8 *mio_at(Mio *f, u64 off, u32 n)
{
    if (off > f->size || n > f->size - off || n > sizeof(f->buf)) return 0;
    if (off < f->base || off + n > f->base + f->len) {
        u32 len = f->size - off < sizeof(f->buf) ? f->size - off : sizeof(f->buf);
        if (f->pump && sndl_pump()) return NULL;
        f->len = 0;
        if (read_at(f, off, f->buf, len)) return 0;
        f->base = off;
        f->len = len;
    }
    return f->buf + (off - f->base);
}

int mio_copy(Mio *f, u64 off, void *dst, u32 n)
{
    u8 *p = dst;
    if (off > f->size || n > f->size - off) return OS32_ERR_IO;
    if (off >= f->base && off < f->base + f->len) {
        u32 take = f->base + f->len - off;
        if (take > n) take = n;
        memcpy(p, f->buf + (off - f->base), take);
        p += take;
        off += take;
        n -= take;
    }
    while (n) {
        u32 take = n < sizeof(f->buf) ? n : sizeof(f->buf);
        if (read_at(f, off, p, take)) return OS32_ERR_IO;
        p += take;
        off += take;
        n -= take;
        if (n && f->pump && sndl_pump()) return OS32_ERR_IO;
    }
    return 0;
}

u32 mpull_read(MPull *p, void *dst, u32 n)
{
    Mio *f = p->f;
    u32 done = 0;
    while (done < n && p->pos < f->size) {
        u32 take = sizeof(f->buf);
        if (p->pos >= f->base && p->pos < f->base + f->len)
            take = f->base + f->len - p->pos;
        if (take > n - done) take = n - done;
        if (take > f->size - p->pos) take = f->size - p->pos;
        const u8 *src = mio_at(f, p->pos, take);
        if (!src) break;
        memcpy((u8 *)dst + done, src, take);
        p->pos += take;
        done += take;
    }
    return done;
}

int mpull_seek(MPull *p, s64 off, int whence)
{
    u64 base = whence == 0 ? 0 : whence == 1 ? p->pos : p->f->size;
    if (base + off > p->f->size) return -1;
    p->pos = base + off;
    return 0;
}
