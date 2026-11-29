/* Run the guest player with a synchronous PCM sink. The write limit and the
 * capacity differ so the live frame producer must retain partial submissions. */
#define main pcm_player_main
#include "userland/cmds/mucom/play.c"
#undef main

/* The host core archive references this symbol even with panic=abort. */
void rust_eh_personality(void) { abort(); }

static unsigned published, output_hz, capacity, write_limit;
static int started;
static FILE *recording;

static int device_count(void) { return 1; }
static int device_info(u32 id, SND2_DevInfo *info)
{
    *info = (SND2_DevInfo){.kind=SND2_KIND_PCM_OUT, .flags=SND2_DEV_SOFT_CPU | SND2_DEV_FM_SOFT};
    return 0;
}
static int device_caps(u32 id, SND2_Caps *caps, u32 size)
{
    *caps = (SND2_Caps){.fmt_count=1, .fmt={{output_hz,16,2,SND2_ENC_S16LE,0}}};
    return 0;
}
static int open_stream(const SND2_StreamDesc *desc, u32 *stream) { *stream=1; return 0; }
static int start_stream(u32 id) { started=1; return 0; }
static int close_stream(u32 id, u32 how) { return 0; }
static int position(u32 id, SND2_Pos *pos)
{
    unsigned remaining = 10 * output_hz - published;
    *pos = (SND2_Pos){.cap=remaining < capacity ? remaining : capacity,
                      .written=published, .played=published,
                      .state=started ? SND2_ST_RUN : SND2_ST_IDLE};
    return 0;
}
static int publish(u32 id, const void *pcm, u32 bytes)
{
    if (bytes > write_limit * 4) bytes = write_limit * 4;
    if (bytes % 4 || bytes / 4 > 10 * output_hz - published ||
        fwrite(pcm,1,bytes,recording) != bytes) abort();
    published += bytes / 4;
    return bytes;
}
static int now(u32 *lo, u32 *hi)
{
    static u32 ticks;
    *lo = ++ticks;
    *hi = 0;
    return 0;
}
static void *allocate(u32 bytes) { return malloc(bytes); }
static int key(void) { return published == 10 * output_hz ? 27 : -1; }
static i32 idle(void) { return 0; }
static const char *cwd(void) { static char path[1024]; return getcwd(path,sizeof path); }

int __real_open(const char *, int, ...);
int __wrap_open(const char *path, int flags, ...)
{
    const char prefix[] = "/sys/share/mucom88/rhythm/";
    if (strncmp(path,prefix,sizeof prefix-1) == 0) {
        char local[128];
        snprintf(local,sizeof local,"lib/mucom88/rhythm/%s",path+sizeof prefix-1);
        return __real_open(local,flags);
    }
    return __real_open(path,flags);
}

int main(int argc, char **argv)
{
    if (argc != 6) return 2;
    output_hz = atoi(argv[2]);
    capacity = atoi(argv[3]);
    write_limit = atoi(argv[4]);
    recording = fopen(argv[5],"wb");
    if (!recording) return 1;
    KernelAPI api = {.mem_alloc=allocate, .mem_free=free, .sys_time_now=now,
        .kbd_trygetchar=key, .sys_getcwd=cwd, .sys_chdir=chdir, .sys_yield=idle,
        .snd2_dev_count=device_count, .snd2_dev_info=device_info, .snd2_caps=device_caps,
        .snd2_stream_open=open_stream, .snd2_stream_write=publish, .snd2_stream_pos=position,
        .snd2_stream_close=close_stream, .snd2_stream_start=start_stream};
    int rc = pcm_player_main(2,argv,&api);
    return fclose(recording) || rc || published != 10 * output_hz;
}

#ifdef MUCOM_REFERENCE_UPLOAD
/* Replay the reference upload through the timestamped register queue. */
int sndl_adpcm_write(u32 handle, const unsigned char *data, u32 count)
{
    extern KernelAPI *sound_api;
    struct player player = {.api=sound_api, .chip=handle};
    while (count) {
        SND2_RegW rows[64];
        unsigned n = count < 64 ? count : 64;
        for (unsigned i = 0; i < n; ++i)
            rows[i] = (SND2_RegW){1,8,*data++,0};
        if (upload_chunk(&player, rows, n)) return -1;
        count -= n;
    }
    return 0;
}
#endif
