#include "userland/lib/snd/pump.c"
#include "userland/lib/snd/chip.c"
#include "userland/lib/snd/fmvoice.c"
#include "../fm_control/check.h"

static FmVoice voice;
static uint32_t pool[4096];
static unsigned used, quota, level, mode, elapsed, ticks, writes;
enum { NORMAL, STALLED, ESCAPE, SLOW_WRITE };
static void *blocks[sizeof pool / sizeof pool[0]];
static unsigned live, rendered;
static uint64_t origin;
static unsigned timer_a, drain_case, caller_turn;
static unsigned played, accepted, capacity, batch, step_ms, stop_mode, closed, running;
static uint64_t us;
enum Fault { NO_FAULT, POSITION, SUBMIT, START };
static enum Fault fault;
static unsigned positions;
KernelAPI *sound_api;

static void *event_alloc(uint32_t bytes)
{
    unsigned words = (bytes + 3) / 4;
    if (words > quota-used) return 0;
    used += words;
    void *block = &pool[used-words];
    blocks[live++] = block;
    return block;
}
static void release(void *p)
{
    if (p == &voice) return; /* The fixture supplies the voice itself. */
    for (unsigned i = 0; i < live; ++i) {
        if (blocks[i] == p) {
            blocks[i] = blocks[--live];
            return;
        }
    }
    check(0, "invalid frame storage release");
}
static void check_storage(void)
{
    check(live == (voice.rows != 0) && (!live || blocks[0] == voice.rows),
          "live frame storage");
}
int opna_write(void *state, unsigned reg, unsigned val)
{
    static const unsigned timer_regs[] = {0x24, 0x25, 0x27};
    static const unsigned timer_vals[] = {255, 3, 0x81};
    unsigned expected_reg = writes < 3 ? timer_regs[writes] : writes == 257 ? 0x27 : 0;
    unsigned expected_val = writes < 3 ? timer_vals[writes] : writes < 256 ? writes :
                            writes == 256 ? 77 : 0;
    uint64_t frame = origin + rendered / (44100 / rate);
    check(writes < 259 && frame == origin + (writes < 257 ? 44 : 513) &&
          reg == expected_reg && val == expected_val, "applied frame register sequence");
    if (reg == 0x24) timer_a = (timer_a & 3) | (val << 2);
    else if (reg == 0x25) timer_a = (timer_a & ~3U) | (val & 3);
    else if (reg == 0x27) mode = val;
    else level = val;
    ++writes;
    return 0;
}
int opna_count(void *state, unsigned delta, unsigned *irq)
{
    elapsed += delta;
    if (mode == 0x81 && timer_a == 1023) ticks += delta;
    return 0;
}
int opna_render(void *state, unsigned char *out, unsigned frames)
{
    check(frames == 1, "render stride");
    ++rendered;
    out[0] = level;
    out[1] = mode;
    out[2] = ticks;
    out[3] = elapsed;
    return 0;
}
unsigned opna_render_span(void *state, unsigned char *out, unsigned limit,
                          unsigned stride, unsigned phase, unsigned *rem)
{
    /* Odd-length intervals exercise the caller's half-rate cursor. */
    unsigned n = limit < 7 ? limit : 7;
    for (unsigned i = 0; i < n; ++i) {
        unsigned char discarded[4];
        unsigned irq;
        if ((i + phase) % stride == 0) {
            opna_render(state, out, 1);
            out += 4;
        } else {
            opna_render(state, discarded, 1);
        }
        *rem += 1000000;
        opna_count(state, *rem / 44100, &irq);
        *rem %= 44100;
    }
    return n;
}
static int position(u32 id, SND2_Pos *pos)
{
    ++positions;
    if (fault == POSITION) return OS32_ERR_IO;
    *pos = (SND2_Pos){.cap=capacity, .played=played, .time_ms=(u32)(us/1000),
                       .state=running ? SND2_ST_RUN : SND2_ST_IDLE};
    return 0;
}
static int start(u32 id)
{
    if (fault == START) return OS32_ERR_IO;
    running = 1;
    return 0;
}
static int publish(u32 id, const void *data, u32 bytes)
{
    check(!voice.closing || drain_case == STALLED || drain_case == ESCAPE || stop_mode == SND2_CLOSE_DRAIN, "stop submitted suffix");
    if (fault == SUBMIT) return OS32_ERR_IO;
    const unsigned char *p = data;
    unsigned n = bytes / 4;
    /* The final block can be ready while the device accepts zero bytes.
     * Release the stall on the next drain turn. */
    if (voice.closing && (drain_case == STALLED || drain_case == ESCAPE)) return 0;
    if (voice.closing && drain_case == SLOW_WRITE) n = 1;
    if (voice.closing == 0 && accepted + n == 514) return 0;
    if (n > batch) n = batch;
    for (unsigned i = 0; i < n; ++i, ++accepted, p += 4) {
        unsigned t = accepted * 1000000ULL / rate;
        unsigned active = accepted >= 44 && accepted < 513;
        check(p[0] == (active ? 77 : 0) && p[1] == (active ? 0x81 : 0) &&
              p[3] == (unsigned char)t, "frame PCM position");
        unsigned until = accepted >= 513 ? 513000000 / rate : t;
        check(p[2] == (unsigned char)(accepted >= 44 ? until - 44000000 / rate : 0),
              "timer frame position");
    }
    return 4*n;
}
static int close_pcm(u32 id, u32 how)
{
    check(how == stop_mode && sent == buffered, "stop suffix");
    if (how == SND2_CLOSE_ABORT) {
        check(!voice.row_count && !voice.audio && !voice.pending && voice.closing, "stop queued events");
        accepted = played;
    }
    else played = accepted;
    ++closed;
    return 0;
}
static i32 next_turn(void)
{
    check(!voice.closing || caller_turn, "cooperative drain");
    us += step_ms * 1000;
    unsigned retired = us*rate/1000000 - (us-step_ms*1000)*rate/1000000;
    if (voice.closing && drain_case == STALLED) retired = 1;
    if (voice.closing && drain_case == SLOW_WRITE) retired = 0;
    played += retired < accepted-played ? retired : accepted-played;
    return 0;
}
static void song(unsigned interval, unsigned room, unsigned short_write, int abort, unsigned output_rate)
{
    static KernelAPI api = {.snd2_stream_pos=position, .snd2_stream_write=publish,
        .snd2_stream_start=start, .snd2_stream_close=close_pcm, .sys_yield=next_turn};
    sound_api = &api;
    voice = (FmVoice){.mem={event_alloc, release}};
    slots[0] = (Chip){.id=1,.fm=&voice};
    rate=output_rate; refs=1; written=sent=buffered=accepted=played=0;
    rendered=closed=used=timer_a=elapsed=mode=level=ticks=writes=running=0;
    capacity=0; batch=short_write; step_ms=interval; quota=4096;
    us=UINT32_MAX-1000; stop_mode=abort ? SND2_CLOSE_ABORT : SND2_CLOSE_DRAIN;
    uint64_t f,e;
    u32 hz;
    check(!sndl_frame_window(1,&f,&e,&hz) && !f && !e && hz==output_rate, "full queue");
    origin = interval == 10 ? UINT32_MAX-30ULL : 0;
    voice.first=voice.limit=origin;
    capacity=room;
    for (unsigned turn=0; turn<200; ++turn) {
        next_turn();
        check(!sndl_frame_window(1,&f,&e,&hz), "window");
        check(f>=origin && e>=f && e-f<=capacity, "64-bit frame cursor");
        e-=origin; f-=origin;
        if (e==f) continue;
        if (f<=44 && e>44) {
            SND2_RegW row[256] = {{0,0x24,255},{0,0x25,3},{0,0x27,0x81}};
            for (unsigned i=3;i<256;++i) row[i].val=i;
            quota=0;
            check(sndl_frame_write(1,row,256,origin+44)==NOSPC && !voice.row_count &&
                  !voice.rows && !live, "initial register allocation");
            quota=256;
            int n=sndl_frame_write(1,row,256,origin+44);
            check(n>0 && n<256, "short register count");
            check_storage();
            quota=4096;
            check(sndl_frame_write(1,row+n,256-n,origin+44)==256-n,"register suffix");
            check_storage();
            row[0]=(SND2_RegW){.val=77};
            check(sndl_frame_write(1,row,1,origin+44)==1 && !writes, "same frame supply");
            check_storage();
        }
        if (f<=513 && e>513) {
            if (f>44) quota=used; /* A consumed window supplies storage. */
            SND2_RegW mute[2]={{0,0x27,0},{0,0,0}};
            check(sndl_frame_write(1,mute,2,origin+513)==2, "final silence");
            e=514;
        }
        if (abort && accepted) {
            SND2_RegW future = {.val=99};
            check(sndl_frame_write(1,&future,1,origin+e-1)==1, "pending stop event");
            break;
        }
        FrameEvent *storage = voice.rows;
        check(!sndl_frame_commit(1,origin+e),"commit");
        check_storage();
        check(voice.rows == storage, "commit retained storage");
        if (e==514 || (abort==2 && sent<buffered)) break;
    }
    unsigned how = stop_mode;
    int abort_drain = drain_case == STALLED || drain_case == ESCAPE;
    if (abort_drain) stop_mode = SND2_CLOSE_ABORT;
    unsigned last_progress = 0;
    int rc = sndl_frame_close(1,how);
    if (drain_case != NORMAL) check(rc == OS32_ERR_AGAIN && !closed, "cooperative drain");
    for (unsigned i=1; rc==OS32_ERR_AGAIN; ++i) {
        check(i <= 600, "drain deadline");
        unsigned previous = played;
        caller_turn = 1;
        next_turn();
        caller_turn = 0;
        if (played != previous) last_progress = i;
        rc = sndl_frame_close(1,drain_case == ESCAPE ? SND2_CLOSE_ABORT : how);
        if (drain_case == STALLED) {
            int expected = (i-last_progress)*step_ms < 100 ? OS32_ERR_AGAIN : OS32_ERR_TIMEOUT;
            check(rc == expected, "drain deadline");
        }
    }
    check(rc == (drain_case == STALLED ? OS32_ERR_TIMEOUT : 0), "drain result");
    check(!live, "frame storage after close");
    check(closed && !refs && !sndl_frame_owner,"close");
    check((abort || abort_drain) ? accepted==played : (played==514 && writes==259), "end frame");
}
/* The ordinary song fixture leaves the mock HAL installed. */
static void failed_window(enum Fault error, int first_claim)
{
    uint64_t first, end;
    u32 hz;
    refs = 1;
    slots[0] = (Chip){.id=1, .fm=&voice};
    voice = (FmVoice){.mem={event_alloc,release}};
    origin = played = accepted = sent = buffered = written = 0;
    level = mode = ticks = elapsed = rendered = writes = used = running = 0;
    stop_mode = SND2_CLOSE_ABORT;
    rate = 44100;
    quota = 4096;
    capacity = 80;
    batch = 1;
    fault = first_claim ? error : NO_FAULT;
    int rc = sndl_frame_window(1, &first, &end, &hz);
    if (first_claim) {
        check(rc == OS32_ERR_IO && !rendered && !accepted, "first claim error");
    } else {
        SND2_RegW row = {0,0x24,255};
        check(!rc && first == 0 && end == 80, "next claim");
        check(sndl_frame_write(1,&row,1,44)==1, "prefix register");
        check(sndl_frame_close(1,SND2_CLOSE_DRAIN)==INVAL, "uncommitted drain");
        check(sndl_frame_commit(1,44)==INVAL && !rendered && !writes, "invalid commit consumed");
        if (error == START) fault = error;
        rc = sndl_frame_commit(1,64);
        if (error != START) {
            check(!rc, "short publish");
            fault = error;
            rc = sndl_frame_window(1,&first,&end,&hz);
        }
        check(rc == OS32_ERR_IO && voice.first == 64 && rendered == 64 &&
              writes == 1 && accepted == 1 && sent == 1, "failed submit prefix");
    }
    check(!sndl_frame_close(1,SND2_CLOSE_ABORT) && !refs && !sndl_frame_owner &&
          !buffered && !accepted && !live, "failed window abort");
    fault = NO_FAULT;
}

static void reserved_space(void)
{
    uint64_t first, end;
    u32 hz;
    refs = 1;
    slots[0] = (Chip){.id=1, .fm=&voice};
    voice = (FmVoice){.mem={event_alloc,release}};
    written = rendered = accepted = played = sent = buffered = elapsed = level = mode = ticks = 0;
    batch = capacity = 64;
    check(!sndl_frame_window(1,&first,&end,&hz) && end == 64, "reserve window");
    check(!sndl_frame_commit(1,4), "reserve prefix");
    unsigned previous = positions;
    check(!sndl_frame_window(1,&first,&end,&hz) && first == 4 && end == 64 &&
          positions == previous, "redundant position query");
    check(!sndl_frame_close(1,SND2_CLOSE_ABORT), "reserved window abort");
}
void _start(void)
{
    song(2,512,512,0,44100);
    song(10,44,13,0,44100);
    song(10,512,13,1,44100);
    song(2,512,13,2,44100);
    song(2,257,13,0,44100);
    song(10,44,13,0,22050);
    drain_case = STALLED;
    song(10,512,512,0,44100);
    drain_case = ESCAPE;
    song(10,512,512,0,44100);
    drain_case = SLOW_WRITE;
    song(10,1024,512,0,44100);
    failed_window(POSITION, 1);
    failed_window(POSITION, 0);
    failed_window(SUBMIT, 0);
    failed_window(START, 0);
    reserved_space();
    passed();
}
