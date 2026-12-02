/* Run the player against the device supply loop with a controllable PCM sink. */
#define main pcm_player_main
#include "userland/cmds/mucom/play.c"
#undef main
#include "soft_opna_contract.h"
#include "lib/os32_opna/opna_kernel.h"

static struct soft_opna fm;
static _Alignas(OPNA_STATE_ALIGN) unsigned char state[OPNA_STATE_BYTES];
static unsigned char ram[OPNA_ADPCM_BYTES], pcm[FM_FRAMES*4];
static unsigned capacity, limit, published, pending, target, attempts;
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
static int info(u32 i, SND2_DevInfo *d)
{
    *d = (SND2_DevInfo){.dev=7,.kind=SND2_KIND_FM,.flags=SND2_DEV_SOFT_CPU};
    return 0;
}
static int caps(u32 i,SND2_ChipCaps *c,u32 bytes)
{
    *c = (SND2_ChipCaps){.chip=SND2_CHIP_OPNA,.fm_ch=6,.ssg_ch=3,.banks=2,
        .flags=SND2_CHF_ADPCM|SND2_CHF_TIMER|SND2_CHF_RHYTHM,.adpcm_bytes=sizeof ram};
    return 0;
}
static int open_chip(u32 dev,u32 *handle)
{
    static unsigned char pack[262144], decoded[4*sizeof pack];
    FILE *f = fopen("build/out/rhythm.pak","rb");
    if (!f) abort();
    unsigned size = fread(pack,1,sizeof pack,f);
    fclose(f);
    fm = (struct soft_opna){.state=state,.opened=1,.pcm=pcm};
    *handle = 1;
    return opna_kernel_init(state,sizeof state,ram,sizeof ram,&fm.irq_level) ||
           opna_rhythm_pack(state,pack,size,decoded,sizeof decoded);
}
static int write_chip(u32 h,const SND2_RegW *w,u32 n)
{
    for (unsigned i=0;i<n;++i)
        pending |= opna_kernel_write(state,256*w[i].bank+w[i].reg,w[i].val,&fm.irq_level);
    return n;
}
static int read_chip(u32 h,u32 bank,u32 what,u32 reg)
{
    unsigned value;
    pending |= opna_kernel_read(state,256*bank+reg,what==1,&value,&fm.irq_level);
    return value;
}
static int run_chip(u32 h)
{
    if (first_run && memcmp(ram, expected_ram, upload_size)) {
        fputs("ADPCM RAM differs\n", stderr);
        abort();
    }
    first_run = 0;
    if (!pending) return soft_opna_supply(&fm);
    unsigned edge = pending;
    pending = 0;
    return edge;
}
static int reset_chip(u32 h) { aborted=1; return soft_opna_finish(&fm,0); }
static int close_chip(u32 h)
{
    draining = !aborted;
    target = published + (fm.filled ? FM_FRAMES-fm.sent : 0);
    if (finite && !fault && fm.filled && fm.filled < FM_FRAMES)
        memset(fm.pcm+4*fm.filled,0x55,4*(FM_FRAMES-fm.filled));
    return soft_opna_finish(&fm,1);
}
int snd2_stream_pos(u32 stream,SND2_Pos *p)
{
    *p = (SND2_Pos){.cap=capacity,.state=SND2_ST_RUN};
    return 0;
}
int snd2_stream_write(u32 stream,const void *data,u32 bytes)
{
    if (draining && fault && fm.sent) return OS32_ERR_IO;
    if (limit < FM_FRAMES && ++attempts%3==0) return 0;
    unsigned frames=bytes/4;
    if (frames>limit) frames=limit;
    if (!finite && frames>220500-published) frames=220500-published;
    if (draining && fm.filled < FM_FRAMES)
        for (unsigned i=0;i<frames;++i)
            if (fm.sent+i >= fm.filled && memcmp((const u8 *)data+4*i,"\0\0\0",4))
                abort();
    if (fwrite(data,4,frames,recording)!=frames) abort();
    published+=frames;
    return 4*frames;
}
int snd2_stream_start(u32 id) { return 0; }
int snd2_stream_close_interruptible(u32 id,u32 how,const volatile int *stop,int *owned)
{
    if (how != (finite && !fault ? SND2_CLOSE_DRAIN : SND2_CLOSE_ABORT)) abort();
    ++closed;
    *owned=0;
    return 0;
}
void *kmemset(void *p,int c,u32 size) { return memset(p,c,size); }
u32 tick_clock_ms(void) { return attempts; }
int exec_sys_yield(void) { return 0; }
static int key(void) { return !finite && published==220500 ? 27 : -1; }
static i32 idle(void) { return 0; }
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
    KernelAPI api={.kbd_trygetchar=key,.sys_getcwd=cwd,.sys_chdir=chdir,.sys_yield=idle,
        .snd2_dev_count=count,.snd2_dev_info=info,.snd2_chip_caps=caps,.snd2_chip_open=open_chip,
        .snd2_chip_write=write_chip,.snd2_chip_read=read_chip,.snd2_chip_run=run_chip,
        .snd2_chip_reset=reset_chip,.snd2_chip_close=close_chip};
    int rc=pcm_player_main(2,argv,&api);
    if (fault && rc!=1) fprintf(stderr,"DRAIN failure lost\n");
    return fclose(recording) || rc!=fault || closed!=1 ||
        (!finite && published!=220500) || (finite && !fault && published!=target);
}
