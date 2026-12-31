#include "media_int.h"

static int read_at(Mio *f, u64 off, void *dst, u32 n)
{
    OS32_Off64 pos = {off, off >> 32}, actual;
    if (kapi->sys_lseek64(f->fd, &pos, 0, &actual) ||
        kapi->sys_read(f->fd, dst, n) != (int)n) return OS32_ERR_IO;
    return 0;
}

const u8 *mio_at(Mio *f, u64 off, u32 n)
{
    if (off > f->size || n > f->size - off || n > sizeof(f->buf)) return 0;
    if (off < f->base || off + n > f->base + f->len) {
        u32 len = f->size - off < sizeof(f->buf) ? f->size - off : sizeof(f->buf);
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
        if (n && sndl_pump()) return OS32_ERR_IO;
    }
    return 0;
}
