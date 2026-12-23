#include "menu.h"
#include "state.h"
#include "device.h"
#include "diagnostics.h"
#include "audio.h"
#ifdef H1_JIT
#include "jit.h"
#endif
#include <string.h>
#include <stdio.h>

/* Keep the v1 payload size: volume occupies a formerly reserved byte. */
typedef struct { uint32_t magic,version,scale,skip,sound; uint8_t mapping[45],volume,padding[2]; } config_data;
static void config_pack(config_data *d,const h1_config *c,const input_state *s)
{
    memset(d,0,sizeof *d);d->magic=0x31474643;d->version=4;d->volume=c->volume;
    d->scale=s->scale;d->skip=s->skip;d->sound=c->sound;memcpy(d->mapping,s->mapping,45);
}
static void display_defaults(input_state *s)
{
    s->scale=H1_SCALE_NATIVE;
    s->skip=1;
}
void h1_config_load(h1_config *c,input_state *s,const char *rom)
{
    config_data d;
    display_defaults(s);input_mapping_defaults(s);c->sound=1;c->volume=50;
    config_pack(&d,c,s);
    int result=save_load_aux(&c->store,rom,&d,sizeof d,".cfg");
    c->enabled=result>=0;
    if (result==1) {
        /* H1 stored a second Enter alias for Confirm. H3 has a single
         * scancode for the pair. Keep the primary mapping on migration. */
        if (!d.mapping[25]) d.mapping[25]=d.mapping[39];
        d.mapping[39]=d.mapping[43]=0;
        /* H3 has four face keys. Older configs used H2 keyboard aliases.
         * Replace the old face-key layout without resetting sound/video. */
        if(d.version<4){
            const unsigned face[]={H1_KEY_LEFT,H1_KEY_HOME,H1_KEY_RIGHT,H1_KEY_SEARCH};
            for(unsigned i=0;i<4;i++)d.mapping[face[i]]=s->mapping[face[i]];
        }
        int valid=d.magic==0x31474643 && (d.version>=1 && d.version<=4) &&
            (d.version==1 || d.volume<=100) && d.scale<H1_SCALE_COUNT && d.skip<3 && d.sound<2 && !d.mapping[0];
        for (unsigned k=1;k<=44;++k) if (d.mapping[k]>16 || (input_key_reserved(k)&&d.mapping[k])) valid=0;
        if (valid) { s->scale=d.scale;s->skip=d.skip;c->sound=d.sound;c->volume=d.version==1?100:d.volume;memcpy(s->mapping,d.mapping,45); }
        else c->enabled=0;
    }
    s->scale_changed=s->skip_changed=1;
    h1_diag("CONFIG_LOAD status=%d enabled=%d scale=%d skip=%d sound=%d volume=%u",result,c->enabled,s->scale,s->skip,c->sound,c->volume);
}
void h1_config_save(h1_config *c,const input_state *s)
{
    config_data d;config_pack(&d,c,s);
    int result=c->enabled?save_checkpoint(&c->store,&d,sizeof d):-1;
    if (result || h1_diag_is_verbose()) h1_diag("CONFIG_SAVE status=%d",result);
}
/* Labels are placed on the same logical grid as the controls. */
static void text(const char *s,int x,int y,uint16_t color)
{
    h3_text_draw(x,y,color,0x0843,s);
}
static const unsigned logical[10]={RETRO_DEVICE_ID_JOYPAD_UP,RETRO_DEVICE_ID_JOYPAD_DOWN,
    RETRO_DEVICE_ID_JOYPAD_LEFT,RETRO_DEVICE_ID_JOYPAD_RIGHT,RETRO_DEVICE_ID_JOYPAD_A,
    RETRO_DEVICE_ID_JOYPAD_B,RETRO_DEVICE_ID_JOYPAD_L,RETRO_DEVICE_ID_JOYPAD_R,
    RETRO_DEVICE_ID_JOYPAD_START,RETRO_DEVICE_ID_JOYPAD_SELECT};
static const char *logical_names[10]={"上","下","左","右","A","B","L","R","START","SELECT"};
static const char *key_names[45]={"未设置","Q","W","E","R","T","Y","U","A","S","D","F","G","H","J","上页",
    "Z","X","C","V","B","N","下页","空格","退出","确定","Home","下","搜索","I","O","P","K","L","符号","右键","M","上","删除","确认","左键","返回","SHIFT","FN","电源"};
static unsigned mapping_key(const input_state *s,unsigned id)
{
    if (s->mapping[H1_KEY_RIGHT]==id+1) return H1_KEY_RIGHT;
    if (s->mapping[H1_KEY_LEFT]==id+1) return H1_KEY_LEFT;
    if (s->mapping[H1_KEY_SEARCH]==id+1) return H1_KEY_SEARCH;
    return 0;
}
static void box(int page,int index,int *x,int *y,int *w,int *h)
{
    if (page==5) { *x=338;*y=240;*w=104;*h=28;return; }
    if (page==0 && index==8) { *x=18;*y=236;*w=444;*h=32;return; }
    if (page==0 || (page==1 && index<10)) {
        *x=18+(index%2)*230;*w=214;
        *y=54+(index/2)*(page==0?46:32);*h=page==0?40:28;
    } else if (page==1) {
        *x=index==10?18:index==11?152:360;
        *w=index==10?126:index==11?200:102;
        *y=224;*h=38;
    }
    else { *x=38;*w=404;*y=56+index*40;*h=34; }
}
static int count(int page) { return page==0?9:page==1?13:page==5?1:4; }
static int hit(int page,int x,int y)
{
    for (int i=0;i<count(page);++i) {
        int bx,by,w,h;box(page,i,&bx,&by,&w,&h);
        if (x>=bx && x<bx+w && y>=by && y<by+h) return i;
    }
    return -1;
}
enum { VOLUME_X=38, VOLUME_WIDTH=404, VOLUME_Y=226 };
static int volume_hit(int x,int y)
{ return x>=VOLUME_X-12 && x<VOLUME_X+VOLUME_WIDTH+12 && y>=214 && y<250; }
static unsigned volume_at(int x)
{
    int span=VOLUME_WIDTH-1,position=x-VOLUME_X;
    if (position<0) position=0;
    if (position>span) position=span;
    return ((position*20+span/2)/span)*5;
}
static void draw(int page,int cursor,int capture,const char *status,const input_state *s,const h1_config *c)
{
    static const char *titles[]={"游戏已暂停","按键映射","即时存档","即时读档","显示设置","关于 GameBoy","声音设置"};
    static const char *root[]={"继续游戏","按键映射","即时存档","即时读档","显示设置","","更换游戏","退出游戏","关于"};
    static const char *modes[]={"整数 2 倍（居中）","整数 3 倍（居中）","全屏拉伸","保持比例（线性平滑）"};
    char label[96];
    h3_fill_rect(0,0,480,272,0x0843);text(titles[page],18,8,0xffff);
    if (page==0) {
        const char *mode="GB/GBC";
        if (c->gba) {
            mode="GBA 解释器";
#ifdef H1_JIT
            if (h1_jit_active()) mode="GBA JIT";
#endif
        }
        snprintf(label,sizeof label,"%s   触点峰值 %u",mode,s->peak_contacts);
        text(label,260,8,0xbdf7);
    }
    if (page==6 && !(status&&*status)) {
        snprintf(label,sizeof label,"音量：%u%%  触摸调节，Home 返回",c->volume);text(label,18,32,0xbdf7);
        h3_fill_rect(VOLUME_X,VOLUME_Y,VOLUME_WIDTH,12,0x2128);
        h3_fill_rect(VOLUME_X,VOLUME_Y,(int)(VOLUME_WIDTH*c->volume/100),12,0x05b4);
        int thumb=VOLUME_X+(VOLUME_WIDTH-1)*c->volume/100;
        h3_fill_rect(thumb-4,VOLUME_Y-4,9,20,0xffff);
    } else text(page==5?"Home 返回暂停菜单":capture>=0?"请按实体键，Home 或触摸取消":status&&*status?status:"右键选择，搜索确认，Home 返回",18,32,0xbdf7);
    if (page==5) {
        text("作者：HelloClyde",38,60,0xffff);
        text("模拟器核心：",38,88,0xbdf7);
        text("GBA: gpSP    GB/GBC: gnuboy",38,112,0xffff);
        text("Thanks:",38,144,0xbdf7);
        text("步步高电子词典游戏群（830340878）",38,170,0xffff);
        text("BBK9588贴吧",38,194,0xffff);
        text("唔识游水的鱼??",38,218,0xffff);
    }
    for (int i=0;i<count(page);++i) {
        const char *title=label;
        if (page==0) title=i==5?(c->sound?"声音：开（实验）":"声音：关（实验）"):root[i];
        else if (page==1) {
            if (i<10) {
                unsigned key=mapping_key(s,logical[i]);
                const char *name=(!key && (i<4 || i>=8))?"虚拟键":key_names[key];
                snprintf(label,sizeof label,"%s：%s",logical_names[i],name);
            } else if (i==11) {
                snprintf(label,sizeof label,"右侧 A/B：%s（全局）",pad_right_visible()?"开":"关");
            } else title=i==10?"恢复默认按键":"返回";
        } else if (page==2 || page==3) {
            if (i<3) snprintf(label,sizeof label,"%s槽位 %d",page==2?"存档到":"读取",i+1);
            else title="返回";
        } else if (page==5) title="返回";
        else if (page==6) {
            if (i==0) snprintf(label,sizeof label,"声音：%s",c->sound?"开":"关");
            if (i==1) title="减小音量（-5%）";
            if (i==2) title="增大音量（+5%）";
            if (i==3) title="返回";
        }
        else {
            if (i==0) snprintf(label,sizeof label,"画面：%s",modes[s->scale]);
            if (i==1) snprintf(label,sizeof label,"跳帧：%s",s->skip==1?(c->gba && c->sound?"自动 1-2":"1"):s->skip==2?"2":"关闭");
            if (i==2) title="恢复默认显示";
            if (i==3) title="返回";
        }
        int x,y,w,h;box(page,i,&x,&y,&w,&h);
        uint16_t bg=i==cursor?0x05b4:0x2128;
        h3_fill_rect(x,y,w,h,bg);
        h3_text_draw(x+12,y+(h-16)/2,0xffff,bg,title);
    }
    h3_present_full();
    h1_diag("MENU_PAGE page=%d cursor=%d capture=%d",page,cursor,capture);
}
int h1_pause_menu(input_state *s,h1_config *c,const h1_core *core,const char *rom)
{
    int page=0,cursor=0,capture=-1,pen=-1,dirty=1,result=0,volume_drag=0;
    c->gba=core!=&h1_gb_core;
    uint8_t held[45]={0};
    memcpy(held,s->held,sizeof held);
    const char *status=c->enabled?"":"设置文件损坏，本次不写入";
    h1_diag("PAUSE_MENU_BEGIN peak_contacts=%u",s->peak_contacts);
    for (;;) {
        if (dirty) { draw(page,cursor,capture,status,s,c);dirty=0; }
        int code=-1,key=-1,activate=0,back=0,x=0,y=0;
        h1_event_fetch(&code,&key);
        if(h3_closing()){result=2;break;}
        if(code<0){h3_sleep_ms(5);continue;}
        if (code==11 && page==6 && !volume_drag && h1_touch_position(&x,&y) && volume_hit(x,y)) {
            volume_drag=1;pen=-1;
        }
        if (volume_drag) {
            /* Poll calibrated ADC coordinates while held: movement need not
             * produce a GUI event. Keep ownership until pen-up, even outside
             * the track, so release cannot activate another menu button. */
            if (h1_touch_position(&x,&y)) {
                unsigned volume=volume_at(x);
                if (c->volume!=volume) {
                    c->volume=volume;gba_audio_set_volume(c->volume);dirty=1;
                }
            }
            status="";
            if (code==H1_EVENT_KEY_UP && key>=1 && key<=44) held[key]=0;
            if (code==8) volume_drag=0;
            continue;
        }
        if (code==11) {
            pen=h1_touch_position(&x,&y)?hit(page,x,y):-1;
            if (pen>=0 && capture<0) { cursor=pen;dirty=1; }
        } else if (code==8) {
            if (capture>=0) { capture=-1;status="已取消";dirty=1;pen=-1;continue; }
            if (capture<0 && pen>=0 && h1_touch_position(&x,&y) && hit(page,x,y)==pen) { cursor=pen;activate=1; }
            pen=-1;
        } else if (code==H1_EVENT_KEY_DOWN || code==H1_EVENT_KEY_UP) {
            if (key<1 || key>44) continue;
            if (code==H1_EVENT_KEY_UP) { held[key]=0;continue; }
            if (held[key]) continue;
            held[key]=1;
            back=key==H1_KEY_HOME || key==H1_KEY_P || (capture<0 && key==H1_KEY_ESCAPE);
            if (capture>=0) {
                if (back) { capture=-1;status="已取消"; }
                else if (input_map_button(s,logical[capture],key)) { capture=-1;status="按键已修改"; }
                else status="此键用于菜单，请选择其他键";
                dirty=1;continue;
            }
            activate=key==H1_KEY_SEARCH || key==H1_KEY_ENTER || key==H1_KEY_Z;
            int delta=0;
            if (key==H1_KEY_RIGHT) delta=1;
            if (key==H1_KEY_UP) delta=page<=1?-2:-1;
            if (key==H1_KEY_DOWN) delta=page<=1?2:1;
            if (delta) { cursor=(cursor+delta+count(page))%count(page);dirty=1; }
        }
        if (back) { if (!page) break;cursor=page==5?8:page==6?5:0;page=0;status="";pen=-1;dirty=1; }
        if (!activate || capture>=0) continue;
        status="";dirty=1;pen=-1;
        if (page==0) {
            if (cursor==0) break;
            if (cursor==6 || cursor==7) { result=cursor==6?1:2;break; }
            if (cursor==5) { page=6;cursor=0;continue; }
            if (cursor==8) { page=5;cursor=0;continue; }
            page=cursor==1?1:cursor==2?2:cursor==3?3:4;cursor=0;
        } else if (page==1) {
            if (cursor<10) capture=cursor;
            else if (cursor==10) { input_mapping_defaults(s);status="已恢复默认按键"; }
            else if (cursor==11) {
                status=pad_toggle_right()<0?"无法保存全局设置，请检查 D 盘":"已应用到所有游戏";
            } else { page=0;cursor=1; }
        } else if (page==2 || page==3) {
            if (cursor==3) { cursor=page==2?2:3;page=0;continue; }
            status="正在处理，请稍候";draw(page,cursor,-1,status,s,c);
            int rc=h1_state_slot(core,rom,(unsigned)cursor,page==2);
            status=rc==1?(page==2?"存档成功":"读档成功"):rc==0?"这个槽位还没有存档":rc==-2?"存档版本不兼容":"存档失败，请检查文件和空间";
        } else if (page==5) { page=0;cursor=8; }
        else if (page==6) {
            if (cursor==0) c->sound=!c->sound;
            if (cursor==1) c->volume=c->volume>5?c->volume-5:0;
            if (cursor==2) c->volume=c->volume<95?c->volume+5:100;
            if (cursor==3) { page=0;cursor=5; }
            gba_audio_set_volume(c->volume);
        }
        else {
            if (cursor==0) s->scale=(s->scale+1)%H1_SCALE_COUNT;
            if (cursor==1) s->skip=(s->skip+1)%3;
            if (cursor==2) display_defaults(s);
            if (cursor==3) { page=0;cursor=4; }
            s->scale_changed=s->skip_changed=1;
        }
    }
    h1_config_save(c,s);
    s->scale_changed=s->skip_changed=1;
    input_release(s);s->pause_requested=0;
    h1_diag("PAUSE_MENU_END action=%d",result);
    return result;
}
