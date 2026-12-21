#include "device.h"
#include "frontend.h"
#include "diagnostics.h"
#include <string.h>

/* Keep the H2 layout as a logical coordinate system for both rendering and touch. */
static uint16_t logical[272][480] __attribute__((aligned(32)));
static uint32_t native[480][800];
static uint32_t center[480*320] __attribute__((aligned(32)));
static H3Label labels[32];
static char storage[32][128];
static unsigned count;
uint16_t *h3_framebuffer(void){return &logical[0][0];}
static inline uint32_t rgb(unsigned c){
    unsigned v=((c&0xf800)<<8)|((c&0x07e0)<<5)|((c&31)<<3);
    return v|((v>>5)&0x070007)|((v>>6)&0x300);
}
void h3_fill_rect(int x,int y,int w,int h,uint16_t color){
    if(x<0 || x>=480 || y<0 || y>=272)return;
    if(w>480-x)w=480-x;
    if(h>272-y)h=272-y;
    for(int row=0;row<h;row++)for(int col=0;col<w;col++)logical[y+row][x+col]=color;
}
int h3_text_measure(const char *s,H3TextSize *out){
    out->width=strlen(s)*8;out->height=16;
    return 0;
}
void h3_text_draw(int x,int y,uint16_t color,uint16_t bg,const char *s){
    (void)bg;
    if(count>=32)return;
    char *p=storage[count];
    size_t len=strlen(s);
    if(len>=sizeof storage[0])return;
    memcpy(p,s,len+1);
    labels[count]=(H3Label){x*800/480,y*480/272,rgb(color),p};
    count++;
}
extern void h3_mxu_row(const uint16_t *,uint32_t *,unsigned);
extern void h3_mxu_2x(const uint16_t *,uint32_t *,unsigned);
extern void h3_mxu_3x(const uint16_t *,uint32_t *,unsigned);
static int cached,mxu;
static int mxu_probe(void){
    static const uint16_t src[24] __attribute__((aligned(32)))={
        0x0000,0xffff,0x07e0,0xf800,0x001f,0x003c,0xabcd,0x1234,
        0x8410,0x0010,0xf81f,0xffe0,0x003f,0x0903,0x6001,0xaaaa,
        0x5555,0x1100,0x0421,0x3333,0xa35d,0xbacd,0x07ff,0x9348};
    uint32_t dst[72] __attribute__((aligned(32)))={0};
    H3File *skip=h3_open("D:\\GBA\\NO_MXU.TXT","rb");
    if(skip){h3_close(skip);return 0;}
    h1_diag("MXU_BEGIN");
    h3_mxu_row(src,dst,2);
    for(unsigned i=0;i<40;i++)if(dst[i]!=rgb(src[i*3/5]))return 0;
    h3_mxu_2x(src,dst,6);
    for(unsigned i=0;i<48;i++)if(dst[i]!=rgb(src[i/2]))return 0;
    h3_mxu_3x(src,dst,6);
    for(unsigned i=0;i<72;i++)if(dst[i]!=rgb(src[i/3]))return 0;
    return 1;
}
/* The menu and controls still use the H2 coordinate system. Never resample
 * the game through it for integer modes: 160 source rows must all survive. */
static void background(void){
    unsigned previous=~0u;
    for(unsigned y=0;y<480;y++){
        unsigned row=y*272/480;
        uint32_t *p=native[y];
        if(row==previous){
            memcpy(p,native[y-1],sizeof native[y]);
            continue;
        }
        previous=row;
        const uint16_t *src=logical[row];
        if(mxu){h3_mxu_row(src,p,40);continue;}
        for(unsigned i=0;i<160;i++,src+=3,p+=5){
            p[0]=p[1]=rgb(src[0]);p[2]=p[3]=rgb(src[1]);p[4]=rgb(src[2]);
        }
    }
}
static int submit(int partial,unsigned x,unsigned y,unsigned w,unsigned h){
    int rc=partial?h3_present_center(center,x,y,w,h):h3_present(&native[0][0],labels,count);
    if(rc)cached=0;
    count=0;
    return rc;
}
int h3_present_full(void){
    cached=0;
    background();
    return submit(0,0,0,0,0);
}
static void integer_row(const uint16_t *src,uint32_t *dst,unsigned w,unsigned n){
    if(mxu && !((uintptr_t)src&3)){
        if(n==2)h3_mxu_2x(src,dst,w/4);
        else h3_mxu_3x(src,dst,w/4);
        return;
    }
    for(unsigned i=0;i<w;i++,dst+=n){
        dst[0]=dst[1]=rgb(src[i]);
        if(n==3)dst[2]=dst[0];
    }
}
/* At 3x the GBA extends behind the two side panels. Blend just the
 * nonzero control pixels, which pad_render has already half-dimmed. */
static void overlay(unsigned y,unsigned left,unsigned right){
    const uint16_t *ui=logical[y*272/480];
    for(unsigned x=left;x<right;x++){
        unsigned color=ui[x*3/5];
        if(color)native[y][x]=color==0xffff?0xffffff:rgb(color)+((native[y][x]>>1)&0x7f7f7f);
    }
}
int h3_present_game(const void *data,size_t pitch,unsigned w,unsigned h,unsigned controls,int mode){
    static unsigned last_controls,last_w,last_h;
    static int checked;
    if(!checked){
        mxu=mxu_probe();checked=1;
        h1_diag("VIDEO_V6 mxu=%d ipu=0",mxu);
    }
    if(mode>H1_SCALE_ASPECT)return h3_present_full();
    unsigned n=mode==H1_SCALE_NATIVE?2:3;
    unsigned width=n*w,height=n*h,x=(800-width)/2,y=(480-height)/2;
    int partial=cached && n==2 && last_controls==controls && last_w==w && last_h==h;
    cached=n==2;last_controls=controls;last_w=w;last_h=h;
    if(!partial)background();
    unsigned stride=partial?width:800;
    for(unsigned i=0;i<h;i++){
        const uint16_t *src=(const uint16_t *)((const uint8_t *)data+i*pitch);
        uint32_t *dst=partial?center+n*i*width:&native[y+n*i][x];
        integer_row(src,dst,w,n);
        for(unsigned j=1;j<n;j++)memcpy(dst+j*stride,dst,width*sizeof(*dst));
    }
    if(x<160)for(unsigned i=y;i<y+height;i++){
        overlay(i,x,160);
        overlay(i,640,800-x);
    }
    return submit(partial,x,y,width,height);
}
