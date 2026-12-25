#include "../../../lib/mucom88/mucom.h"

static int unexpected_write(void *ctx, uint8_t bank, uint8_t reg, uint8_t value)
{
    (void)ctx; (void)bank; (void)reg; (void)value;
    return -1;
}

int32_t mucom_play_empty(void *state, uint32_t size)
{
    int32_t result = mucom_init(state, size, NULL, 0);
    if (result < 0)
        return result;
    if (mucom_play_step(state, MUCOM_START, unexpected_write, NULL)) return -1;
    return mucom_play_step(state, MUCOM_STOP, unexpected_write, NULL);
}

#ifdef MUCOM_PLAYER
#include <os32/sndl.h>
#include "compile.h"
#include "msg_mucom.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>

void mucom_bind(KernelAPI *api);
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
    u32 chip, tick, remainder, tempo, divider, mode, period, capabilities;
    uint64_t deadline, origin;
    int device, reported, write_error;
};

static int clock_us(KernelAPI *api, uint64_t *us)
{
    u32 lo, hi;
    int rc;
    do rc = api->sys_time_now(&lo, &hi); while (rc == OS32_ERR_AGAIN);
    if (rc) return rc;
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
                p->reported = 1;
                puts(mucom_stdout(M_ADPCM));
                return -1;
            }
            if (r.bank) continue;
            if (r.reg == 0x10 && !(r.value & 0x80) && (r.value & 63) &&
                !(p->capabilities & SND2_CHF_RHYTHM)) {
                p->reported = 1;
                puts(mucom_stdout(M_RHYTHM));
                return -1;
            }
            switch (r.reg) {
            case 0x26: p->tempo = r.value; break;
            case 0x27:
                if ((r.value & 2) && !(p->mode & 2)) {
                    static const unsigned cycles[] = {2304, 1152, 768};
                    p->period = cycles[p->divider] * (256 - p->tempo);

                }
                p->mode = r.value;
                break;
            case 0x2d: p->divider = 0; break;
            case 0x2e: if (!p->divider) p->divider = 1; break;
            case 0x2f: p->divider = 2; break;
            }
        }
        for (int i = 0; i < n;) {
            int sent = sndl_chip_write(p->chip, writes+i, n-i, 0);
            if (sent <= 0 || sent > n-i) return sent < 0 ? sent : -1;
            i += sent;
        }
    }
}

static int perform_hw(struct player *p)
{
    int stop, closed;
    int rc = clock_us(p->api, &p->origin);
    if (rc) goto close;
    for (;;) {
        uint64_t now;
        if (p->api->kbd_trygetchar() == 27) { rc = 0; break; }
        rc = clock_us(p->api, &now);
        if (rc) break;
        while (p->deadline <= now - p->origin) {
            rc = send_tick(p, 0);
            if (rc) goto close;
            if (mucom_finished(p->state)) { rc = 0; goto close; }
            if (!(p->mode & 2)) { p->deadline = UINT64_MAX; break; }
            uint64_t scaled = (uint64_t)p->period * 1000000 + p->remainder;
            p->deadline += scaled / 7987200;
            p->remainder = scaled % 7987200;
            ++p->tick;
        }
    }
close:
    stop = send_tick(p, 1);
    closed = sndl_chip_close(p->chip);
    return rc ? rc : stop ? stop : closed;
}

static int sync_write(void *context, uint8_t bank, uint8_t reg, uint8_t value)
{
    struct player *p = context;
    if (bank && reg == 0 && (value & 0x80) && !(p->capabilities & SND2_CHF_ADPCM)) {
        p->reported = 1;
        puts(mucom_stdout(M_ADPCM));
        return -1;
    }
    if (!bank && reg == 0x10 && !(value & 0x80) && (value & 63) &&
        !(p->capabilities & SND2_CHF_RHYTHM)) {
        p->reported = 1;
        puts(mucom_stdout(M_RHYTHM));
        return -1;
    }
    SND2_RegW w = {bank, reg, value, 0};
    int sent = p->api->snd2_chip_write(p->chip, &w, 1);
    if (sent == 1) return 0;
    // The Rust driver reduces a failed callback to -1.
    p->write_error = sent < 0 ? sent : -1;
    return p->write_error;
}

static int abort_device(struct player *p)
{
    int reset = p->api->snd2_chip_reset(p->chip);
    int close = p->api->snd2_chip_close(p->chip);
    return reset ? reset : close;
}

static int perform_device(struct player *p)
{
    int rc = mucom_play_step(p->state, MUCOM_START, sync_write, p);
    if (rc) goto failed;
    while (!mucom_finished(p->state)) {
        if (p->api->kbd_trygetchar() == 27) return abort_device(p);
        int edge = p->api->snd2_chip_run(p->chip);
        if (edge < 0) { rc = edge; goto failed; }
        if (!edge) p->api->sys_yield();
        if (edge & 2) {
            rc = mucom_play_step(p->state, MUCOM_BEAT, sync_write, p);
            if (rc) goto failed;
        }
    }
    rc = mucom_play_step(p->state, MUCOM_STOP, sync_write, p);
    if (rc) goto failed;
    return p->api->snd2_chip_close(p->chip);
failed:
    abort_device(p);
    return p->write_error ? p->write_error : rc;
}

static int upload_chunk(struct player *p, const SND2_RegW *rows, unsigned n)
{
    if (p->device) {
        for (unsigned i = 0; i < n; ++i) {
            int edge = sync_write(p, rows[i].bank, rows[i].reg, rows[i].val);
            if (edge < 0) return edge;
        }
        return 0;
    }
    while (n) {
        uint64_t now;
        int rc = clock_us(p->api, &now);
        if (rc) return rc;
        int sent = sndl_chip_write(p->chip, rows, n, (u32)now);
        if (sent <= 0 || (unsigned)sent > n) return sent < 0 ? sent : -1;
        int status;
        do status = sndl_chip_read(p->chip, 1, 1, 0); while (status == OS32_ERR_AGAIN);
        if (status < 0) return status;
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
    SND2_RegW rows[256];
    int rc = upload_chunk(p, setup, sizeof(setup)/sizeof(setup[0]));
    while (!rc && size) {
        if (p->device && p->api->kbd_trygetchar() == 27) return 1;
        unsigned limit = p->device ? 256 : 64;
        unsigned count = size < limit ? size : limit;
        for (unsigned i = 0; i < count; ++i)
            rows[i] = (SND2_RegW){1,8,*data++,0};
        if (p->device) {
            for (unsigned sent = 0; sent < count;) {
                int n = p->api->snd2_chip_write(p->chip, rows + sent, count - sent);
                if (n <= 0 || (unsigned)n > count - sent) { rc = n < 0 ? n : -1; break; }
                sent += n;
            }
        } else {
            rc = upload_chunk(p, rows, count);
        }
        if (!rc && p->device) {
            int status = p->api->snd2_chip_read(p->chip, 1, 1, 0);
            if (status < 0) return status;
        }
        size -= count;
    }
    if (rc && p->device) return rc;
    int stop = upload_chunk(p, setup, 1);
    return rc ? rc : stop;
}

struct sound_devices {
    int hw, auto_fm, hw_adpcm, hw_rhythm;
    u32 soft_dev;
};

static int sound_available(KernelAPI *api, struct sound_devices *devices)
{
    if (sndl_init(api)) return 0;
    for (int i = 0, n = api->snd2_dev_count(); i < n; ++i) {
        SND2_DevInfo info;
        if (api->snd2_dev_info(i, &info)) continue;
        devices->hw |= (info.flags & SND2_DEV_FM_MASK) == SND2_DEV_FM_HW;
        SND2_ChipCaps caps;
        if ((info.flags & SND2_DEV_FM_MASK) == SND2_DEV_FM_NONE) continue;
        if (info.kind == SND2_KIND_FM && (info.flags & SND2_DEV_SOFT_CPU)) {
            if (!api->snd2_chip_caps(info.dev, &caps, sizeof caps) && caps.chip == SND2_CHIP_OPNA)
                devices->soft_dev = info.dev;
            continue;
        }
        if (info.kind == SND2_KIND_FM && !(info.flags & SND2_DEV_FM_MASK))
            devices->auto_fm = 1;
        if (devices->hw && info.kind == SND2_KIND_FM &&
            !api->snd2_chip_caps(info.dev, &caps, sizeof caps) && caps.chip == SND2_CHIP_OPNA) {
            devices->hw_adpcm |= (caps.flags & SND2_CHF_ADPCM) && caps.adpcm_bytes;
            devices->hw_rhythm |= !!(caps.flags & SND2_CHF_RHYTHM);
        }
    }
    return devices->hw || devices->auto_fm || devices->soft_dev;
}

static int playback_failure(const char *stage, int code)
{
    char reason[24];
    if (code < 0) {
        snprintf(reason, sizeof reason, "%s %d", stage, code);
        stage = reason;
    }
    printf(mucom_stdout(M_PLAY), stage);
    return 1;
}

static int play_mub(uint8_t *m, uint32_t len, KernelAPI *api, const struct sound_devices *devices)
{
    if (len < 80 || memcmp(m, "MUB8", 4) || m[34] != 1 || m[35] != 2 ||
        le32(m+40) || le16(m+32) > 1 || le16(m+36) != 11 || le16(m+38) > 32) return playback_failure("file", 0);
    uint32_t offset = le32(m+4), size = le32(m+8);
    if (offset < 80 || offset > len || size > len-offset || size < 52) return playback_failure("file", 0);
    uint32_t tag = le32(m+12), tags = le32(m+16);
    if (tags && (tag < offset+size || tag > len || tags > len-tag || m[tag+tags-1])) return playback_failure("file", 0);
    uint32_t pcm = le32(m+20), pcm_size = le32(m+24);
    if (pcm_size && (pcm < offset+size || pcm > len || pcm_size > len-pcm ||
        (tags && pcm < tag+tags && tag < pcm+pcm_size))) return playback_failure("file", 0);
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
            puts(mucom_stdout(M_DRIVER));
            return 1;
        }
        i += n+1;
    }
    if (sample && composer) printf("sampl%c.muc / Copyright(C) by Yuzo Koshiro\n", sample);
    const uint8_t *top = m+offset+5;
    for (unsigned ch = 0; ch < 11; ++ch) {
        unsigned pos = le16(top+1+4*ch);
        if (pos >= size-5) return playback_failure("file", 0);
    }
    int adpcm = top[le16(top+41)] != 0;
    int rhythm = top[le16(top+25)] != 0;
    struct player p = {.api = api};
    p.state = malloc(mucom_state_size());
    const char *stage = "init";
    if (!p.state) return playback_failure(stage, 0);
    int rc = mucom_init(p.state, mucom_state_size(), m+offset, size);
    if (rc) goto done;
    int direct = mucom_direct_rhythm(p.state);
    if (direct < 0) { rc = direct; goto done; }
    rhythm |= direct;
    SNDL_ChipReq req = {.size=sizeof(req), .chip=SND2_CHIP_OPNA, .fm_ch=6,
                        .ssg_ch=3, .banks=2, .pol={SNDL_POL_FAIL,SNDL_POL_END}};
    struct mucom_pcm_voice voices[32];
    if (adpcm && (!pcm_size || mucom_pcm_table(m+pcm, pcm_size, voices) ||
                  mucom_set_pcm(p.state, voices))) {
        rc = 1;
        p.reported = 1;
        puts(mucom_stdout(M_TABLE));
        goto done;
    }
    req.need = (adpcm ? SND2_CHF_ADPCM : 0) | SND2_CHF_TIMER | (rhythm ? SND2_CHF_RHYTHM : 0);
    stage = "open";
    SNDL_ChipGot got = {0};
    int hw = devices->hw;
    int prefer_soft = sample == '1' && composer && !hw;
    int use_device = !hw && devices->soft_dev;
    int opened_hw = 0;
    if (use_device && devices->auto_fm && !prefer_soft) {
        SNDL_ChipReq real = req;
        real.pol[0] = SNDL_POL_FAIL;
        opened_hw = !sndl_chip_open(&real, &p.chip, &got);
        use_device = !opened_hw;
    }
    if (use_device)
        rc = api->snd2_chip_open(devices->soft_dev, &p.chip);
    else if (!opened_hw)
        rc = sndl_chip_open(&req, &p.chip, &got);
    if (rc) {
        if (hw) {
            p.reported = 1;
            puts(adpcm && !devices->hw_adpcm ? mucom_stdout(M_ADPCM) :
                 rhythm && !devices->hw_rhythm ? mucom_stdout(M_OPNA_RHYTHM) :
                          mucom_stdout(M_OPNA));
        } else if (rc == OS32_ERR_NOSYS) {
            p.reported = 1;
            puts(mucom_stdout(M_SOUND));
        }
        goto done;
    }
    if (use_device) {
        p.device = 1;
        SND2_ChipCaps caps;
        rc = api->snd2_chip_caps(devices->soft_dev, &caps, sizeof caps);
        if (rc) {
            abort_device(&p);
            goto done;
        }
        got = (SNDL_ChipGot){sizeof got, SNDL_SOFT, caps.chip, caps.fm_ch,
                             caps.ssg_ch, caps.flags, 0, 0};
    }
    p.capabilities = got.flags;
    int valid = (p.device ? !hw : got.backend == SNDL_HW && !prefer_soft) &&
                !got.lost_flags && !got.lost_fm_ch && (got.flags & req.need) == req.need &&
                got.chip == req.chip && got.fm_ch >= req.fm_ch && got.ssg_ch >= req.ssg_ch;
    if (!valid) {
        puts(mucom_stdout(M_BACKEND));
        p.reported = 1;
        rc = 1;
    } else if (adpcm) {
        stage = "pcm";
        rc = upload_pcm(&p, m+pcm+1024, pcm_size-1024);
    }
    if (rc) {
        int closed = p.device ? abort_device(&p) : sndl_chip_close(p.chip);
        if (valid && rc == 1) rc = closed; // Esc during upload
    } else {
        stage = "play";
        rc = p.device ? perform_device(&p) : perform_hw(&p);
    }
done:
    free(p.state);
    if (rc && !p.reported) return playback_failure(stage, rc);
    return rc != 0;
}

int mucom_play_main(int argc, char **argv, KernelAPI *api)
{
    mucom_bind(api);
    if (argc != 2) return 1;
    const char *ext = strrchr(argv[1], '.');
    if (!ext || (strcasecmp(ext, ".muc") && strcasecmp(ext, ".mub"))) return playback_failure("file", 0);
    struct sound_devices devices = {0};
    if (!sound_available(api, &devices)) {
        const char *msg = mucom_stderr(M_NO_SOUND);
        write(2, msg, strlen(msg));
        return 1;
    }
    uint8_t *song;
    uint32_t size;
    int rc = mucom_load_song(argv[1], !strcasecmp(ext, ".mub"), api, &song, &size);
    if (rc < 0) return playback_failure("file", 0);
    if (rc) return 1;
    rc = play_mub(song, size, api, &devices);
    free(song);
    return rc;
}
#endif
