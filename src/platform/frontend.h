#ifndef H1_FRONTEND_H
#define H1_FRONTEND_H
#include <stdint.h>
#include <stddef.h>
#define GBA_DIRECTORY "D:\\GBA"
#define GBA_ROOT GBA_DIRECTORY "\\"
enum { H1_SCALE_NATIVE, H1_SCALE_ASPECT, H1_SCALE_STRETCH, H1_SCALE_LINEAR, H1_SCALE_COUNT };
/* Resolve the logical rectangle against H3's physical 800:480 aspect.
 * Keep both the overlay and scaler on exactly the same pixel boundaries. */
static inline unsigned viewport_w(unsigned mode,unsigned w,unsigned h) {
    if(!mode)return w;
    if(mode==H1_SCALE_STRETCH)return 480;
    return (288*w+h/2)/h;
}
static inline unsigned viewport_h(unsigned mode,unsigned h) {
    return mode?272:(h*17+9)/18;
}
typedef struct { int x,y; unsigned group,mask; } pad_contact;
typedef struct {
    uint8_t held[45], mapping[45];
    unsigned mapping_ready;
    int pause_requested;
    uint16_t mask,latched,previous_press,flash,previous_flash;
    pad_contact contacts[2];
    unsigned peak_contacts;
    int exit_requested, menu_requested, scale, skip;
    unsigned scale_changed, skip_changed;
} input_state;
uint32_t crc32_bytes(const void *, size_t);
static inline uint16_t input_buttons(const input_state *s) {
    return s->latched | s->previous_press | s->mask | s->contacts[0].mask | s->contacts[1].mask;
}
static inline void input_release(input_state *s) {
    s->mask=s->latched=s->previous_press=s->flash=s->previous_flash=0;
    s->contacts[0]=s->contacts[1]=(pad_contact){0};
    for (unsigned k=0;k<sizeof s->held;k++) s->held[k]=0;
}
void pad_init(void);
int pad_right_visible(void);
int pad_toggle_right(void);
void pad_poll(input_state *, int event);
void pad_render(uint16_t *pixels,const input_state *,unsigned width,unsigned height);
void input_mapping_defaults(input_state *);
int input_map_button(input_state *, unsigned logical_id, unsigned key);
int input_key_reserved(unsigned key);
void input_event(input_state *, int pressed, int key);
void input_frame(input_state *);
void input_poll(input_state *);
void scale_frame(uint16_t *, const void *, size_t pitch, int scale);
void scale_frame_dimensions(uint16_t *, const void *, size_t pitch, int scale, unsigned width, unsigned height);
#endif
