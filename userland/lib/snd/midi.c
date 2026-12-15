#include "midi_int.h"

static u32 current, serial;
static u8 running;

int sndl_midi_count(void)
{
    return current || !midi_request(MIDI_PROBE, 0, 0);
}

int sndl_midi_info(u32 i, SNDL_MidiInfo *o)
{
    if (i || !o || o->size != sizeof *o) return OS32_ERR_INVAL;
    if (!current) {
        int rc = midi_request(MIDI_PROBE, 0, 0);
        if (rc) return rc;
    }
    *o = (SNDL_MidiInfo){sizeof *o, 1, "Host MIDI"};
    return 0;
}

int sndl_midi_open(u32 i, u32 *h)
{
    if (i || !h) return OS32_ERR_INVAL;
    if (current) return OS32_ERR_BUSY;
    int rc = midi_request(MIDI_PROBE, 0, 0);
    if (!rc) rc = midi_request(MIDI_OPEN, 0, 0);
    if (rc) return rc;
    *h = current = ++serial;
    running = 0;
    return 0;
}

static int finish(int rc)
{
    current = 0;
    return midi_release(rc);
}

static int unsupported(u8 status)
{
    return (status >> 4) == 10 || (status >> 4) == 13 || status >= 0xf0;
}

int sndl_midi_long(u32 h, const void *p, u32 n)
{
    const u8 *bytes = p;
    u8 status = running;
    if (!h || h != current || !p || !n || n > 512) return OS32_ERR_INVAL;
    for (u32 i = 0; i < n; i++)
        if (bytes[i] >= 0xf0) return OS32_ERR_NOSYS;
    for (u32 i = 0; i < n;) {
        if (bytes[i] >= 0x80) status = bytes[i++];
        if (!status) return OS32_ERR_INVAL;
        if (unsupported(status)) return OS32_ERR_NOSYS;
        u32 count = (status >> 4) == 12 ? 1 : 2;
        if (n - i < count) return OS32_ERR_INVAL;
        while (count--)
            if (bytes[i++] >= 0x80) return OS32_ERR_INVAL;
    }
    int rc = midi_request(MIDI_SEND, bytes, n);
    if (rc == 400) return OS32_ERR_INVAL;
    if (rc == 501) return OS32_ERR_NOSYS;
    if (rc) return finish(rc);
    running = status;
    return 0;
}

int sndl_midi_short(u32 h, u32 msg, u32 at_us)
{
    u8 bytes[] = {msg, msg >> 8, msg >> 16};
    if (!h || h != current) return OS32_ERR_INVAL;
    if (at_us) return OS32_ERR_NOSYS;
    if (bytes[0] < 0x80) return OS32_ERR_INVAL;
    if (unsupported(bytes[0])) return OS32_ERR_NOSYS;
    int program = (bytes[0] >> 4) == 12;
    if (msg >> 24 || bytes[1] >= 0x80 || bytes[2] >= 0x80 || (program && bytes[2]))
        return OS32_ERR_INVAL;
    return sndl_midi_long(h, bytes, program ? 2 : 3);
}

int sndl_midi_reset(u32 h)
{
    if (!h || h != current) return OS32_ERR_INVAL;
    int rc = midi_request(MIDI_RESET, 0, 0);
    if (rc) return finish(rc);
    running = 0;
    return 0;
}

int sndl_midi_close(u32 h)
{
    if (!h || h != current) return OS32_ERR_INVAL;
    return finish(midi_request(MIDI_CLOSE, 0, 0));
}
