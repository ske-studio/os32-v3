#include "mplay.h"
#include "os32_media.h"
#include "os32_cd.h"
#include "utf8.h"
#include <stdlib.h>
#include <string.h>
#include <strings.h>

extern KernelAPI *kapi;
int os32_crt_open_flags = KAPI_O_LARGEFILE;
static unsigned long out_start;

static GX *screen;

/* 動画の復元は装置でできるのに、今の色数では絵を画面に出せない */
static int blocks_decode(void)
{
    GXSurface *s;
    unsigned long a, ag, sid, gen;
    GFX2_ExtCaps caps;
    GFX2_VideoAllocation pic;
    if (gfx2_draw_screen(screen, &s) || gfx2_draw_ident(screen, s, &a, &ag, &sid, &gen) ||
        kapi->gfx2_ext_caps(a, ag, GFX2_EXT_MPEG_BLOCK, &caps) || !caps.now_hw ||
        gfx2_video_create(a, ag, GFX2_VIDEO_FMT_NV12, 64, 64, GFX2_POOL_VRAM, &pic)) return 0;
    GFX2_VideoBlitArgs blit = {
        .check = 1, .f = pic.frame, .src = {0,0,64,64}, .target = {0,0,64,64},
        .op = GFX2_VIDEO_OP_BLIT, .filter = GFX2_VIDEO_FILTER_BILINEAR
    };
    int how = gfx2_video_blit(screen, s, &blit);
    gfx2_video_free(a, ag, &pic);
    return how != GFX2_HOW_HW;
}

static void smallest_fit(Media *m, u32 a, u32 heads, GFX2_ModeWant *want)
{
    GFX2_HeadInfo head;
    u32 i;
    for (i = 0; i < heads; i++) {
        if (kapi->gfx2_head_info(a, i, &head)) return;
        if (head.attached) break;
    }
    if (i == heads) return;

    u32 fmt = want->bpp == 16 ? GFX2_FMT_RGB565 : GFX2_FMT_XRGB8888;
    int count = kapi->gfx2_mode_count(a, i, fmt);
    u32 best = ~0u;
    for (int j = 0; j < count; j++) {
        GFX2_ModeInfo mode;
        if (kapi->gfx2_mode_get(a, i, fmt, j, &mode)) continue;
        u32 area = (u32)mode.w * mode.h;
        if (area >= best || !media_fits(m, mode.w, mode.h)) continue;
        GFX2_ModeWant next = {.w = mode.w, .h = mode.h, .bpp = want->bpp};
        if (gfx2_draw_mode_pick(screen, &next, &mode)) continue;
        *want = next;
        best = area;
    }
}

GX *screen_open(Media *m, u32 width)
{
    if (!screen && gfx2_draw_enter(0, &screen)) return NULL;
    int w, h;
    GXSurface *s;
    u32 colors, a, ag, sid, gen;
    GFX2_SessionInfo si;
    if (gfx2_draw_screen_info(screen, &w, &h, &colors) ||
        gfx2_draw_screen(screen, &s) || gfx2_draw_ident(screen, s, &a, &ag, &sid, &gen) ||
        kapi->gfx2_session_info(a, &si)) return NULL;
    int bpp = colors ? 8 : si.display_fmt == GFX2_FMT_RGB565 ? 16 : 32;
    GFX2_ExtCaps caps;
    int block = !kapi->gfx2_ext_caps(a, ag, GFX2_EXT_MPEG_BLOCK, &caps) && caps.now_hw;
    int layer = !kapi->gfx2_ext_caps(a, ag, GFX2_EXT_OVERLAY_SET, &caps) && caps.now_hw;
    GFX2_Caps display;
    int grow = (block || layer) && !media_fits(m, w, h) &&
               !kapi->gfx2_caps(a, &display, sizeof(display));
    if (grow && !block && display.overlay_max_w && width > display.overlay_max_w) grow = 0;
    for (int b = bpp > 8 ? bpp : 16; b <= 32; b *= 2) {
        GFX2_ModeWant want = {.w = w, .h = h, .bpp = b};
        if (grow) smallest_fit(m, a, display.heads, &want);
        GFX2_ModeInfo mode;
        if ((b != bpp || want.w != w || want.h != h) &&
            (gfx2_draw_mode_pick(screen, &want, &mode) ||
             gfx2_draw_mode(screen, mode.id))) continue;
        if (!blocks_decode()) break;
    }
    return screen;
}

/* 画面を閉じると PowerMac の文字は消える。完成した文を NUL 区切りで残す。 */
static char late[4096];
static unsigned used;

static void error_text(void *ctx, const char *p, unsigned len)
{
    unsigned *end = ctx;
    if (len >= sizeof(late) - *end) {
        *end = sizeof(late);
        return;
    }
    memcpy(late + *end, p, len);
    *end += len;
}

/* 失敗の文の引数はすべて %s。翻訳での順序の入れ替えにも従う。 */
static void error_arg(void *ctx, const char *spec, char conv, OS32_MsgArg a)
{
    error_text(ctx, a.s, strlen(a.s));
}

void play_error(unsigned long id, const char *en, ...)
{
    static const OS32_MsgSink sink = {error_text, error_arg};
    OS32_MsgArg args[9];
    va_list ap;
    va_start(ap, en);
    int n = os32_msg_collect(en, ap, args);
    va_end(ap);
    unsigned end = used;
    os32_msg_walk(os32_msg(id, en), args, n, &sink, &end);
    if (end == sizeof(late)) return;
    late[end] = 0;
    if (!screen) {
        os32_out("%s", late + used);
        return;
    }
    for (unsigned i = 0; i < used; i += strlen(late + i) + 1)
        if (!strcmp(late + i, late + used)) return;
    used = end + 1;
}

void unsupported(const char *path, const char *name)
{
    play_error(M_UNSUPPORTED, path, name);
}

int out_open(unsigned long hz)
{
    static const struct { u32 rate, lead; } modes[] = {
        {48000, 7}, {44100, 7}, {22050, 3}
    };
    unsigned first = hz <= 44100 ? 1 : 0;
    if (out_start == modes[first].rate) return 0;
    if (out_start) {
        if (sndl_close(SND2_CLOSE_DRAIN)) return 1;
        out_start = 0;
    }
    for (unsigned i = first; i < sizeof(modes) / sizeof(modes[0]); i++) {
        SND2_Fmt fmt = {modes[i].rate, 16, 2, SND2_ENC_S16LE, 0};
        if (!sndl_open(&fmt, 512, modes[i].lead)) {
            out_start = modes[first].rate;
            return 0;
        }
    }
    return 1;
}

static int is_cd(const char *path)
{
    static const char *const names[] = {
        ".cue", ".toc", ".ccd", ".mds", ".nrg", ".cdi", ".gdi",
        ".bin", ".img", ".iso", ".mdf", ".cdr", ".toast", 0
    };
    const char *ext = strrchr(path, '.');
    if (ext)
        for (int i = 0; names[i]; i++)
            if (!strcasecmp(ext, names[i])) return 1;
    return 0;
}

static unsigned track(const char *s, char **end)
{
    if (*s < '0' || *s > '9') return 0;
    unsigned long n = strtoul(s, end, 10);
    return n <= 99 ? n : 0;
}

enum { NEXT, PREVIOUS, QUIT, UNSUPPORTED, ERROR };

/* 画面と同じく ANK は 1 桁、全角は 2 桁。UTF-8 の文字単位で止める。 */
static int columns(const char *text, int limit, int *bytes)
{
    int used = 0, width = 0;
    while (text[used]) {
        utf8_decode_t ch = utf8_decode((const u8 *)text + used);
        int cells = unicode_to_ank(ch.codepoint) ? 1 : 2;
        if (width + cells > limit) break;
        width += cells;
        used += ch.bytes_used;
    }
    if (bytes) *bytes = used;
    return width;
}

static int title_for(char *title, const char *path, int width)
{
    const char *name = strrchr(path, '/');
    name = name ? name + 1 : path;
    int bytes;
    width += columns(name, 79 - width, &bytes);
    memcpy(title, name, bytes);
    title[bytes] = 0;
    return width;
}

void print_info(const char *path, unsigned long ms, const char *detail)
{
    char title[79 * UTF8_MAX_BYTES + 1], line[160];
    unsigned long sec = ms / 1000;
    if (!ms) snprintf(line, sizeof(line), "%s --:--  %s", os32_msg(M_DURATION), detail);
    else snprintf(line, sizeof(line), "%s %02lu:%02lu  %s", os32_msg(M_DURATION), sec / 60, sec % 60, detail);
    title_for(title, path, 2 + columns(line, 79, NULL));
    os32_out("%s  %s\n", title, line);
}

static long volume;

static int pending_key = -1;

static int play(Source *s, const char *path, long start_ms, int disc)
{
    char previous[160] = "", current[160];
    int previous_width = 0;
    int paused = 0, result = NEXT;
    if (s->volume(volume)) goto error;
    if (start_ms > 0) {
        int moved = s->seek(0, start_ms);
        if (moved < 0) goto error;
        if (!moved) goto done;
    }
    for (;;) {
        unsigned long wait;
        int rc = s->step(&wait);
        if (rc == 1) break;
        if (rc == OS32_ERR_NOSYS && !disc) {
            result = UNSUPPORTED;
            break;
        }
        if (rc < 0) goto error;
        int key = pending_key >= 0 ? pending_key : kapi->kbd_trygetchar();
        pending_key = -1;
        if (key == 'q' || key == 27) {
            result = QUIT;
            break;
        }
        if ((key == 0x1e && volume < 0) || (key == 0x1f && volume > -6000)) {
            volume += key == 0x1e ? 200 : -200;
            if (s->volume(volume)) goto error;
        } else if (key == 0x1d || key == 0x1c) {
            long count = 1;
            while ((pending_key = kapi->kbd_trygetchar()) == key) count++;
            int moved = s->seek(1, count * (key == 0x1d ? -10000 : 10000));
            if (moved < 0) goto error;
            if (!moved) break;
            rc = 2;
        } else if (key == ' ') {
            paused = !paused;
            if (s->pause(paused)) goto error;
        } else if (key == 'n' || key == 'p') {
            int moved = s->skip(key == 'n' ? 1 : -1);
            if (moved < 0) goto error;
            if (!moved) {
                result = key == 'n' ? NEXT : PREVIOUS;
                break;
            }
        }
        if (!rc) continue;
        if (screen) {
            kapi->sys_yield();
            kapi->sys_halt();
            continue;
        }
        current[0] = paused ? '1' : '0';
        if (s->line(current + 1, sizeof(current) - 1)) goto error;
        if (volume) {
            unsigned len = strlen(current);
            snprintf(current + len, sizeof(current) - len, " %s %lddB", os32_msg(M_VOLUME), volume / 100);
        }
        if (strcmp(previous, current)) {
            const char *prefix = paused ? os32_msg(M_PAUSED) : "";
            int width = columns(prefix, 79, NULL) + 2 + columns(current + 1, 79, NULL);
            char title[79 * UTF8_MAX_BYTES + 1], spaces[80];
            width = title_for(title, path, width);
            int pad = previous_width > width ? previous_width - width : 0;
            memset(spaces, ' ', pad);
            spaces[pad] = 0;
            os32_out("\r%s%s  %s%s", prefix, title, current + 1, spaces);
            previous_width = width;
            strcpy(previous, current);
        }
        kapi->sys_yield();
        kapi->sys_halt();
    }
    goto done;
error:
    result = ERROR;
done:
    if (*previous) os32_out("\n");
    s->close();
    if (result == ERROR) play_error(M_READ_ERROR, path);
    return result;
}

static long parse_time(const char *s)
{
    const char *p = s;
    int minutes = 0, seconds = 0;
    while (*p >= '0' && *p <= '9' && p - s < 3) minutes = minutes * 10 + *p++ - '0';
    if (p == s || *p++ != ':') return -1;
    s = p;
    while (*p >= '0' && *p <= '9' && p - s < 2) seconds = seconds * 10 + *p++ - '0';
    if (p == s || *p || seconds >= 60) return -1;
    return (minutes * 60 + seconds) * 1000L;
}

typedef struct {
    char *path;
    unsigned first, last;
    int arg, external;
} Item;

static int expand(Item *items, int *count, char *path, int arg, unsigned first, unsigned last)
{
    int base = *count;
    CD *cd;
    if (is_cd(path) && !cd_open(path, &cd)) {
        unsigned n = 1;
        while (n <= 99 && !cd_track_path(cd, n)) n++;
        if (n <= 99) {
            CD_Toc toc;
            cd_toc(cd, &toc);
            unsigned i = 0;
            for (n = first ? first : 1; n <= (last ? last : 99); n++) {
                const char *ext = cd_track_path(cd, n);
                if (ext) {
                    char *copy = malloc(strlen(ext) + 1);
                    if (!copy) {
                        cd_close(cd);
                        return 1;
                    }
                    items[(*count)++] = (Item){strcpy(copy, ext), 0, 0, arg, 1};
                    continue;
                }
                while (i < toc.tracks && toc.t[i].number < n) i++;
                if (i == toc.tracks || toc.t[i].number != n || toc.t[i].kind != CD_AUDIO)
                    continue;
                if (*count > base && items[*count - 1].last + 1 == n)
                    items[*count - 1].last = n;
                else items[(*count)++] = (Item){path, n, n, arg, 0};
            }
        }
        cd_close(cd);
    }
    /* 範囲に音が無い場合も従来の read_toc に診断を任せる。 */
    if (*count == base) items[(*count)++] = (Item){path, first, last, arg, 0};
    return 0;
}

int main(int argc, char **argv, KernelAPI *api)
{
    unsigned long flags = 0;
    long start_ms = -1;
    unsigned first = 0, last = 0;
    int repeat = 0, info = 0, start = 1;
    os32_msg_bind("app:mplay", api->mem_alloc, MSG_MPLAY_BUF_BYTES);
    while (start < argc && argv[start][0] == '-') {
        const char *arg = argv[start++];
        if (!strcmp(arg, "-i")) info = 1;
        else if (!strcmp(arg, "-a")) flags |= MEDIA_NOVIDEO;
        else if (!strcmp(arg, "-v")) flags |= MEDIA_NOAUDIO;
        else if (!strcmp(arg, "-r")) repeat = 1;
        else if (!strcmp(arg, "-t") && start < argc) {
            start_ms = parse_time(argv[start++]);
            if (start_ms < 0) goto usage;
        } else if (!strcmp(arg, "-n") && start < argc) {
            char *end;
            first = track(argv[start++], &end);
            if (!first) goto usage;
            last = *end == '-' ? track(end + 1, &end) : first;
            if (last < first || *end) goto usage;
        } else goto usage;
    }
    if (flags == (MEDIA_NOVIDEO | MEDIA_NOAUDIO)) goto usage;
    if (start == argc || (info && (flags || repeat || first || start_ms >= 0))) goto usage;
    for (int i = start; i < argc; i++)
        if (!*argv[i] || argv[i][0] == '-' ||
            (first && !is_cd(argv[i])) || (flags == MEDIA_NOAUDIO && is_cd(argv[i]))) goto usage;

    sndl_init(api);
    int status = 0, failed = 0, count = 0, action = NEXT;
    Item *items = malloc((argc - start) * 99 * sizeof(*items));
    for (int i = start; i < argc; i++) {
        if (!items || expand(items, &count, argv[i], i, first, last)) {
            play_error(M_OPEN_ERROR, argv[i]);
            status = 1;
            goto done;
        }
    }
    for (int i = 0; i < count;) {
        Source s;
        Item *item = &items[i];
        const char *path = item->path;
        int disc = !item->external && is_cd(path);
        if (info) {
            status |= disc ? src_cd_info(path, item->first, item->last) : src_media_info(path);
            i++;
            continue;
        }
        int previous = i && items[i - 1].arg == item->arg;
        int rc = disc ? src_cd_open(path, item->first, item->last, repeat && count == 1, previous, &s)
                      : src_media_open(path, flags, &s);
        action = rc ? UNSUPPORTED : play(&s, path, start_ms, disc);
        if (action == UNSUPPORTED) {
            status = 1;
            if (++failed == count) break;
            action = NEXT;
        } else {
            failed = 0;
            if (action == ERROR) status = 1;
            if (action == QUIT || action == ERROR) break;
        }
        start_ms = -1;
        if (action == PREVIOUS) {
            if (i) i--;
        } else if (++i == count && repeat) i = 0;
    }
    if (info) goto done;
    if (screen && gfx2_draw_close(screen)) status = 1;
    for (unsigned i = 0; i < used; i += strlen(late + i) + 1) os32_out("%s", late + i);
    src_media_summary();
    if (out_start && sndl_close(action == QUIT || action == ERROR ? SND2_CLOSE_ABORT : SND2_CLOSE_DRAIN))
        status = 1;
done:
    for (int i = 0; i < count; i++)
        if (items[i].external) free(items[i].path);
    free(items);
    return status;
usage:
    os32_out("%s", os32_msg(M_USAGE));
    return 2;
}
