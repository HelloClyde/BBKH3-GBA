#include "device.h"
#include "loading.h"
#include <stdio.h>

static int active;
static unsigned progress, last_tick;
static size_t total;

static void centered(const char *label,int y,uint16_t color)
{
    H3TextSize size;
    if (h3_text_measure(label,&size)>=0)
        h3_text_draw((H3_SCREEN_WIDTH-size.width)/2,y,color,0x0843,label);
}
int h1_loading_active(void) { return active; }
void h1_loading_step(unsigned percent,const char *stage)
{
    char label[48];
    if (!active) return;
    if (percent>100) percent=100;
    if (percent<progress) percent=progress;
    progress=percent;
    h3_fill_rect(0,0,480,272,0x0843);
    centered("正在加载游戏",88,0xffff);
    h3_fill_rect(48,126,384,24,0x3187);
    h3_fill_rect(50,128,380,20,0x1084);
    h3_fill_rect(50,128,380*percent/100,20,0x05b4);
    snprintf(label,sizeof label,"%s  %u%%",stage,percent);
    centered(label,170,0xbdf7);
    h3_present_full();
    last_tick=h1_raw_tick_80hz();
}
void h1_loading_begin(void)
{
    active=1;progress=0;total=0;h1_loading_step(3,"准备中");
}
void h1_loading_size(size_t bytes) { total=bytes; }
void h1_loading_read(size_t position)
{
    if (!active||!total) return;
    if (position>total) position=total;
    unsigned next=20+(unsigned)(position*50/total);
    if (next>progress && (position==total || (unsigned)(h1_raw_tick_80hz()-last_tick)>=10))
        h1_loading_step(next,"读取 ROM");
}
void h1_loading_end(void) { active=0; }
