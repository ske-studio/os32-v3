#include "compat.h"
#include "fsck_msg.h"
#include "lib/fsck_ext2fs/fsutil.h"

void (*ckfinish)(int);
volatile sig_atomic_t returntosingle;
static const char *device;
static int automatic;

#undef snprintf

struct format_output {
    FILE *stream;
    char *buf;
    size_t size;
    size_t length;
};

static void format_char(struct format_output *out, char ch)
{
    if (out->stream)
        putc(ch, out->stream);
    else if (out->size && out->length < out->size - 1)
        out->buf[out->length] = ch;
    out->length++;
}

// Nano printf cannot consume ll. The imported mixed formats use only
// unpadded decimal, hex and strings alongside those conversions.
static void format_long_long(struct format_output *out, const char *fmt, va_list ap)
{
    while (*fmt) {
        if (*fmt != '%') {
            format_char(out, *fmt++);
            continue;
        }
        fmt++;
        char text[12];
        const char *str = text;
        if (*fmt == 's') {
            str = va_arg(ap, const char *);
        } else if (*fmt == 'd') {
            snprintf(text, sizeof text, "%d", va_arg(ap, int));
        } else if (*fmt == 'x') {
            snprintf(text, sizeof text, "%x", va_arg(ap, unsigned));
        } else {
            fmt += 2;
            unsigned long long n;
            if (*fmt == 'd') {
                long long value = va_arg(ap, long long);
                if (value < 0)
                    format_char(out, '-');
                n = value < 0 ? 0ULL - value : (unsigned long long)value;
            } else {
                n = va_arg(ap, unsigned long long);
            }
            char digits[20];
            int i = 0;
            do {
                digits[i++] = '0' + n % 10;
                n /= 10;
            } while (n);
            while (i)
                format_char(out, digits[--i]);
            fmt++;
            continue;
        }
        while (*str)
            format_char(out, *str++);
        fmt++;
    }
}

static void fsck_vprintf(const char *fmt, va_list ap)
{
    if (!strstr(fmt, "%ll")) {
        vprintf(fmt, ap);
        return;
    }
    struct format_output out = {.stream = stdout};
    format_long_long(&out, fmt, ap);
}

int fsck_snprintf(char *buf, size_t size, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    int length;
    if (strstr(fmt, "%ll")) {
        struct format_output out = {.buf = buf, .size = size};
        format_long_long(&out, fmt, ap);
        if (size)
            buf[out.length < size ? out.length : size - 1] = '\0';
        length = out.length;
    } else {
        length = vsnprintf(buf, size, fmt, ap);
    }
    va_end(ap);
    return length;
}

void fsck_printf(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fsck_vprintf(fmt, ap);
    va_end(ap);
}

void setcdevname(const char *name, int preen)
{
    device = name;
    automatic = preen;
}

const char *cdevname(void) { return device; }
const char *blockcheck(const char *name) { return name; }
int hotroot(void) { return 0; }

const char *print_mtime(time_t t)
{
    static char text[32];
    snprintf(text, sizeof text, "%lu", (unsigned long)t);
    return text;
}

void pwarn(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fsck_vprintf(fmt, ap);
    va_end(ap);
}

/* Leaving early after some repairs were written: the mark must not say clean. */
static __dead void leave(void)
{
    if (fsmodified)
        dropclean();
    exit(8);
}

void pfatal(const char *fmt, ...)
{
    if (!strncmp(fmt, "CANNOT FIX", sizeof("CANNOT FIX") - 1) ||
        !strncmp(fmt, "SORRY", sizeof("SORRY") - 1))
        fsck_no++;
    va_list ap;
    va_start(ap, fmt);
    fsck_vprintf(fmt, ap);
    va_end(ap);
    if (automatic) {
        puts("\nUNEXPECTED INCONSISTENCY; RUN fsck MANUALLY.");
        FSCK_MSG(M_REMAIN, "fsck: %s: errors remain (run: fsck -y %s)\n", device, device);
        leave();
    }
}

void errexit(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fsck_vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    leave();
}

void panic(const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fsck_vprintf(fmt, ap);
    va_end(ap);
    exit(8);
}

void err(int status, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fsck_vprintf(fmt, ap);
    va_end(ap);
    printf(": %s\n", strerror(errno));
    exit(status);
}

void errx(int status, const char *fmt, ...)
{
    va_list ap;
    va_start(ap, fmt);
    fsck_vprintf(fmt, ap);
    va_end(ap);
    putchar('\n');
    exit(status);
}

void *fsck_must_malloc(size_t bytes)
{
    void *p = malloc(bytes);
    if (!p)
        errexit("cannot allocate memory");
    return p;
}
