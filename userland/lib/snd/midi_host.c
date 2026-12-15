#include "midi_int.h"

static u32 token;
static int held;

static int retry(int rc, u32 start)
{
    if (rc != OS32_ERR_AGAIN && rc != OS32_ERR_FULL) return rc;
    if (sound_api->get_tick() - start >= 100) return OS32_ERR_TIMEOUT;
    sound_api->sys_yield();
    return OS32_ERR_AGAIN;
}

static int response(int h, enum midi_op op, u32 start)
{
    u32 status, length;
    int rc;
    do {
        rc = retry(sound_api->host_status(h, &status, &length), start);
    } while (rc == OS32_ERR_AGAIN);
    if (rc) return rc;
    /* Only these SEND rejections preserve ownership and running status. */
    if (op == MIDI_SEND && (status == 400 || status == 501)) return status;
    switch (status) {
    case 400: return OS32_ERR_INVAL;
    case 409: return OS32_ERR_BUSY;
    case 410: return OS32_ERR_STALE;
    case 404: return length ? OS32_ERR_IO : OS32_ERR_NOSYS;
    case 501:
    case 503: return OS32_ERR_NOSYS;
    case 200: break;
    default: return OS32_ERR_IO;
    }
    if (op != MIDI_PROBE) return length ? OS32_ERR_IO : 0;
    if (length != 4) return OS32_ERR_IO;
    u8 bytes[4];
    for (u32 off = 0; off < 4;) {
        rc = retry(sound_api->host_read(h, bytes + off, 4 - off), start);
        if (rc == OS32_ERR_AGAIN) continue;
        if (rc < 0) return rc;
        if (!rc) return OS32_ERR_IO;
        off += rc;
    }
    token = bytes[0] | (u32)bytes[1] << 8 | (u32)bytes[2] << 16 | (u32)bytes[3] << 24;
    return 0;
}

int midi_release(int rc)
{
    int end = sound_api->host_close(held);
    return rc ? rc : end;
}

int midi_request(enum midi_op op, const u8 *data, u32 n)
{
    static const char verbs[][17] = {
        "os32.midi PROBE", "os32.midi OPEN ", "os32.midi SEND ",
        "os32.midi RESET ", "os32.midi CLOSE "
    };
    static const char hex[] = "0123456789abcdef";
    char req[24 + 512 * 2];
    u32 len = 0;
    while (verbs[op][len]) {
        req[len] = verbs[op][len];
        len++;
    }
    if (op != MIDI_PROBE)
        for (int shift = 28; shift >= 0; shift -= 4)
            req[len++] = hex[(token >> shift) & 15];
    if (n) req[len++] = ' ';
    for (u32 i = 0; i < n; i++) {
        req[len++] = hex[data[i] >> 4];
        req[len++] = hex[data[i] & 15];
    }
    u32 start = sound_api->get_tick();
    int h;
    do {
        h = retry(sound_api->host_open(req, len), start);
    } while (h == OS32_ERR_AGAIN);
    if (h < 0) return h;
    int rc = response(h, op, start);
    if (!rc && op == MIDI_OPEN) {
        held = h;
        return 0;
    }
    int end = sound_api->host_close(h);
    return rc ? rc : end;
}
