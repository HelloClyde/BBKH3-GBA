#include "platform/device.h"
#include "frontend.h"
#include "diagnostics.h"

#include <string.h>
#include <libretro.h>

uint32_t crc32_bytes(const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    static uint32_t table[256];
    static int ready;
    if (!ready) {
        for (unsigned i=0;i<256;++i) {
            uint32_t value=i;
            for (unsigned b=0;b<8;++b) value=(value>>1)^(0xedb88320u&(0u-(value&1u)));
            table[i]=value;
        }
        ready=1;
    }
    uint32_t c = ~0u;
    while (n--) {
        c = (c >> 8) ^ table[(c ^ *p++) & 255u];
    }
    return ~c;
}
static int key_button(int key)
{
    switch (key) {
    case H1_KEY_SEARCH: return RETRO_DEVICE_ID_JOYPAD_B;
    case H1_KEY_RIGHT: return RETRO_DEVICE_ID_JOYPAD_A;
    default: return -1;
    }
}
int input_key_reserved(unsigned key)
{
    return !key || key > 44 || !device_scancode(key) ||
        key == H1_KEY_HOME || key == H1_KEY_M || key == H1_KEY_V ||
        key == H1_KEY_F || key == H1_KEY_P || key == 44;
}
void input_mapping_defaults(input_state *s)
{
    memset(s->mapping, 0, sizeof s->mapping);
    for (unsigned key=1; key<=44; ++key) {
        int button=key_button(key);
        if (button>=0) s->mapping[key]=(uint8_t)(button+1);
    }
    s->mapping_ready=1;
}
int input_map_button(input_state *s, unsigned id, unsigned key)
{
    if (id>=16 || input_key_reserved(key)) return 0;
    if (!s->mapping_ready) input_mapping_defaults(s);
    for (unsigned k=1;k<=44;++k) if (s->mapping[k]==id+1) s->mapping[k]=0;
    s->mapping[key]=(uint8_t)(id+1);
    memset(s->held,0,sizeof s->held);s->mask=0;
    return 1;
}
void input_event(input_state *s, int pressed, int key)
{
    int i, edge;
    if (key < 1 || key > 44) return;
    if (s->held[key] == (pressed != 0)) return;
    edge = pressed;
    s->held[key] = pressed != 0;
    s->mask = 0;
    /* A key transition must preserve the other held buttons. */
    for (i = 1; i <= 44; ++i) {
        int b = s->mapping_ready ? (int)s->mapping[i]-1 : key_button(i);
        if (s->held[i] && b >= 0) s->mask |= 1u << b;
    }
    if (!edge) return;
    if (key == H1_KEY_ESCAPE && !s->mapping[key]) s->pause_requested=1;
    if (key == H1_KEY_HOME || key == H1_KEY_P) s->pause_requested = 1;
    if (key == H1_KEY_M) s->menu_requested = 1;
    if (key == H1_KEY_V) { s->scale = (s->scale + 1) % H1_SCALE_COUNT; s->scale_changed = 1; }
    if (key == H1_KEY_F) { s->skip = (s->skip + 1) % 3; s->skip_changed = 1; }
}
void input_frame(input_state *s)
{
    if (!s->mapping_ready) input_mapping_defaults(s);
    input_poll(s);
}
void input_poll(input_state *s)
{
    int code, key;
    for (int n=0; n<6; ++n) {
        h1_event_fetch(&code, &key);
        /* A tap can arrive and end between two presented frames. Keep
         * the new edges for game input and visual feedback separately. */
        unsigned before=s->mask | s->contacts[0].mask | s->contacts[1].mask;
        if (code==11 || code==12 || code==8) pad_poll(s,code);
        if (code == H1_EVENT_KEY_DOWN || code == H1_EVENT_KEY_UP)
        {
            int repeat=code==H1_EVENT_KEY_DOWN && key>0 && key<=44 && s->held[key];
            if(repeat)break;
            input_event(s,code == H1_EVENT_KEY_DOWN,key);
        }
        if (code==11 || code==H1_EVENT_KEY_DOWN) {
            unsigned down=(s->mask | s->contacts[0].mask | s->contacts[1].mask) & ~before;
            s->latched |= down;
            s->flash |= down;
        }
        if (h3_closing()) s->exit_requested=1;
        /* A continuous MOVE stream must not starve the emulated CPU. */
        if (code < 0 || code==11 || code==8 || code==12) break;
    }
}
/* Q8 interpolation on separated RGB565 lanes. Cache horizontal rows so
 * vertical enlargement never needs to read back from the LCD. */
static inline uint16_t mix(uint16_t a, uint16_t b, unsigned f)
{
    unsigned r = (a & 0xf800) * (256-f) + (b & 0xf800) * f;
    unsigned b5 = (a & 31) * (256-f) + (b & 31) * f;
    unsigned g = (a & 0x7e0) * (256-f) + (b & 0x7e0) * f;
    return ((r >> 8) & 0xf800) | (b5 >> 8) | ((g >> 8) & 0x7e0);
}
static unsigned axis(unsigned i,unsigned src,unsigned dst)
{
    int pos=(int)((2*i+1)*src*128/dst)-128;
    unsigned last=(src-1)*256;
    return pos<0 ? 0 : (unsigned)pos>last ? last : (unsigned)pos;
}
static void scale_linear(uint16_t *out,const uint8_t *data,size_t pitch,
                         unsigned width,unsigned height,unsigned w)
{
    static uint16_t rows[2][480];
    unsigned columns[480], tags[2]={~0u,~0u};
    for (unsigned x=0;x<w;++x) columns[x]=axis(x,width,w);
    for (unsigned y=0;y<272;++y) {
        unsigned pos=axis(y,height,272), top=pos>>8, bottom=top+(top+1<height);
        for (unsigned i=top;i<=bottom;++i) if (tags[i&1]!=i) {
            const uint16_t *src=(const uint16_t *)(data+i*pitch);
            for (unsigned x=0;x<w;++x) {
                unsigned j=columns[x]>>8;
                rows[i&1][x]=mix(src[j],src[j+(j+1<width)],columns[x]&255);
            }
            tags[i&1]=i;
        }
        uint16_t *dst=out+y*480+(480-w)/2;
        for (unsigned x=0;x<w;++x) dst[x]=mix(rows[top&1][x],rows[bottom&1][x],pos&255);
    }
}
void scale_frame(uint16_t *out, const void *data, size_t pitch, int scale)
{
    scale_frame_dimensions(out, data, pitch, scale, 240, 160);
}
void scale_frame_dimensions(uint16_t *out, const void *data, size_t pitch, int scale, unsigned width, unsigned height)
{
    unsigned y, x, w = viewport_w(scale,width,height), h = viewport_h(scale,height);
    unsigned ox = (480 - w) / 2, oy = (272 - h) / 2;
    static uint16_t columns[480];
    static unsigned map_width, map_source;
    unsigned previous = ~0u;
    if (scale == H1_SCALE_LINEAR) {
        scale_linear(out, data, pitch, width, height, w);
        return;
    }
    if (map_width != w || map_source != width) {
        for (x = 0; x < w; ++x) columns[x] = (uint16_t)(x * width / w);
        map_width = w; map_source = width;
    }
    for (y = 0; y < h; ++y) {
        unsigned source_y = y * height / h;
        const uint16_t *row = (const uint16_t *)((const uint8_t *)data + source_y * pitch);
        uint16_t *destination = out + (oy + y) * 480 + ox;
        if (!scale) memcpy(destination, row, w * sizeof(*row));
        else if (source_y == previous) memcpy(destination, destination - 480, w * sizeof(*row));
        else for (x = 0; x < w; ++x) destination[x] = row[columns[x]];
        previous = source_y;
    }
}
