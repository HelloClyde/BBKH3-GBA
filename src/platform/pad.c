#include "device.h"
#include "frontend.h"
#include "diagnostics.h"
#include "save.h"
#include <libretro.h>

#define BIT(name) (1u << RETRO_DEVICE_ID_JOYPAD_##name)
enum { DP_X=48, DP_Y=176, ARM=42, HALF=14, AUX_Y=239,
       AX=444, AY=161, BX=407, BY=202, PX=444, PY=35, RADIUS=21 };
enum { NONE, DIRECTION, AUXILIARY, ACTION, PAUSE_TAP };
enum { LABEL_B, LABEL_A, LABEL_PAUSE };
unsigned pad_pause_active(const input_state *s){
    return s->contacts[0].group==PAUSE_TAP || s->contacts[1].group==PAUSE_TAP;
}
static save_store settings;
static uint32_t show_right;

void pad_init(void)
{
    show_right=1;
    int result=save_load_controls(&settings,&show_right);
    if (result<0 || show_right>1) show_right=1;
    h1_diag("PAD_GLOBAL load=%d right=%u",result,show_right);
}
int pad_right_visible(void) { return show_right!=0; }
int pad_toggle_right(void)
{
    uint32_t next=!show_right;
    if (save_checkpoint(&settings,&next,sizeof next)<0) return -1;
    show_right=next;
    h1_diag("PAD_GLOBAL saved=%u",show_right);
    return 0;
}

static inline int magnitude(int n) { return n<0?-n:n; }
static inline int square(int n) { return n*n; }

static unsigned directions(int dx,int dy)
{
    int x=magnitude(dx), y=magnitude(dy);
    if (x<9 && y<9) return 0;
    unsigned bits=0;
    if (2*x>=y) bits|=dx<0?BIT(LEFT):BIT(RIGHT);
    if (2*y>=x) bits|=dy<0?BIT(UP):BIT(DOWN);
    return bits;
}

static pad_contact locate(int x,int y,unsigned group)
{
    int dx=x-DP_X,dy=y-DP_Y;
    int pad=x<96 && magnitude(dy)<=50;
    int aux=x<96 && y>=236;
    int a=square(x-AX)+square(y-AY);
    int b=square(x-BX)+square(y-BY);
    int action=show_right && x>=384 && (a<=29*29 || b<=29*29);
    int pause=square(x-PX)+square(y-PY)<=RADIUS*RADIUS;
    if (!group) group=pad?DIRECTION:aux?AUXILIARY:action?ACTION:pause?PAUSE_TAP:NONE;
    pad_contact c={x,y,group,0};
    switch (group) {
    case PAUSE_TAP:
        if (!pause) c.group=NONE;
        break;
    case DIRECTION:
        if (pad) c.mask=directions(dx,dy);
        break;
    case AUXILIARY:
        if (aux) c.mask=x<48?BIT(SELECT):BIT(START);
        break;
    case ACTION:
        if (action) c.mask=a<b?BIT(A):BIT(B);
        break;
    }
    return c;
}

/* GUIOS supplies coordinates, not a stable finger ID. Only a second DOWN
 * can claim another control. Never treat a drag or a key as another finger. */
void pad_poll(input_state *s,int event)
{
    pad_contact *a=&s->contacts[0], *b=&s->contacts[1];
    int x,y;
    if (!h1_touch_position(&x,&y)) {
        if (event==8) *a=*b=(pad_contact){0};
        return;
    }
    if (event==11) {
        pad_contact next=locate(x,y,NONE);
        if (!next.group) return;
        if (!a->group) *a=next;
        else if (a->group==next.group && (next.group!=ACTION || a->mask==next.mask)) *a=next;
        else if (!b->group) *b=next;
        else return;
        unsigned n=(a->group!=PAUSE_TAP)+(b->group!=NONE && b->group!=PAUSE_TAP);
        if (n>s->peak_contacts) s->peak_contacts=n;
        return;
    }
    if (!a->group) return;
    pad_contact *p=a;
    if (b->group && square(x-b->x)+square(y-b->y)<square(x-a->x)+square(y-a->y)) p=b;
    if (event==12 && x==p->x && y==p->y) return;
    pad_contact next=locate(x,y,p->group);
    if (event==8) {
        if (next.group==PAUSE_TAP) s->pause_requested=1;
        next=(pad_contact){0};
    }
    *p=next;
    if (!a->group) { *a=*b; *b=(pad_contact){0}; }
}

/* Only the game rectangle is refreshed every frame. Treat pixels in the
 * black bars as zero to avoid blending over the previous overlay. */
typedef struct {
    uint16_t *pixels;
    unsigned left,top,width,height;
} surface;

static inline void shade(const surface *fb,unsigned x,unsigned y,unsigned color)
{
    uint16_t *p=fb->pixels+480*y+x;
    unsigned under=(x-fb->left<fb->width && y-fb->top<fb->height)?*p:0;
    *p=((under&0xf7de)>>1)+((color&0xf7de)>>1);
}

static void draw_cross(const surface *fb,unsigned held)
{
    for (int dy=-ARM;dy<=ARM;++dy) {
        int y=magnitude(dy), span=y>HALF?HALF:ARM;
        for (int dx=-span;dx<=span;++dx) {
            int x=magnitude(dx);
            int major=x>y?x:y,minor=x>y?y:x;
            int corner=major-(ARM-6)+minor-(HALF-6);
            if (major>ARM-6 && minor>HALF-6 && corner>8) continue;
            unsigned key=x>y?(dx<0?BIT(LEFT):BIT(RIGHT)):(dy<0?BIT(UP):BIT(DOWN));
            unsigned color=0x318c;
            if (major>=ARM-1 || (major>=HALF && minor>=HALF-1) ||
                (major>ARM-6 && minor>HALF-6 && corner>=7))
                color=0xa65a;
            else if (major>HALF && (held&key)) color=0x07ba;
            else if (major<9 && x+y<11) color=0x636f;
            if (major>=23 && major<=33 && minor<=33-major && minor<9)
                fb->pixels[480*(DP_Y+dy)+DP_X+dx]=0xffff;
            else
                shade(fb,DP_X+dx,DP_Y+dy,color);
        }
    }
}

static void draw_button(const surface *fb,int x,int y,unsigned label,int pressed)
{
    /* Seven-column dot-matrix labels at 2x, centered on the touch target. */
    static const uint8_t glyphs[][9]={
        {0x7e,0x63,0x63,0x63,0x7e,0x63,0x63,0x63,0x7e},
        {0x1c,0x36,0x63,0x63,0x63,0x7f,0x63,0x63,0x63},
        {0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x63,0x63}
    };
    for (int dy=-RADIUS;dy<=RADIUS;++dy)
        for (int dx=-RADIUS;dx<=RADIUS;++dx) {
            int dist=square(dx)+square(dy);
            if (dist>RADIUS*RADIUS) continue;
            unsigned color=pressed?0x07ba:0x318c;
            if (dist>square(RADIUS-2)) color=pressed?0xffff:0xa65a;
            shade(fb,x+dx,y+dy,color);
        }
    for (int row=0;row<18;++row)
        for (int col=0;col<14;++col)
            if (glyphs[label][row/2]&(64>>(col/2)))
                fb->pixels[(y-9+row)*480+x-7+col]=0xffff;
}

static void draw_aux(int x,const char *name,int label_width,int pressed)
{
    uint16_t color=pressed?0x05b4:0x2128;
    h3_fill_rect(x+3,AUX_Y,38,28,color);
    h3_fill_rect(x,AUX_Y+3,44,22,color);
    h3_text_draw(x+(44-label_width)/2,AUX_Y+6,0xffff,color,name);
}

void pad_render(uint16_t *pixels,const input_state *s,unsigned width,unsigned height)
{
    unsigned w=viewport_w(s->scale,width,height);
    unsigned h=viewport_h(s->scale,height);
    /* Integer modes render the core separately at LCD resolution. */
    if(s->scale<=H1_SCALE_ASPECT)w=h=0;
    surface fb={pixels,(480-w)/2,(272-h)/2,w,h};
    unsigned held=input_buttons(s) | s->flash | s->previous_flash;
    draw_cross(&fb,held);
    draw_aux(2,"SELECT",30,held&BIT(SELECT));
    draw_aux(50,"START",24,held&BIT(START));
    draw_button(&fb,PX,PY,LABEL_PAUSE,s->contacts[0].group==PAUSE_TAP || s->contacts[1].group==PAUSE_TAP);
    if (show_right) {
        draw_button(&fb,AX,AY,LABEL_A,held&BIT(A));
        draw_button(&fb,BX,BY,LABEL_B,held&BIT(B));
    }
}
