#include "userland/lib/snd/fmvoice.c"
#include "tests/support/fixtures/fm_control/check.h"
static FmVoice chip, reference;
static unsigned char scratch_pcm[4096], expected[4096];
static uint32_t arena[1024];
static unsigned count, capacity, rate, first_pcm, nonzero;
u32 sndl_frame_owner;
static void *allocate(uint32_t bytes) { unsigned words=(bytes+3)/4; check(count+words<=1024,"event arena"); count+=words; return &arena[count-words]; }
static void release(void *p) {}
FmVoice *sndl_frame_voice(u32 h) { return h==1 ? &chip : 0; }
int sndl_frame_claim(u32 h) { sndl_frame_owner=h; return 0; }
int sndl_frame_space(u32 *space,u32 *hz) { *space=capacity; *hz=rate; return 0; }
unsigned char *sndl_frame_buffer(void) { return scratch_pcm; }
void sndl_frame_buffered(u32 frames)
{
    for (unsigned i=0;i<frames*4;++i) {
        check(scratch_pcm[i]==expected[first_pcm*4+i],"actual OPNA sample");
        if (scratch_pcm[i] && first_pcm+i/4>=44) ++nonzero;
    }
    first_pcm+=frames;
}
static void write_both(unsigned frame,unsigned reg,unsigned value)
{
    SND2_RegW w={.reg=reg,.val=value};
    check(sndl_frame_write(1,&w,1,frame)==1,"queue");
    check(!opna_write(reference.state,reg,value),"reference register");
}
static void exercise(unsigned room,unsigned hz)
{
    capacity=room; rate=hz; first_pcm=count=nonzero=sndl_frame_owner=0;
    chip=(FmVoice){.mem={allocate,release}};
    check(!opna_init(chip.state,sizeof chip.state,chip.ram,sizeof chip.ram),"initialize");
    check(!opna_init(reference.state,sizeof reference.state,reference.ram,sizeof reference.ram),"reference");
    unsigned rem=0;
    while (first_pcm<1024) {
        uint64_t f,e;
        u32 output_rate;
        check(!sndl_frame_window(1,&f,&e,&output_rate),"window");
        if (e>1024) e=1024;
        for (unsigned i=f;i<e;++i) {
            if (!i) {
                for (unsigned ch=0;ch<4;++ch) {
                    write_both(i,0x32+4*ch,1);
                    write_both(i,0x42+4*ch,0);
                    write_both(i,0x52+4*ch,31);
                }
                write_both(i,0xb2,7); write_both(i,0xb6,192);
                write_both(i,0xa6,0x22); write_both(i,0xa2,0x90);
                write_both(i,0x24,250); write_both(i,0x25,3);
            }
            if (i==44) write_both(i,0x27,0x81);
            if (i==777) write_both(i,0x27,0);
            for (unsigned j=0;j<44100/hz;++j) {
                unsigned char discarded[4];
                opna_render(reference.state,j ? discarded : expected+4*i,1);
                rem+=1000000;
                unsigned us=rem/44100;
                rem%=44100;
                while (us) {
                    unsigned next,irq;
                    opna_next_event(reference.state,&next);
                    unsigned step=next<us ? next : us;
                    opna_count(reference.state,step,&irq);
                    us-=step;
                }
            }
        }
        check(!sndl_frame_commit(1,e),"commit");
    }
    check(nonzero,"audible Timer A CSM");
}
void synth_panic(void) { check(0,"OPNA panic"); __builtin_unreachable(); }
void _start(void) { exercise(512,44100); exercise(37,44100); exercise(29,22050); passed(); }
