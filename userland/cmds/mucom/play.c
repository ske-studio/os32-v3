#include "../../../lib/mucom88/mucom.h"

int32_t mucom_play_empty(void *state, uint32_t size)
{
    int32_t result = mucom_init(state, size, NULL, 0);
    if (result < 0)
        return result;
    return mucom_next(state, 0, NULL, 0);
}

#ifdef MUCOM_PLAYER
#include <os32/sndl.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>

int mucom_load_song(const char *, int, KernelAPI *, uint8_t **, uint32_t *);

static uint32_t le16(const uint8_t *p)
{
    return p[0] | ((uint32_t)p[1] << 8);
}

static uint32_t le32(const uint8_t *p)
{
    return le16(p) | (le16(p + 2) << 16);
}

struct player {
    KernelAPI *api;
    void *state;
    u32 chip, tick, remainder, hz, tempo, divider, mode, period, capabilities;
    uint64_t deadline, origin;
    int soft;
};

static int clock_us(KernelAPI *api, uint64_t *us)
{
    u32 lo, hi;
    int rc;
    do rc = api->sys_time_now(&lo, &hi); while (rc == OS32_ERR_AGAIN);
    if (rc) return -1;
    *us = ((uint64_t)hi << 32) | lo;
    return 0;
}

static int send_tick(struct player *p, int stopping)
{
    struct mucom_event rows[64];
    SND2_RegW writes[64];
    for (;;) {
        int n = stopping ? mucom_stop(p->state, rows, 64) : mucom_next(p->state, p->tick, rows, 64);
        if (n <= 0) return n;
        for (int i = 0; i < n; ++i) {
            struct mucom_event r = rows[i];
            writes[i] = (SND2_RegW){r.bank, r.reg, r.value, 0};
            if (r.bank == 1 && r.reg == 0 && (r.value & 0x80) &&
                !(p->capabilities & SND2_CHF_ADPCM)) {
                puts("mucom: hardware lacks ADPCM RAM");
                return -1;
            }
            if (r.bank) continue;
            if (r.reg == 0x10 && !(r.value & 0x80) && (r.value & 63) &&
                !(p->capabilities & SND2_CHF_RHYTHM)) {
                puts("mucom: rhythm unavailable");
                return -1;
            }
            switch (r.reg) {
            case 0x26: p->tempo = r.value; break;
            case 0x27:
                if ((r.value & 2) && !(p->mode & 2)) {
                    static const unsigned cycles[] = {1152, 576, 384};
                    p->period = cycles[p->divider] * (256 - p->tempo);
                }
                p->mode = r.value;
                break;
            case 0x2d: case 0x2e: case 0x2f: p->divider = r.reg - 0x2d; break;
            }
        }
        for (int i = 0; i < n;) {
            int sent = p->soft ? sndl_frame_write(p->chip, writes+i, n-i, p->deadline)
                               : sndl_chip_write(p->chip, writes+i, n-i, 0);
            if (sent <= 0 || sent > n-i) return -1;
            i += sent;
        }
    }
}

static int perform(struct player *p)
{
    int rc = -1, finished = 0;
    if (!p->soft && clock_us(p->api, &p->origin)) goto close;
    while (!finished) {
        uint64_t first = 0, end = 0;
        if (p->api->kbd_trygetchar() == 27) { rc = 0; goto close; }
        if (p->soft) {
            if (sndl_frame_window(p->chip, &first, &end, &p->hz)) goto close;
        } else {
            uint64_t now;
            if (clock_us(p->api, &now)) goto close;
            end = now - p->origin + 1;
            p->hz = 1000000;
        }
        while (p->deadline < end) {
            if (send_tick(p, 0)) goto close;
            if (mucom_finished(p->state)) {
                if (send_tick(p, 1)) goto close;
                finished = 1;
                end = p->deadline + 1;
                break;
            }
            if (!(p->mode & 2)) {
                p->deadline = UINT64_MAX;
                break;
            }
            uint64_t scaled = (uint64_t)p->period * p->hz + p->remainder;
            p->deadline += scaled / 7987200;
            p->remainder = scaled % 7987200;
            ++p->tick;
        }
        if (p->soft && first < end && sndl_frame_commit(p->chip, end)) goto close;
        if (p->soft && !finished && first == end) p->api->sys_yield();
    }
    if (!p->soft) return sndl_chip_close(p->chip);
    do {
        rc = sndl_frame_close(p->chip, SND2_CLOSE_DRAIN);
        if (!rc || rc == OS32_ERR_TIMEOUT) return rc;
        if (rc != OS32_ERR_AGAIN) break;
        if (p->api->kbd_trygetchar() == 27) { rc = 0; break; }
        p->api->sys_yield();
    } while (1);
close:
    if (p->soft) {
        if (sndl_frame_close(p->chip, SND2_CLOSE_ABORT)) rc = -1;
    } else {
        if (!finished && send_tick(p, 1)) rc = -1;
        if (sndl_chip_close(p->chip)) rc = -1;
    }
    return rc;
}

static int upload_chunk(struct player *p, const SND2_RegW *rows, unsigned n)
{
    while (n) {
        uint64_t now;
        if (clock_us(p->api, &now)) return -1;
        int sent = sndl_chip_write(p->chip, rows, n, (u32)now);
        if (sent <= 0 || (unsigned)sent > n) return -1;
        int status;
        do status = sndl_chip_read(p->chip, 1, 1, 0); while (status == OS32_ERR_AGAIN);
        if (status < 0) return -1;
        rows += sent;
        n -= sent;
    }
    return 0;
}

static int upload_pcm(struct player *p, const uint8_t *data, unsigned size)
{
    static const SND2_RegW setup[] = {
        {1,0,1,0}, {1,1,0,0}, {1,2,0,0}, {1,3,0,0}, {1,4,255,0},
        {1,5,255,0}, {1,12,255,0}, {1,13,255,0}, {1,0,0x60,0}
    };
    SND2_RegW rows[64];
    int rc = upload_chunk(p, setup, sizeof(setup)/sizeof(setup[0]));
    while (!rc && size) {
        if (p->soft) {
            unsigned count = size < 4096 ? size : 4096;
            if (p->api->kbd_trygetchar() == 27) { rc = 1; break; }
            rc = sndl_adpcm_write(p->chip, data, count);
            data += count;
            size -= count;
            continue;
        }
        unsigned count = size < 64 ? size : 64;
        for (unsigned i = 0; i < count; ++i)
            rows[i] = (SND2_RegW){1,8,*data++,0};
        rc = upload_chunk(p, rows, count);
        size -= count;
    }
    int stop = upload_chunk(p, setup, 1);
    return stop ? -1 : rc;
}

static int read_sample(void *file, uint32_t pos, void *dst, uint32_t size)
{
    int fd = *(int *)file;
    if (lseek(fd, pos, SEEK_SET) < 0) return -1;
    unsigned used = 0;
    while (used < size) {
        int n = read(fd, (char *)dst + used, size - used);
        if (n <= 0) return -1;
        used += n;
    }
    return used;
}

#define RHYTHM_DIR "/sys/share/mucom88/rhythm/2608_"
static int open_rhythm(struct player *p, SNDL_ChipReq *req, SNDL_ChipGot *got)
{
    static const char *const paths[] = {
        RHYTHM_DIR "BD.WAV", RHYTHM_DIR "SD.WAV", RHYTHM_DIR "TOP.WAV",
        RHYTHM_DIR "HH.WAV", RHYTHM_DIR "TOM.WAV", RHYTHM_DIR "RIM.WAV"
    };
    int fd[6], bad = -1, rc = -1;
    SNDL_Sample files[6];
    unsigned opened = 0;
    while (opened < 6) {
        unsigned i = opened;
        fd[i] = open(paths[i], O_RDONLY);
        if (fd[i] < 0) {
            printf("mucom: missing rhythm sample: %s\n", paths[i]);
            goto done;
        }
        ++opened;
        long length = lseek(fd[i], 0, SEEK_END);
        if (length < 0) { bad = i; goto done; }
        files[i] = (SNDL_Sample){&fd[i], length, read_sample};
    }
    rc = sndl_chip_open_rhythm(req, &p->chip, got, files, &bad);
done:
    while (opened) close(fd[--opened]);
    if (rc && bad >= 0 && bad < 6) printf("mucom: invalid rhythm WAV: %s\n", paths[bad]);
    return rc;
}

static int play_mub(uint8_t *m, uint32_t len, KernelAPI *api)
{
    if (len < 80 || memcmp(m, "MUB8", 4) || m[34] != 1 || m[35] != 2 ||
        le32(m+40) || le16(m+32) > 1 || le16(m+36) != 11 || le16(m+38) > 32) return 1;
    uint32_t offset = le32(m+4), size = le32(m+8);
    if (offset < 80 || offset > len || size > len-offset || size < 52) return 1;
    uint32_t tag = le32(m+12), tags = le32(m+16);
    if (tags && (tag < offset+size || tag > len || tags > len-tag || m[tag+tags-1])) return 1;
    uint32_t pcm = le32(m+20), pcm_size = le32(m+24);
    if (pcm_size && (pcm < offset+size || pcm > len || pcm_size > len-pcm ||
        (tags && pcm < tag+tags && tag < pcm+pcm_size))) return 1;
    int sample = 0, composer = 0;
    for (uint32_t i = 0; i < tags;) {
        const uint8_t *line = m+tag+i;
        uint32_t n = 0;
        while (i+n < tags && line[n] && line[n] != '\r' && line[n] != '\n') ++n;
        if (n == 21 && !memcmp(line, "#title Sample Music ", 20) &&
            line[20] >= '1' && line[20] <= '3') sample = line[20];
        if (n == 22 && !memcmp(line, "#composer Yuzo Koshiro", 22)) composer = 1;
        if (n >= 7 && !memcmp(line, "#driver", 7) &&
            (n != 15 || memcmp(line, "#driver mucom88", 15))) {
            puts("mucom: unsupported driver");
            return 1;
        }
        i += n+1;
    }
    if (sample && composer) printf("sampl%c.muc / Copyright(C) by Yuzo Koshiro\n", sample);
    const uint8_t *top = m+offset+5;
    for (unsigned ch = 0; ch < 11; ++ch) {
        unsigned pos = le16(top+1+4*ch);
        if (pos >= size-5) return 1;
    }
    int adpcm = top[le16(top+41)] != 0;
    int rhythm = top[le16(top+25)] != 0;
    struct player p = {.api = api};
    p.state = malloc(mucom_state_size());
    int rc = 1;
    if (!p.state || mucom_init(p.state, mucom_state_size(), m+offset, size)) goto done;
    int direct = mucom_direct_rhythm(p.state);
    if (direct < 0) goto done;
    rhythm |= direct;
    SNDL_ChipReq req = {.size=sizeof(req), .chip=SND2_CHIP_OPNA, .fm_ch=6,
                        .ssg_ch=3, .banks=2, .pol={SNDL_POL_SOFT,SNDL_POL_FAIL,SNDL_POL_END}};
    struct mucom_pcm_voice voices[32];
    if (adpcm && (!pcm_size || mucom_pcm_table(m+pcm, pcm_size, voices) ||
                  mucom_set_pcm(p.state, voices))) {
        puts("mucom: invalid or missing PCM table");
        goto done;
    }
    req.need = (adpcm ? SND2_CHF_ADPCM : 0) | SND2_CHF_TIMER | (rhythm ? SND2_CHF_RHYTHM : 0);
    SNDL_ChipGot got = {0};
    if (sndl_init(api)) goto done;
    int hw = 0, hw_adpcm = 0, hw_rhythm = 0;
    for (int i = 0, n = api->snd2_dev_count(); i < n; ++i) {
        SND2_DevInfo info;
        if (api->snd2_dev_info(i, &info)) continue;
        hw = (info.flags & SND2_DEV_FM_MASK) == SND2_DEV_FM_HW;
        SND2_ChipCaps caps;
        if (hw && info.kind == SND2_KIND_FM &&
            !api->snd2_chip_caps(info.dev, &caps, sizeof caps) && caps.chip == SND2_CHIP_OPNA) {
            hw_adpcm |= (caps.flags & SND2_CHF_ADPCM) && caps.adpcm_bytes;
            hw_rhythm |= !!(caps.flags & SND2_CHF_RHYTHM);
        }
    }
    int prefer_soft = sample == '1' && composer && !hw;
    if (prefer_soft) req.flags |= SNDL_REQ_PREFER_SOFT;
    if (hw) req.pol[0] = SNDL_POL_FAIL;
    if (prefer_soft && rhythm) {
        if (open_rhythm(&p, &req, &got)) goto done;
    } else if (sndl_chip_open(&req, &p.chip, &got)) {
        if (hw) {
            puts(adpcm && !hw_adpcm ? "mucom: hardware lacks ADPCM RAM" :
                 rhythm && !hw_rhythm ? "mucom: hardware lacks required OPNA rhythm capabilities" :
                          "mucom: required OPNA hardware unavailable");
            goto done;
        }
        if (!rhythm) { puts("mucom: sound component unavailable"); goto done; }
        if (open_rhythm(&p, &req, &got)) goto done;
    }
    p.capabilities = got.flags;
    p.soft = got.backend == SNDL_SOFT;
    int valid = (p.soft ? !hw : got.backend == SNDL_HW && !prefer_soft) &&
                !got.lost_flags && !got.lost_fm_ch && (got.flags & req.need) == req.need &&
                got.chip == req.chip && got.fm_ch >= req.fm_ch && got.ssg_ch >= req.ssg_ch;
    if (!valid) puts("mucom: sound backend lacks required capabilities");
    int upload = valid && adpcm ? upload_pcm(&p, m+pcm+1024, pcm_size-1024) : 0;
    if (!valid || upload) {
        int closed = p.soft ? sndl_frame_close(p.chip, SND2_CLOSE_ABORT)
                            : sndl_chip_close(p.chip);
        if (upload == 1 && !closed) rc = 0;
        goto done;
    }
    rc = perform(&p) != 0;
done:
    free(p.state);
    return rc;
}

int main(int argc, char **argv, KernelAPI *api)
{
    if (argc != 2) return 1;
    const char *ext = strrchr(argv[1], '.');
    if (!ext || (strcasecmp(ext, ".muc") && strcasecmp(ext, ".mub"))) return 1;
    uint8_t *song;
    uint32_t size;
    if (mucom_load_song(argv[1], !strcasecmp(ext, ".mub"), api, &song, &size)) return 1;
    int rc = play_mub(song, size, api);
    if (rc) puts("mucom: playback failed");
    free(song);
    return rc;
}
#endif
