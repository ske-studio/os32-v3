#include "live.h"
#include "fmvoice.h"
#include "../../../lib/os32_opna/opna.h"

enum { IO = -1, NOSPC = -4, INVAL = -9, CSM = 512 };
typedef struct Event Event;
struct Event {
    Event *next;
    uint32_t at;
    unsigned reg, value;
};
typedef struct {
    uint32_t at;
    unsigned short reg;
    unsigned char value;
} FrameEvent;

struct FmVoice {
    _Alignas(OPNA_STATE_ALIGN) unsigned char state[OPNA_STATE_BYTES];
    unsigned char ram[OPNA_ADPCM_BYTES];
    unsigned char *wave[6];
    FmvMemory mem;
    Event *pending, *audio, *tail;
    FrameEvent *rows;
    unsigned row_count, row_capacity;
    uint32_t tm_us, previous, window_start;
    uint64_t first, limit;
    u32 frame_rate, next_space;
    unsigned timer_rem;
    int closing, external, started;
    unsigned stride, phase;
    int legacy_clock;
};

static uint32_t le32(const unsigned char *p)
{
    return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static int tag(const unsigned char *p, const char *s)
{
    return p[0]==s[0] && p[1]==s[1] && p[2]==s[2] && p[3]==s[3];
}

static int load_wave(FmVoice *v, unsigned ch, const FmvSample *s,
                     uint32_t *frames, uint32_t *rate)
{
    unsigned char h[16];
    uint32_t data = 0, size = 0;
    if (s->length < 12) return INVAL;
    if (s->read_at(s->file, 0, h, 12) != 12) return IO;
    uint32_t riff = le32(h + 4);
    if (!tag(h,"RIFF") || !tag(h+8,"WAVE") || riff < 4 || riff > s->length-8)
        return INVAL;
    uint32_t end = 8 + riff;
    for (uint32_t pos = 12; pos < end;) {
        if (end-pos < 8) return INVAL;
        if (s->read_at(s->file, pos, h, 8) != 8) return IO;
        pos += 8;
        uint32_t n = le32(h+4);
        if (n > end-pos || (n & 1) > end-pos-n) return INVAL;
        if (tag(h,"fmt ")) {
            if (*rate || n < 16) return INVAL;
            if (s->read_at(s->file, pos, h, 16) != 16) return IO;
            *rate = le32(h+4);
            if (le32(h) != 0x00010001 || !*rate || le32(h+12) != 0x00100002 ||
                (uint64_t)*rate * 2 != le32(h+8)) return INVAL;
        } else if (tag(h,"data")) {
            if (data || !n || (n & 1) || n/2 > UINT32_MAX/1024) return INVAL;
            data = pos;
            size = n;
        }
        pos += n + (n & 1);
    }
    if (!data || !*rate) return INVAL;
    v->wave[ch] = v->mem.alloc(size);
    if (!v->wave[ch]) return NOSPC;
    *frames = size/2;
    return s->read_at(s->file, data, v->wave[ch], size) == (int)size ? 0 : IO;
}

static void clear_events(FmVoice *v, Event **head)
{
    while (*head) {
        Event *e = *head;
        *head = e->next;
        v->mem.release(e);
    }
}

void fmv_delete(FmVoice *v)
{
    if (!v) return;
    clear_events(v, &v->pending);
    clear_events(v, &v->audio);
    if (v->rows) v->mem.release(v->rows);
    for (unsigned i=0; i<6; ++i)
        if (v->wave[i]) v->mem.release(v->wave[i]);
    v->mem.release(v);
}

int fmv_new(FmVoice **out, FmvMemory mem, uint32_t now, int external,
            const FmvSample samples[6])
{
    return fmv_new_checked(out, mem, now, external, samples, 0);
}

int fmv_new_checked(FmVoice **out, FmvMemory mem, uint32_t now, int external,
                    const FmvSample samples[6], int *bad_sample)
{
    if (!out || !mem.alloc || !mem.release) return INVAL;
    FmVoice *v = mem.alloc(sizeof *v);
    if (!v) return NOSPC;
    __builtin_memset(v, 0, sizeof *v);
    v->mem = mem;
    v->external = external;
    v->tm_us = now;
    int rc = opna_init(v->state, sizeof v->state, v->ram, sizeof v->ram);
    uint32_t frames[6], rates[6] = {0};
    unsigned count = 0;
    for (unsigned i=0; samples && i<6 && !rc; ++i) {
        if (!samples[i].read_at) continue;
        rc = load_wave(v, i, &samples[i], &frames[i], &rates[i]);
        if (bad_sample && (rc == INVAL || rc == IO)) *bad_sample = i;
        ++count;
    }
    for (unsigned i=0; count==6 && i<6 && !rc; ++i)
        rc = opna_rhythm(v->state, i, v->wave[i], frames[i], rates[i]);
    if (rc) { fmv_delete(v); return rc; }
    *out = v;
    return 0;
}

void fmv_reset(FmVoice *v, uint32_t now)
{
    clear_events(v, &v->pending);
    clear_events(v, &v->audio);
    v->tail = 0;
    v->row_count = 0;
    opna_reset(v->state);
    v->tm_us = now;
    v->started = 0;
}

static void append(FmVoice *v, Event *e)
{
    e->next = 0;
    if (v->tail) v->tail->next = e;
    else v->audio = e;
    v->tail = e;
}

static int before(uint32_t a, uint32_t b)
{
    return (int32_t)(a-b) < 0;
}

int fmv_audio_due(const FmVoice *v, uint32_t until)
{
    return (v->pending && !before(until, v->pending->at)) ||
           (v->audio && !before(until, v->audio->at));
}

static int enqueue(FmVoice *v, uint32_t at, unsigned reg, unsigned value)
{
    Event *e = v->mem.alloc(sizeof *e);
    if (!e) return NOSPC;
    *e = (Event){ .at=at, .reg=reg, .value=value };
    if (v->external) append(v,e);
    else {
        Event **p = &v->pending;
        while (*p && !before(at, (*p)->at)) p = &(*p)->next;
        e->next = *p;
        *p = e;
    }
    return 0;
}

int fmv_write(FmVoice *v, uint32_t at, unsigned reg, unsigned value)
{
    if (!v || reg>511 || value>255) return INVAL;
    return enqueue(v,at,reg,value);
}

int fmv_csm(FmVoice *v, uint32_t at)
{
    if (!v || !v->external) return INVAL;
    return enqueue(v,at,CSM,0);
}

static int advance(FmVoice *v, uint32_t until)
{
    while (before(v->tm_us, until)) {
        unsigned next, step = until-v->tm_us, due;
        opna_next_event(v->state, &next);
        if (next == UINT32_MAX) { v->tm_us = until; break; }
        if (step > 32767) step = 32767;
        if (step > next) step = next;
        /* Reserve before Count so an allocation failure can be retried. */
        Event *e = 0;
        if (step == next && !(e=v->mem.alloc(sizeof *e))) return NOSPC;
        opna_timer_count(v->state+OPNA_TIMER_OFFSET, step, &due);
        v->tm_us += step;
        if (due) {
            *e = (Event){ .at=v->tm_us, .reg=CSM };
            append(v,e);
        } else if (e) v->mem.release(e);
    }
    return 0;
}

static int sync_timer(FmVoice *v, uint32_t now)
{
    v->legacy_clock = 1;
    if (v->external) return 0;
    Event *e;
    while ((e=v->pending) && !before(now,e->at)) {
        int rc = advance(v,e->at);
        if (rc) return rc;
        if ((e->reg >= 0x24 && e->reg <= 0x27) ||
            (e->reg >= 0x2d && e->reg <= 0x2f) || e->reg == 0x110)
            opna_timer_write(v->state + OPNA_TIMER_OFFSET, e->reg, e->value);
        v->pending = e->next;
        append(v,e);
    }
    return advance(v,now);
}

static void consume(FmVoice *v)
{
    Event *e = v->audio;
    if (e->reg == CSM) opna_apply_csm(v->state);
    else if (e->reg == 0x27 || (e->reg >= 0x2d && e->reg <= 0x2f) || e->reg == 0x110) {
        /* The combined write ABI also writes the embedded timer. Isolate
         * that side effect from the authoritative synchronous timer. */
        unsigned char *timer = v->state+OPNA_TIMER_OFFSET;
        unsigned char saved[OPNA_TIMER_BYTES];
        __builtin_memcpy(saved,timer,sizeof saved);
        __builtin_memset(timer, 0, sizeof saved);
        /* Only mode bits 6 and 7 belong to the audio engine at 27h. */
        unsigned value = e->reg == 0x27 ? e->value & 0xc0 : e->value;
        opna_write(v->state, e->reg, value);
        __builtin_memcpy(timer,saved,sizeof saved);
    } else if (e->reg < 0x24 || e->reg > 0x26) {
        opna_write(v->state, e->reg, e->value);
    }
    v->audio = e->next;
    if (!v->audio) v->tail = 0;
    v->mem.release(e);
}

static void flush(FmVoice *v)
{
    while (v->audio) consume(v);
}

int fmv_status(FmVoice *v, uint32_t now, unsigned bank, unsigned *value)
{
    if (!v || bank>1 || !value) return INVAL;
    int rc = sync_timer(v,now);
    if (rc) return rc;
    if (bank) flush(v);
    return opna_status(v->state,bank,value);
}

int fmv_read(FmVoice *v, uint32_t now, unsigned reg, unsigned *value)
{
    if (!v || reg>511 || !value) return INVAL;
    int rc = sync_timer(v,now);
    if (rc) return rc;
    flush(v);
    return opna_read(v->state,reg,value);
}

static void render_to(FmVoice *v, unsigned char **out, unsigned count)
{
    while (count) {
        unsigned n = count > OPNA_MAX_FRAMES ? OPNA_MAX_FRAMES : count;
        opna_render(v->state,*out,n);
        *out += 4*n;
        count -= n;
    }
}

int fmv_render_part(FmVoice *v, uint32_t now, unsigned char *out, uint32_t frames,
                    uint32_t offset, uint32_t count)
{
    if (!v || (count && !out) || count > UINT32_MAX/4 ||
        offset > frames || count > frames-offset) return INVAL;
    int rc = sync_timer(v,now);
    if (rc) return rc;
    if (!count && frames) return 0; /* Timer preparation for a nonempty window. */
    if (!offset) {
        v->window_start = v->started ? v->previous : now;
        v->previous = now;
        v->started = 1;
    }
    if (!count) return 0; /* Empty pump advances the clock and retains audio events. */
    uint32_t start = v->window_start;
    uint32_t span = now-start, cursor = offset;
    while (v->audio && !before(now,v->audio->at)) {
        uint32_t at = v->audio->at, frame = 0;
        if (before(start,at) && span)
            frame = (uint64_t)(at-start)*frames/span;
        if (frame >= frames) frame = frames-1;
        if (frame >= offset+count) break;
        if (frame > cursor) {
            render_to(v,&out,frame-cursor);
            cursor = frame;
        }
        consume(v);
    }
    render_to(v,&out,offset+count-cursor);
    return 0;
}

int fmv_render(FmVoice *v, uint32_t now, unsigned char *out, uint32_t frames)
{
    return fmv_render_part(v, now, out, frames, 0, frames);
}

int sndl_frame_window(u32 handle, uint64_t *first, uint64_t *end, u32 *hz)
{
    FmVoice *v = sndl_frame_voice(handle);
    if (!v || !first || !end || !hz || v->closing || v->stride) return INVAL;
    if (!sndl_frame_owner && (v->audio || v->pending)) return OS32_ERR_BUSY;
    int rc = sndl_frame_claim(handle);
    if (rc) return rc;
    /* Submission already measured this free space. The sole producer can
     * reserve it on its next window; an empty estimate must poll again. */
    if (v->next_space) {
        v->limit = v->first + v->next_space;
        v->next_space = 0;
    }
    if (v->limit == v->first) {
        u32 space;
        rc = sndl_frame_space(&space, &v->frame_rate);
        if (rc) return rc;
        v->limit = v->first + space;
    }
    *first = v->first;
    *end = v->limit;
    *hz = v->frame_rate;
    return 0;
}

static int grow_rows(FmVoice *v)
{
    unsigned capacity = v->row_capacity ? v->row_capacity * 2 : 64;
    if (capacity > UINT32_MAX / sizeof(FrameEvent)) return NOSPC;
    FrameEvent *rows = v->mem.alloc(capacity * sizeof *rows);
    if (!rows) return NOSPC;
    if (v->rows) {
        __builtin_memcpy(rows, v->rows, v->row_count * sizeof *rows);
        v->mem.release(v->rows);
    }
    v->rows = rows;
    v->row_capacity = capacity;
    return 0;
}

int sndl_frame_write(u32 handle, const SND2_RegW *w, u32 n, uint64_t frame)
{
    FmVoice *v = sndl_frame_voice(handle);
    if (!v || handle != sndl_frame_owner || v->stride || v->closing || n > 256 || (n && !w) ||
        frame < v->first || frame >= v->limit) return INVAL;
    unsigned offset = frame - v->first;
    if (v->row_count && offset < v->rows[v->row_count-1].at) return INVAL;
    for (unsigned i = 0; i < n; ++i) if (w[i].bank > 1) return INVAL;
    for (unsigned i = 0; i < n; ++i) {
        if (v->row_count == v->row_capacity && grow_rows(v))
            return i ? (int)i : NOSPC;
        v->rows[v->row_count++] = (FrameEvent){offset, 256*w[i].bank+w[i].reg, w[i].val};
    }
    return n;
}

int sndl_frame_commit(u32 handle, uint64_t end)
{
    FmVoice *v = sndl_frame_voice(handle);
    if (!v || handle != sndl_frame_owner || v->stride || v->closing || end <= v->first || end > v->limit ||
        (v->row_count && v->rows[v->row_count-1].at >= end-v->first)) return INVAL;
    unsigned char *out = sndl_frame_buffer();
    unsigned stride = v->frame_rate == 22050 ? 2 : 1;
    unsigned row = 0;
    unsigned frames = end - v->first;
    for (unsigned i = 0; i < frames; ++i) {
        while (row < v->row_count && v->rows[row].at == i) {
            FrameEvent *e = &v->rows[row++];
            opna_write(v->state, e->reg, e->value);
        }
        unsigned char discarded[4];
        for (unsigned j = 0; j < stride; ++j) {
            unsigned irq;
            opna_render(v->state, j ? discarded : out + 4 * i, 1);
            v->timer_rem += 1000000;
            opna_count(v->state, v->timer_rem / 44100, &irq);
            v->timer_rem %= 44100;
        }
    }
    v->row_count = 0;
    v->first = v->limit = end;
    sndl_frame_buffered(frames);
    u32 room, hz;
    int rc = sndl_frame_space(&room, &hz);
    if (!rc) v->next_space = room;
    return rc;
}

int fmv_frame_stop(FmVoice *v, int abort)
{
    if (!abort && (v->audio || v->row_count)) return INVAL;
    v->closing = 1;
    if (abort) {
        v->row_count = 0;
        clear_events(v, &v->pending);
        clear_events(v, &v->audio);
        v->tail = 0;
    }
    return 0;
}

int sndl_adpcm_write(u32 handle, const unsigned char *data, u32 count)
{
    FmVoice *v = sndl_frame_voice(handle);
    if (!v || (count && !data)) return OS32_ERR_INVAL;
    if ((sndl_frame_owner && !v->stride) || v->pending || v->audio) return OS32_ERR_BUSY;
    if (v->stride) return opna_sync_adpcm_write(v->state, data, count);
    return opna_adpcm_write(v->state, data, count);
}

int sndl_clock_begin(u32 handle, u32 *rate)
{
    FmVoice *v = sndl_frame_voice(handle);
    if (!v || !rate || sndl_frame_owner || v->pending || v->audio || v->legacy_clock)
        return OS32_ERR_INVAL;
    int rc = sndl_frame_claim(handle);
    if (rc) return rc;
    *rate = sndl_pcm_rate();
    v->stride = *rate == 22050 ? 2 : 1;
    return 0;
}

static FmVoice *clock_voice(u32 handle)
{
    FmVoice *v = sndl_frame_voice(handle);
    return v && v->stride && handle == sndl_frame_owner ? v : 0;
}

int sndl_sync_write(u32 handle, u32 reg, u32 value)
{
    FmVoice *v = clock_voice(handle);
    if (!v || reg > 511 || value > 255) return INVAL;
    return opna_sync_write(v->state, reg, value);
}

int sndl_sync_read(u32 handle, u32 reg, u32 status, u32 *value)
{
    FmVoice *v = clock_voice(handle);
    if (!v || reg > 511 || status > 1 || !value) return INVAL;
    unsigned data;
    int edge = opna_sync_read(v->state, reg, status, &data);
    *value = data;
    return edge;
}

int sndl_clock_render(u32 handle, unsigned char *pcm, u32 room, u32 *samples, u32 *frames)
{
    FmVoice *v = clock_voice(handle);
    if (!v || !pcm || !room || room > 256 || !samples || !frames) return INVAL;
    unsigned edge;
    unsigned used = opna_render_span(v->state, pcm, room * v->stride + v->phase,
                                    v->stride, v->phase, &edge);
    *samples = used;
    *frames = (used + v->stride - 1 - v->phase) / v->stride;
    v->phase = (v->phase + used) % v->stride;
    return edge;
}

int sndl_clock_submit(u32 handle, const unsigned char *pcm, u32 frames)
{
    if (!clock_voice(handle) || !pcm || !frames || frames > 256) return INVAL;
    return sndl_pcm_submit(pcm, frames);
}
