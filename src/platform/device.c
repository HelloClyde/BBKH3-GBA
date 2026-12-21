#include "device.h"
#include "diagnostics.h"

unsigned device_scancode(unsigned key)
{
    static const uint8_t scan[45]={
        0,16,17,18,19,20,21,22,30,31,32,33,34,35,36,104,
        44,45,46,47,48,49,109,H3_KEY_SPACE,H3_KEY_ESCAPE,H3_KEY_ENTER,
        H3_KEY_HOME,H3_KEY_DOWN,H3_KEY_SEARCH,23,24,25,37,38,86,H3_KEY_RIGHT,50,H3_KEY_UP,
        111,0,H3_KEY_LEFT,0,42,0,0
    };
    return key < sizeof scan ? scan[key] : 0;
}


static int px,py,valid;
int h1_touch_position(int *x,int *y){*x=px;*y=py;return valid;}
void h3_finish_polling(void){valid=0;}
void h1_event_fetch(int *code,int *key)
{
    static unsigned keys,touches;
    static uint8_t reported[128];
    H3Event e;
    *code=*key=-1;
    h3_event(&e,0);
    if(e.type==H3_DOWN || e.type==H3_UP || e.type==H3_MOVE){
        valid=0;
        if((unsigned)e.x<800 && (unsigned)e.y<480){
            px=e.x*480/800;py=e.y*272/480;valid=1;
        }
        *code=e.type==H3_DOWN?11:e.type==H3_UP?8:12;
        if(e.type!=H3_MOVE && touches++<4)
            h1_diag("PEN_V3 code=%d x=%d y=%d",*code,e.x,e.y);
    } else if(e.type==H3_KEYDOWN || e.type==H3_KEYUP){
        for(unsigned k=1;k<=42 && e.key;k++)if(device_scancode(k)==e.key){
            *key=k;*code=e.type==H3_KEYDOWN?H1_EVENT_KEY_DOWN:H1_EVENT_KEY_UP;break;
        }
        unsigned flag=e.type==H3_KEYDOWN?1:2;
        if(keys<12 && (e.key>=sizeof reported || !(reported[e.key]&flag))){
            if(e.key<sizeof reported)reported[e.key]|=flag;
            ++keys;
            h1_diag("KEY_V3 down=%d scan=%u mapped=%d",e.type==H3_KEYDOWN,e.key,*key);
        }
    }
}
uint32_t h1_raw_tick_80hz(void){
    uint32_t ms=h3_ticks();
    return ms/25*2+(ms%25>=13);
}
void h1_timer_start(void){}
uint32_t h1_timer_read_ms(void){return h3_ticks();}
void h1_timer_stop(void){}
