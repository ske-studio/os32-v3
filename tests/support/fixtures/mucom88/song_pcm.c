#include "msg/os32_msg.h"
/* Run the player against the device supply loop with a controllable PCM sink. */
#define main pcm_player_main
#include "userland/cmds/mucom/play.c"
#undef main
#include "soft_opna_contract.h"
int opna_module_need(void) { return 0; }
#include "lib/os32_opna/opna_kernel.h"

#include "sys/hal/sound/snd2_int.h"
#include <setjmp.h>

static struct soft_opna *session;
static jmp_buf exit_app;
static int full_wait, restarting, owner = 1;
static unsigned queued;
int res_owner_get(void) { return owner; }
void *kmemcpy(void *d, const void *s, u32 n) { return memcpy(d,s,n); }

static _Alignas(OPNA_STATE_ALIGN) unsigned char state[OPNA_STATE_BYTES];
static unsigned char ram[OPNA_ADPCM_BYTES], pcm[FM_FRAMES*4];
static unsigned capacity, limit, published, target, attempts;
static int draining, fault, aborted, closed, finite;
static FILE *recording;
static unsigned char expected_ram[OPNA_ADPCM_BYTES];
static size_t upload_size;
static int first_run = 1;

void synth_panic(void) { abort(); }
void rust_eh_personality(void) { abort(); }
int sndl_init(KernelAPI *api) { return 0; }
int sndl_chip_open(const SNDL_ChipReq *r, u32 *h, SNDL_ChipGot *g) { abort(); }
int sndl_chip_read(u32 h,u32 bank,u32 what,u32 reg) { abort(); }
int sndl_chip_write(u32 h,const SND2_RegW *w,u32 n,u32 at) { abort(); }
int sndl_chip_close(u32 h) { abort(); }
static int count(void) { return 1; }
int vfs_stat(const char *path, OS32_Stat *st) { return 0; }
int __wrap_soft_opna_open(struct soft_opna *fm)
{
    static unsigned char pack[262144], decoded[4*sizeof pack];
    FILE *f = fopen("build/out/rhythm.pak","rb");
    if (!f) abort();
    unsigned size = fread(pack,1,sizeof pack,f);
    fclose(f);
    if (session || queued) abort();
    session = fm;
    memset(ram, 0, sizeof ram);
    *fm = (struct soft_opna){.state=state,.opened=1,.pcm=pcm,.pack_phys=1};
    return opna_kernel_init(state,sizeof state,ram,sizeof ram,&fm->irq_level) ||
           opna_rhythm_pack(state,pack,size,decoded,sizeof decoded);
}
void __wrap_soft_opna_release(struct soft_opna *fm) { session = NULL; }
static int run_chip(u32 h)
{
    if (first_run && memcmp(ram, expected_ram, upload_size)) {
        fputs("ADPCM RAM differs\n", stderr);
        abort();
    }
    first_run = 0;
    return snd2_chip_run(h);
}
static int reset_chip(u32 h) { aborted=1; return snd2_chip_reset(h); }
static int close_chip(u32 h)
{
    draining = !aborted;
    target = published + (session->filled ? FM_FRAMES-session->sent : 0);
    if (finite && !fault && session->filled && session->filled < FM_FRAMES)
        memset(session->pcm+4*session->filled,0x55,4*(FM_FRAMES-session->filled));
    return snd2_chip_close(h);
}
int snd2_stream_pos(u32 stream,SND2_Pos *p)
{
    *p = (SND2_Pos){.cap=capacity,.state=SND2_ST_RUN};
    return 0;
}
int snd2_stream_write(u32 stream,const void *data,u32 bytes)
{
    if (restarting && queued == capacity) { full_wait=1; return 0; }
    if (draining && fault && session->sent) return OS32_ERR_IO;
    if (limit < FM_FRAMES && ++attempts%3==0) return 0;
    unsigned frames=bytes/4;
    if (frames>limit) frames=limit;
    if (restarting && frames > capacity-queued) frames=capacity-queued;
    if (restarting) queued+=frames;
    if (!finite && frames>220500-published) frames=220500-published;
    if (draining && session->filled < FM_FRAMES)
        for (unsigned i=0;i<frames;++i)
            if (session->sent+i >= session->filled && memcmp((const u8 *)data+4*i,"\0\0\0",4))
                abort();
    if (fwrite(data,4,frames,recording)!=frames) abort();
    published+=frames;
    return 4*frames;
}
int snd2_stream_start(u32 id) { return 0; }
int snd2_stream_close_interruptible(u32 id,u32 how,const volatile int *stop,int *owned)
{
    if (restarting) {
        if (how != SND2_CLOSE_ABORT || queued != capacity) abort();
        queued = 0;
    } else if (how != (finite && !fault ? SND2_CLOSE_DRAIN : SND2_CLOSE_ABORT)) abort();
    ++closed;
    *owned=0;
    return 0;
}
void *kmemset(void *p,int c,u32 size) { return memset(p,c,size); }
u32 tick_clock_ms(void) { return attempts; }
int exec_sys_yield(void) { return 0; }
static int key(void) { return !finite && published==220500 ? 27 : -1; }
static i32 idle(void)
{
    if (full_wait) longjmp(exit_app, 1);
    return 0;
}

#define IGNORE_OWNER(name) void name(int id) {}
IGNORE_OWNER(install_reclaim_owner)
IGNORE_OWNER(exec_input_owner_exit)
IGNORE_OWNER(io_kapi_owner_exit)
IGNORE_OWNER(kapi_strings_cleanup_owned)
IGNORE_OWNER(exec_db_cleanup_owned)
IGNORE_OWNER(fd_redirect_reset_owned)
IGNORE_OWNER(exec_font_lease_close_owned)
IGNORE_OWNER(vfs_close_owned)
IGNORE_OWNER(pipe_free_owned)
IGNORE_OWNER(shm_free_owned)
IGNORE_OWNER(snd2_reclaim)
IGNORE_OWNER(in2_reclaim)
#include "reclaim.inc"

static const char *cwd(void) { static char path[1024]; return getcwd(path,sizeof path); }

int main(int argc,char **argv)
{
    if (strstr(argv[1], "sampl1.mub")) {
        FILE *bank = fopen("lib/mucom88/mucompcm.bin", "rb");
        if (!bank || fseek(bank, 1024, SEEK_SET)) return 1;
        upload_size = fread(expected_ram, 1, sizeof expected_ram, bank);
        if (!upload_size || ferror(bank) || fclose(bank)) return 1;
    }
    finite=argc==7;
    fault=finite && !strcmp(argv[6],"fault");
    capacity=atoi(argv[3]);
    limit=atoi(argv[4]);
    recording=fopen(argv[5],"wb");
    if (!recording) return 1;
    restarting=finite && !strcmp(argv[6],"restart");
    soft_opna_register();
    KernelAPI api={.sys_isatty = redirected,
                     .kbd_trygetchar=key,.sys_getcwd=cwd,.sys_chdir=chdir,.sys_yield=idle,
        .snd2_dev_count=count,.snd2_dev_info=snd2_chip_dev_info,.snd2_chip_caps=snd2_chip_caps,.snd2_chip_open=snd2_chip_open,
        .snd2_chip_write=snd2_chip_write,.snd2_chip_read=snd2_chip_read,.snd2_chip_run=run_chip,
        .snd2_chip_reset=reset_chip,.snd2_chip_close=close_chip};
    if (restarting) {
        if (!setjmp(exit_app)) {
            pcm_player_main(2,argv,&api);
            return 1;
        }
        exec_reclaim_resources(owner);
        if (session || queued || closed != 1) {
            fputs("MUCOM owner reclaim failed\n", stderr);
            return 1;
        }
        ++owner;
        full_wait=restarting=closed=published=attempts=0;
        first_run=1;
        if (!freopen(argv[5],"wb",recording)) return 1;
    }
    int rc=pcm_player_main(2,argv,&api);
    if (fault && rc!=1) fprintf(stderr,"DRAIN failure lost\n");
    return fclose(recording) || rc!=fault || closed!=1 ||
        (!finite && published!=220500) || (finite && !fault && published!=target);
}
