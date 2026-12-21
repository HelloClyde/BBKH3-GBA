#ifndef GAMEBOY_DEVICE_H
#define GAMEBOY_DEVICE_H
#include "h3.h"
#define H3_SCREEN_WIDTH 480
typedef struct {int width,height;} H3TextSize;
int h3_text_measure(const char *,H3TextSize *);
void h3_text_draw(int,int,uint16_t,uint16_t,const char *);
void h3_fill_rect(int,int,int,int,uint16_t);
uint16_t *h3_framebuffer(void);
int h3_present_full(void);
int h3_present_game(const void *data,size_t pitch,unsigned width,unsigned height,unsigned controls,int mode);
void h3_finish_polling(void);

/* Logical IDs are serialized in v1/v2 .cfg saves, independent of hardware. */
enum {
    H1_KEY_A=8, H1_KEY_S=9, H1_KEY_F=11, H1_KEY_Z=16, H1_KEY_X=17,
    H1_KEY_V=19, H1_KEY_SPACE=23, H1_KEY_ESCAPE=24, H1_KEY_ENTER=25,
    H1_KEY_HOME=26, H1_KEY_DOWN=27, H1_KEY_SEARCH=28,
    H1_KEY_P=31, H1_KEY_RIGHT=35, H1_KEY_M=36,
    H1_KEY_UP=37, H1_KEY_LEFT=40
};
enum { H1_EVENT_KEY_DOWN=9, H1_EVENT_KEY_UP=10 };
unsigned device_scancode(unsigned key);
void h1_event_fetch(int *code,int *key);
int h1_touch_position(int *x,int *y);
uint32_t h1_raw_tick_80hz(void);
void h1_timer_start(void);
uint32_t h1_timer_read_ms(void);
void h1_timer_stop(void);
#endif
