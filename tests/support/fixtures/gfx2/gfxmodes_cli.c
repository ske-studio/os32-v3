#include "userland/lib/gfx/v2/gx_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
static int live, writes, fail;
static char value[32]="640x480-16bpp@60";
static int count(void){return 1;}
static int info(u32 a,GFX2_AdapterInfo *p){*p=(GFX2_AdapterInfo){.flags=GFX2_AF_ACTIVE,.heads=2,.connectors=4};return 0;}
static int connector(u32 a,u32 c,GFX2_ConnectorInfo *p){
    if (!c) *p=(GFX2_ConnectorInfo){.preferred_mode_id=2,.type=GFX2_CONN_VGA};
    if (c==1) *p=(GFX2_ConnectorInfo){.preferred_mode_id=9,.possible_heads=2,.type=GFX2_CONN_DVI_I,
        .status=GFX2_CONN_ON,.monitor_name="KH245V",.range_src=GFX2_RANGE_EDID,.edid_blocks=1,
        .h_min_khz=30,.h_max_khz=83,.v_min_hz=48,.v_max_hz=76,.pixclk_max_khz=170000};
    if (c==2) *p=(GFX2_ConnectorInfo){.type=GFX2_CONN_TV_SVIDEO,.status=GFX2_CONN_ON};
    if (c==3) *p=(GFX2_ConnectorInfo){.type=GFX2_CONN_DVI_I,.status=GFX2_CONN_OFF};
    return 0;
}
static int head(u32 a,u32 h,GFX2_HeadInfo *p){*p=(GFX2_HeadInfo){.fmt_scanout=14,.connector_mask=h?0:1,.mode_id=1};return 0;}
static int nmode(u32 a,u32 h,u32 fmt){return !h && fmt==2 ? 2 : 1;}
static int getmode(u32 a,u32 h,u32 fmt,u32 i,GFX2_ModeInfo *m){
    if (i) *m=(GFX2_ModeInfo){.w=800,.h=600,.id=8,.fmt=fmt,.refresh_mhz=60317,.conn_mask=1};
    else if (h && fmt==3) *m=(GFX2_ModeInfo){.w=1920,.h=1080,.id=9,.fmt=fmt,.refresh_mhz=60000,.conn_mask=2};
    else *m=(GFX2_ModeInfo){.w=640,.h=480,.id=fmt,.fmt=fmt,.refresh_mhz=fmt==3?0:59940,.conn_mask=1};
    return 0;
}
static int save(const char *k,const char *v,int existing){
    if(live||existing) abort();
    if(!strncmp(k,"MON_",4)) {
        static char h[8]="31-60",vfreq[8]="50-70",clk[4]="85";
        char *dst=!strcmp(k,"MON_H") ? h : !strcmp(k,"MON_V") ? vfreq : clk;
        if (++writes!=fail) strcpy(dst,v);
        printf("range [%s %s %s]\n",h,vfreq,clk);
        return writes==fail;
    }
    if(strcmp(k,"GFXMODE")) abort();
    writes++; if(!fail) strcpy(value,v);return fail;
}
static int get(const char *k,char *v,u32 size){if(strcmp(k,"GFXMODE"))abort();strcpy(v,value);return 1;}
static KernelAPI api={.gfx2_adapter_count=count,.gfx2_adapter_info=info,.gfx2_head_info=head,.gfx2_connector_info=connector,
    .gfx2_mode_count=nmode,.gfx2_mode_get=getmode,.bootcfg_update=save,.bootcfg_get=get};
static GX mock={.api=&api,.owner=&mock};
int gfx2_draw_enter(u32 m,GX **g){*g=&mock;live++;return 0;}
int gfx2_draw_close(GX *g){live--;return 0;}
int gx_live(GX *g){return 0;}
int gfx2_draw_head(GX *g,u32 h,u32 mask,u32 id,GXSurface **s){return OS32_ERR_NOSPC;}
int gx_head_now(GX *g,GFX2_HeadInfo *p){return head(0,0,p);}
int gfx2_draw_mode(GX *g,u32 id){printf("selected mode %lu\n",id);return OS32_ERR_NOSPC;}
int gfx2_draw_screen(GX *g,GXSurface **s){abort();}
int gfx2_draw_fill(GXSurface *s,GXRect r,GXColor c){abort();}
int gfx2_draw_flush(GX *g){abort();}
int gfx2_draw_present(GX *g,const GXRect *r){abort();}
int gfx2_draw_gamma(GX *g,u32 h,const u16 *rgb){abort();}
int gfx2_draw_dpms(GX *g,u32 h,u32 state){abort();}
int gfx2_draw_vblank(GX *g,u32 h){abort();}
extern int main(int,char **,KernelAPI *);
void cli(int argc,char **argv){
    fail=atoi(argv[1]);
    int rc=main(argc-1,argv+1,&api);
    printf("rc %d writes %d key [%s] live %d\n",rc,writes,value,live);
    exit(0);
}
__asm__(".global cli_start\ncli_start:\nmov (%esp),%eax\nlea 4(%esp),%edx\npush %edx\npush %eax\ncall cli");
