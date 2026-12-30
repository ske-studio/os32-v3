/* newlib の FILE と、両機種の libc.a (lib_a-makebuf.o) の呼出し規約に合わせる。 */
#include <stdio.h>
#include <malloc.h>
#include <reent.h>
#include <sys/stat.h>

#define FILE_WRITE_BYTES (64 * 1024)

int __swhatbuf_r(struct _reent *reent, FILE *fp, size_t *size, int *tty)
{
    struct stat st;
    *tty = 0;
    *size = BUFSIZ;
    if (fp->_file < 0 || _fstat_r(reent, fp->_file, &st) < 0) {
        if (fp->_flags & __SMBF) *size = 64;
        return 0;
    }

    /* 標準出力と標準エラーはファイルへ向けても核でまとめる。 */
    *tty = S_ISCHR(st.st_mode);
    if (fp->_file > 2 && S_ISREG(st.st_mode) &&
        (fp->_flags & (__SWR | __SRW)) == __SWR)
        *size = FILE_WRITE_BYTES;
    return __SNPT;
}

void __smakebuf_r(struct _reent *reent, FILE *fp)
{
    if (!(fp->_flags & __SNBF)) {
        size_t size;
        int tty;
        int flags = __swhatbuf_r(reent, fp, &size, &tty);
        unsigned char *buf = _malloc_r(reent, size);
        if (!buf && size == FILE_WRITE_BYTES) {
            size = BUFSIZ;
            buf = _malloc_r(reent, size);
        }
        if (buf) {
            fp->_flags |= __SMBF | flags;
            fp->_p = fp->_bf._base = buf;
            fp->_bf._size = size;
            if (tty && _isatty_r(reent, fp->_file)) fp->_flags |= __SLBF;
            return;
        }
        if (fp->_flags & __SSTR) return;
        fp->_flags = (fp->_flags & ~__SLBF) | __SNBF;
    }
    fp->_p = fp->_bf._base = fp->_nbuf;
    fp->_bf._size = 1;
}
