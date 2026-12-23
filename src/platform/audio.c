#include "device.h"
#include "audio.h"
#include "diagnostics.h"
#include <string.h>

#define OUTPUT_RATE 22050u
static H3Pcm *stream;
static unsigned rate, phase, used, volume=100;
static int32_t accumulator[2];
static int16_t pending[4096][2];
static unsigned dropped,sent,peak,busy,high,waits;

void gba_audio_report(void)
{
    h1_diag("AUDIO_V3 open=%d sent=%u peak=%u buffered=%u dropped=%u",
            stream!=0,sent,peak,used,dropped);
    h1_diag("PCM_V7 busy=%u max_pending=%u waits=%u",busy,high,waits);
}

void gba_audio_set_volume(unsigned percent)
{
    volume=percent>100?100:percent;
}
int gba_audio_open(unsigned source_rate)
{
    gba_audio_close();
    if (!source_rate || source_rate>65536) return 0;
    rate=source_rate;
    h1_diag("AUDIO_BEGIN rate=%u volume=%u",rate,volume);
    stream=h3_pcm_open_stereo();
    if(stream){
        int step=-1,level=-1,rc=h3_pcm_level(stream,&step,&level);
        h1_diag("WAVE_V4 stereo=%u step=%d level=%d set=%d",OUTPUT_RATE,step,level,rc);
    }
    h1_diag("AUDIO_OPEN source=%u ready=%d",rate,stream!=0);
    return stream!=0;
}
/* H3 accepts multiples of 16 bytes. Keep the tail and any unsent
 * samples across frames, including when the DMA queue is full. */
void gba_audio_flush(void)
{
    while (stream && used>=4) {
        size_t n=h3_pcm_write(stream,&pending[0][0],used);
        if (!n){++busy;break;}
        sent+=n;
        used-=n;
        memmove(pending,pending+n,used*sizeof(*pending));
    }
}
static void output(void)
{
    if (used==sizeof pending/sizeof *pending) {
        ++dropped;
        return;
    }
    for(unsigned ch=0;ch<2;ch++){
        int32_t sum=accumulator[ch];
        int average=rate==32768u?sum/32768:rate==65536u?sum/65536:sum/(int)rate;
        int value=average*(int)volume/100;
        pending[used][ch]=(int16_t)value;
        unsigned level=value<0?-value:value;
        if(level>peak)peak=level;
    }
    ++used;
}
size_t gba_audio_write(const int16_t *stereo, size_t frames)
{
    size_t i;
    if (!stream || !stereo) return frames;
    if(used>=4)gba_audio_flush();
    /* Only wait on sustained backpressure, never on an empty queue. */
    for(unsigned k=0;used>=768 && k<3;k++){
        h3_sleep_ms(4);++waits;
        gba_audio_flush();
    }
    /* Match the native media player. Keep both channels and fractional phase. */
    for (i = 0; i < frames; ++i) {
        unsigned remaining = OUTPUT_RATE;
        while (remaining) {
            unsigned weight = rate - phase;
            if (weight > remaining) weight = remaining;
            accumulator[0] += stereo[i*2] * (int32_t)weight;
            accumulator[1] += stereo[i*2+1] * (int32_t)weight;
            phase += weight; remaining -= weight;
            if (phase == rate) {
                output(); phase=0; accumulator[0]=accumulator[1]=0;
            }
        }
    }
    if(used>high)high=used;
    /* gpSP invokes this callback before the expensive screen update. */
    gba_audio_flush();
    return frames;
}
void gba_audio_close(void)
{
    if (stream) {
        gba_audio_report();
        h3_pcm_close(stream);
        stream=NULL;
        h1_diag("AUDIO_CLOSE dropped=%u",dropped);
    }
    used=phase=dropped=sent=peak=busy=high=waits=0;
    accumulator[0]=accumulator[1]=0;
}
void gba_audio_pause(void) { gba_audio_close(); }
int gba_audio_resume(void) { return rate && gba_audio_open(rate); }
