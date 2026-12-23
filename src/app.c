#include "platform/device.h"
#include "platform/frontend.h"
#include "platform/core.h"
#include "platform/save.h"
#include "platform/file_selector.h"
#include "platform/diagnostics.h"

#include "platform/audio.h"
#include "platform/gba_rtc.h"
#include "platform/loading.h"
#include "platform/menu.h"
#include "platform/profile.h"
#ifdef H1_JIT
#include "platform/jit.h"
#endif
#include <libretro.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const h1_core gba_core = {"GBA", retro_set_environment, retro_set_video_refresh,
    retro_set_audio_sample_batch, retro_set_input_poll, retro_set_input_state,
    retro_init, retro_deinit, retro_load_game, retro_unload_game, retro_run,
    retro_get_system_av_info, h1_gba_rtc_memory, h1_gba_rtc_size, h1_gba_rtc_save_loaded, h1_gba_rtc_save_sync, retro_serialize_size, retro_serialize, retro_unserialize};
static const h1_core *core;
static input_state input;
static unsigned frames, total_frames, videos, video_errors;
static unsigned video_callbacks, input_callbacks;
extern uint32_t h1_wall_clock(void);
static unsigned run_wall,run_tick,run_frame,delays,stalls;
/* Sample calendar second boundaries because h3_ticks may stay at zero.
 * Ignore the first partial second and discontinuous clock changes. */
static unsigned edge_wall,edge_frame,slow_mode,pace_switches;
static int variable_changed, profile_waiting;
static void adapt_skip(unsigned now,unsigned frame){
    if(!now || now==edge_wall)return;
    if(edge_wall && now==edge_wall+1 && edge_frame){
        unsigned fps=frame-edge_frame;
        unsigned next=fps<52?1:fps>=60?0:slow_mode;
        if(next!=slow_mode){
            slow_mode=next;
            variable_changed=1;
            ++pace_switches;
        }
    }
    edge_wall=now;
    edge_frame=frame;
}
static void pacing_begin(unsigned tick)
{
    run_wall=h1_wall_clock();run_tick=tick;run_frame=total_frames;
    delays=stalls=0;
    edge_wall=run_wall;edge_frame=pace_switches=0;
    if(slow_mode){slow_mode=0;variable_changed=1;}
}
static void pacing_report(void)
{
    H3InputStats stats;
    h3_input_stats(&stats);
    h1_diag("PACE_V4 frames=%u wall_s=%u tick_ms=%u sleeps=%u stalled=%u polls=%u",
            total_frames-run_frame,h1_wall_clock()-run_wall,h3_ticks()-run_tick,
            delays,stalls,stats.polls);
    extern void display_stats(void);
    display_stats();
    h1_diag("ADAPT_V7 slow=%u switches=%u",slow_mode,pace_switches);
#ifdef H1_JIT
    if(core==&gba_core)h1_jit_report();
#endif
}
typedef struct { unsigned frame,video,errors,ms; } heartbeat_record;
static heartbeat_record heartbeats[8];
static unsigned heartbeat_count,heartbeat_omitted;
static void remember_heartbeat(unsigned ms)
{
    if (heartbeat_count==8) {
        memmove(heartbeats,heartbeats+1,7*sizeof *heartbeats);
        --heartbeat_count;++heartbeat_omitted;
    }
    heartbeats[heartbeat_count++]=(heartbeat_record){total_frames,videos,video_errors,ms};
}
static void dump_heartbeats(void)
{
    if (!heartbeat_count) return;
    h1_diag_batch_begin();
    h1_diag("HEARTBEAT_DUMP count=%u omitted=%u",heartbeat_count,heartbeat_omitted);
    for (unsigned i=0;i<heartbeat_count;++i) {
        heartbeat_record *p=&heartbeats[i];
        h1_diag("FRAME_HEARTBEAT n=%u video=%u errors=%u ms=%u deferred=1",p->frame,p->video,p->errors,p->ms);
    }
    h1_diag_batch_end();heartbeat_count=heartbeat_omitted=0;
}
#ifndef H1_TEST_FRAMES
#define H1_TEST_FRAMES 0
#endif

static void log_line(const char *line)
{
    h1_diag("%s", line);
}
static void core_log(enum retro_log_level level, const char *fmt, ...)
{
    char line[192]; va_list args;
    if (level < RETRO_LOG_WARN && !h1_diag_is_verbose()) return;
    va_start(args, fmt); vsnprintf(line, sizeof(line), fmt, args); va_end(args);
    log_line(line);
}
static const char *option(const char *key)
{
    if (!strcmp(key, "gpsp_bios")) return "builtin";
    if (!strcmp(key, "gpsp_boot_mode")) return "game";
    if (!strcmp(key, "gpsp_drc")) {
#ifdef H1_JIT
        return h1_jit_ready() ? "enabled" : "disabled";
#else
        return "disabled";
#endif
    }
    if (!strcmp(key, "gpsp_rtc")) return "auto";
    if (!strcmp(key, "gpsp_serial") || !strcmp(key, "gpsp_rumble") ||
        !strcmp(key, "gpsp_color_correction") || !strcmp(key, "gpsp_frame_mixing") ||
        !strcmp(key, "gpsp_sprlim")) return "disabled";
    if (!strcmp(key, "gpsp_frameskip")) return input.skip ? "fixed_interval" : "disabled";
    if (!strcmp(key, "gpsp_frameskip_interval")) return (input.skip == 2 || (input.skip==1 && slow_mode)) ? "2" : "1";
    if (!strcmp(key, "gpsp_frameskip_threshold")) return "33";
    if (!strcmp(key, "gpsp_turbo_period")) return "4";
    return 0;
}
static bool environment(unsigned cmd, void *data)
{
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = core_log; return true;
    case RETRO_ENVIRONMENT_GET_CORE_OPTIONS_VERSION: *(unsigned *)data = 1; return true;
    case RETRO_ENVIRONMENT_GET_LANGUAGE: *(unsigned *)data = RETRO_LANGUAGE_ENGLISH; return true;
    case RETRO_ENVIRONMENT_GET_INPUT_BITMASKS: return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return *(enum retro_pixel_format *)data == RETRO_PIXEL_FORMAT_RGB565;
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS:
    case RETRO_ENVIRONMENT_SET_CORE_OPTIONS_INTL:
    case RETRO_ENVIRONMENT_SET_INPUT_DESCRIPTORS:
    case RETRO_ENVIRONMENT_SET_MEMORY_MAPS:
    case RETRO_ENVIRONMENT_SET_MINIMUM_AUDIO_LATENCY: return true;
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY:
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = GBA_ROOT; return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = (struct retro_variable *)data;
        v->value = option(v->key); return v->value != 0;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)data = variable_changed; variable_changed = 0; return true;
    case RETRO_ENVIRONMENT_SHUTDOWN: input.exit_requested = 1; return true;
    default: return false;
    }
}
static void video_impl(const void *data, unsigned w, unsigned h, size_t pitch)
{
    static uint16_t *last_buffer;
    static unsigned last_controls;
    int trace = video_callbacks++ < 6 && h1_diag_is_verbose();
    if (trace) h1_diag("VIDEO_CB_BEGIN frame=%u data=%p width=%u height=%u pitch=%u", total_frames + 1, data, w, h, (unsigned)pitch);
    if (!data) { if (trace) h1_diag("VIDEO_CB_DUPLICATE"); return; }
    if (!((w == 240 && h == 160) || (w == 160 && h == 144)) || pitch < w * 2) { ++video_errors; return; }
    if (trace) h1_diag("VIDEO_SCALE_BEGIN");
    uint32_t buffer_start=h1_profile_now();
    uint16_t *buffer=h3_framebuffer();
    if (!buffer) { ++video_errors; return; }
    uint32_t scale_start=h1_profile_now();
    if (input.scale_changed || !videos || last_buffer!=buffer)
        memset(buffer,0,480*272*sizeof(*buffer));
    if (input.scale>H1_SCALE_ASPECT)
        scale_frame_dimensions(buffer,data,pitch,input.scale,w,h);
    unsigned controls=input_buttons(&input) | input.flash | input.previous_flash;
    extern unsigned pad_pause_active(const input_state *);
    if(pad_pause_active(&input))controls|=1u<<16;
    /* The integer overlay lives outside the core's pixel buffer. */
    if(input.scale>H1_SCALE_ASPECT || input.scale_changed || !videos ||
       last_buffer!=buffer || last_controls!=controls)
        pad_render(buffer,&input,w,h);
    last_controls=controls;
    h1_profile_video(scale_start-buffer_start,h1_profile_now()-scale_start);
    last_buffer=buffer;
    input.scale_changed=0;
    if (trace) h1_diag("VIDEO_SCALE_END");
    if(h3_present_game(data,pitch,w,h,controls,input.scale)){
        ++video_errors;last_buffer=NULL;
    }
    input.previous_flash=input.flash;
    input.flash=0;
    if (!videos) h1_diag("FIRST_VIDEO frame=%u errors=%u",total_frames+1,video_errors);
    if (videos==0 || videos==3 || videos==59 || videos==299) {
        H3DisplayCheck r;
        H3InputStats stats;
        h3_input_stats(&stats);
        h1_diag_batch_begin();
        pacing_report();
        h1_diag("INPUT_V3 polls=%u background=%u queued=%u code=%u value=%u",
                stats.polls,stats.background,stats.queued,stats.last_code,stats.last_value);
        gba_audio_report();
        h3_display_check(&r);
        h1_diag("LCD_V2 video=%u frame=%u sample=%u status=%d src=%u dst=%u errors=%u",
                videos+1,total_frames+1,r.serial,r.status,r.expected,r.actual,video_errors);
        h1_diag_batch_end();
    }
    ++videos;
}
static void video(const void *data, unsigned w, unsigned h, size_t pitch)
{ h1_profile_push(HP_VIDEO); video_impl(data,w,h,pitch); h1_profile_pop(); }
static size_t audio(const int16_t *data, size_t n)
{ h1_profile_push(HP_AUDIO); size_t rc=gba_audio_write(data,n); h1_profile_pop(); return rc; }
static void poll(void)
{
    int trace = input_callbacks++ < 6 && h1_diag_is_verbose();
    if (trace) h1_diag("INPUT_POLL_BEGIN frame=%u", total_frames + 1);
    h1_profile_push(profile_waiting ? HP_WAIT : HP_INPUT); input_poll(&input); h1_profile_pop();
    if (trace) h1_diag("INPUT_POLL_END mask=%u exit=%d menu=%d", input.mask, input.exit_requested, input.menu_requested);
    if (input.skip_changed) { variable_changed = 1; input.skip_changed = 0; }
}
static int16_t buttons(unsigned port, unsigned device, unsigned index, unsigned id)
{
    if (input.pause_requested || port || index || device != RETRO_DEVICE_JOYPAD) return 0;
    if (id == RETRO_DEVICE_ID_JOYPAD_MASK) return input_buttons(&input);
    return id < 16 ? ((input_buttons(&input) >> id) & 1u) : 0;
}
/* The stock message box runs its own GUI loop. Do not let a pending game
 * tap acknowledge an error before the player has seen the message. */
static void game_warning(const char *message)
{
    h3_finish_polling();
    h3_message_box(0, message, "H3 GBA", H3_MB_OK);
}
static void clear_input(int trace)
{
    /* Consume selector confirmation so it cannot become an in-game held key. */
    input_state discard;
    if (trace) h1_diag("INPUT_CLEAR_BEGIN");
    memset(&discard, 0, sizeof(discard)); input_poll(&discard);
    if (trace) h1_diag("INPUT_CLEAR_END");
    input_release(&input);
    input.exit_requested = input.menu_requested = input.pause_requested = 0;
}
int h1_app_main(void)
{
    char directory[H1_ROM_PATH_MAX] = GBA_ROOT;
    int result = 0;
    h3_make_directory(GBA_DIRECTORY);
    h1_diag_init();
    pad_init();
    h1_diag("INPUT_MODE source=GUIOS+6/313 version=8");
#ifdef H1_JIT
    h1_diag("APP_BEGIN platform=H3 diagnostics=1 core=JIT audio=optional rtc=auto input=GUIOS");
#else
    h1_diag("APP_BEGIN platform=H3 diagnostics=1 core=interpreter audio=optional rtc=auto input=GUIOS");
#endif
    memset(&input, 0, sizeof(input));
    for (;;) {
        char path[H1_ROM_PATH_MAX], line[160];
        struct retro_game_info game;
        save_store store, rtc_store;
        h1_config config;
        void *save, *rtc_save;
        size_t save_size, rtc_size;
        uint32_t start, saved_at, rtc_saved_at, load_tick, heartbeat_tick;
        int pick, load_status, save_enabled, rtc_enabled;
        h1_diag_verbose(1);
        h1_diag("ROM_SELECT_BEGIN dir=%s", directory);
        pick = h1_select_rom(directory, path, sizeof(path));
        h1_diag("ROM_SELECT_END status=%d", pick);
        if (pick == 0) {
            log_line("ROM selection cancelled");
            break;
        }
        if (pick < 0) {
            h3_message_box(0, "G03 系统选取失败，请检查文件类型和路径长度。", "选择游戏", H3_MB_OK);
            result = 1;
            break;
        }
        {
            size_t n = strlen(path);
            core = n >= 4 && (path[n-1] == 'a' || path[n-1] == 'A') ? &gba_core : &h1_gb_core;
        }
        h1_config_load(&config,&input,path);
        input.peak_contacts=0;
        gba_audio_set_volume(config.volume);
        h1_diag("CORE_SELECTED name=%s", core->name);
        core->environment(environment); core->video(video); core->audio(audio); core->poll(poll); core->input(buttons);
        h1_rom_directory(path, directory, sizeof(directory));
        h1_diag("ROM_PATH length=%u path=%s", (unsigned)strlen(path), path);
        h1_diag_hex("ROM_PATH_HEX", path, strlen(path));
        clear_input(1);load_tick=h1_raw_tick_80hz();
        h1_diag("LOADING_BEGIN");h1_loading_begin();
        frames = total_frames = videos = video_errors = video_callbacks = input_callbacks = 0; variable_changed = 0;
        h1_diag("CORE_INIT_BEGIN");
        core->init();
        h1_diag("CORE_INIT_END");
        h1_loading_step(20,"读取 ROM");
        memset(&game, 0, sizeof(game)); game.path = path;
        log_line(path);
        h1_diag("ROM_LOAD_BEGIN");
        /* gpSP cannot serve paged ROM reads without at least one block. */
        extern unsigned gamepak_buffer_count;
        pick = (core != &gba_core || gamepak_buffer_count) && core->load(&game);
        h1_diag("ROM_LOAD_END loaded=%d cache_mib=%u", pick,core==&gba_core?gamepak_buffer_count:0);
#ifdef H1_JIT
        if (core == &gba_core) h1_jit_report();
#endif
        if (!pick) {
            h1_loading_end();h1_diag("LOADING_DONE failed=1");
            core->deinit();
            h3_finish_polling();
            h3_message_box(0, "G02 载入失败，请检查游戏格式和内存。", "载入失败", H3_MB_OK);
            clear_input(1); continue;
        }
        h1_loading_step(75,"恢复存档");
        save = core->memory(RETRO_MEMORY_SAVE_RAM); save_size = core->memory_size(RETRO_MEMORY_SAVE_RAM);
        h1_diag("SAVE_LOAD_BEGIN ptr=%p bytes=%u", save, (unsigned)save_size);
        memset(&store, 0, sizeof store); store.slot = -1;
        load_status = save && save_size ? save_load(&store, path, save, save_size) : 0;
        if (core == &h1_gb_core && core->save_loaded && load_status == 1) core->save_loaded();
        h1_diag("SAVE_LOAD_END status=%d slot=%d generation=%u", load_status, store.slot, store.generation);
        save_enabled = save && save_size && load_status >= 0;
        if (load_status < 0) game_warning("Save cannot be restored. Existing files are preserved; saving is disabled for this session.");
        log_line(load_status == 1 ? "SAVE restored" : load_status == 0 ? "SAVE new" : "SAVE restore failed");
        rtc_save = core->memory(RETRO_MEMORY_RTC); rtc_size = core->memory_size(RETRO_MEMORY_RTC);
        rtc_enabled = 0;
        if (rtc_save && rtc_size) {
            core->save_sync();
            int restored = save_load_rtc(&rtc_store, path, rtc_save, rtc_size);
            rtc_enabled = restored >= 0;
            if (restored == 1) core->save_loaded();
            h1_diag("RTC_SAVE_LOAD status=%d bytes=%u", restored, (unsigned)rtc_size);
            if (restored < 0) game_warning("RTC state cannot be restored. Existing RTC files are preserved; clock uses H3 time.");
        }
        heartbeat_count=heartbeat_omitted=0;
#if H1_PROFILE
        h1_diag("PROFILE_SETTINGS scale=%d skip=%d sound=%d",input.scale,input.skip,config.sound);
#endif
        h1_profile_begin();
        h1_loading_step(95,"初始化声音");
        {
            struct retro_system_av_info av;core->av(&av);
            if (!H1_BENCHMARK && config.sound && !gba_audio_open((unsigned)av.timing.sample_rate)) {
                config.sound=0;
                game_warning("A01 音频设备不可用，已关闭声音。");
            }
        }
        h1_loading_step(100,"加载完成");h1_loading_end();
        h1_diag("LOADING_DONE ticks=%u",(unsigned)(h1_raw_tick_80hz()-load_tick));
        h1_diag("TIMER_START_BEGIN"); h1_timer_start(); h1_diag("TIMER_START_END");
        h1_diag("TIMER_READ_BEGIN"); start = h1_timer_read_ms(); h1_diag("TIMER_READ_END ms=%u", start); saved_at = start;
        rtc_saved_at=heartbeat_tick=h1_raw_tick_80hz();
        pacing_begin(start);
        h1_profile_start();
        /* Batch gameplay diagnostics, including the first key/pen events.
         * Flush at pause and exit, away from input and PCM delivery. */
        if(!H1_TRACE)h1_diag_batch_begin();
        while (!h3_closing() && !input.exit_requested && !input.menu_requested) {
            uint32_t now;
            if (input.pause_requested) {
                gba_audio_pause();h1_timer_stop();h1_profile_dump("pause");
                pacing_report();
                dump_heartbeats();
                if(!H1_TRACE)h1_diag_batch_end();
                int action=h1_pause_menu(&input,&config,core,path);
                clear_input(0);
                if(!H1_TRACE)h1_diag_batch_begin();
                if (action) {
                    input.menu_requested=action==1;input.exit_requested=action==2;break;
                }
                if (input.skip_changed) { variable_changed=1;input.skip_changed=0; }
#if H1_PROFILE
                h1_diag("PROFILE_SETTINGS scale=%d skip=%d sound=%d",input.scale,input.skip,config.sound);
#endif
                h1_profile_begin();
                if (!H1_BENCHMARK && config.sound) {
                    if (!gba_audio_resume()) {
                        struct retro_system_av_info av;core->av(&av);
                        if (!gba_audio_open((unsigned)av.timing.sample_rate)){
                            config.sound=0;
                            game_warning("A01 音频设备不可用，已关闭声音。");
                        }
                    }
                } else gba_audio_close();
                h1_timer_start();start=saved_at=h1_timer_read_ms();frames=0;
                rtc_saved_at=heartbeat_tick=h1_raw_tick_80hz();
                pacing_begin(start);
                h1_profile_start();
            }
            int trace = total_frames < 10 && h1_diag_is_verbose();
            if (trace) h1_diag("FRAME_BEGIN n=%u video=%u", total_frames + 1, videos);
            unsigned profile_videos=videos;
            h1_profile_push(HP_INPUT);input_frame(&input);h1_profile_pop();
            uint32_t profile_start=h1_profile_now();
            h1_profile_push(HP_CORE);
            core->run();
            input.previous_press=input.latched;
            input.latched=0;
            h1_profile_pop();
            uint32_t profile_core=h1_profile_now()-profile_start;
            h1_profile_push(HP_OTHER);
            ++frames; ++total_frames;
            if(!H1_BENCHMARK && core==&gba_core && input.skip==1 && config.sound &&
               ((total_frames-run_frame)&3u)==0)
                adapt_skip(h1_wall_clock(),total_frames-run_frame);
            if (trace) h1_diag("FRAME_END n=%u video=%u errors=%u", total_frames, videos, video_errors);
            if (total_frames == 10) h1_diag_verbose(0);
#if H1_TEST_FRAMES > 0
            if (total_frames >= H1_TEST_FRAMES) input.exit_requested = 1;
#endif
            if (trace) h1_diag("FRAME_CLOCK_BEGIN n=%u", total_frames);
            now = h1_timer_read_ms();
            if ((uint32_t)(h1_raw_tick_80hz()-heartbeat_tick)>=2400u) {
                /* Defer log writes until pause or exit. */
                remember_heartbeat(now);
                heartbeat_tick=h1_raw_tick_80hz();
            }
            if (trace) h1_diag("FRAME_CLOCK_END n=%u ms=%u", total_frames, now);
            if ((save_enabled && (uint32_t)(now-saved_at)>=10000u) ||
                (rtc_enabled && (uint32_t)(h1_raw_tick_80hz()-rtc_saved_at)>=4800u)) {
                h1_profile_push(HP_SAVE);
                int checkpoint;
                if (core->save_sync) core->save_sync();
                checkpoint = save_enabled ? save_checkpoint(&store, save, save_size) : 0;
                if (rtc_enabled && (uint32_t)(h1_raw_tick_80hz()-rtc_saved_at)>=4800u) {
                    if (save_checkpoint(&rtc_store,rtc_save,rtc_size)<0) checkpoint=-1;
                    rtc_saved_at=h1_raw_tick_80hz();
                }
                if (checkpoint || h1_diag_is_verbose()) h1_diag("SAVE_CHECKPOINT_END status=%d",checkpoint);
                if (checkpoint < 0) {
                    log_line("SAVE checkpoint failed");
                    game_warning("Save write failed. Check storage. Exit will retry.");
                    clear_input(0);
                }
                saved_at = h1_timer_read_ms();
                h1_profile_pop();
            }
            if (trace) h1_diag("FRAME_WAIT_BEGIN n=%u", total_frames);
            profile_waiting=1;h1_profile_push(HP_WAIT);
            if (H1_BENCHMARK) {
                /* Bounded comparisons measure the core without waiting. */
            } else {
                gba_audio_flush();
                /* The H3 GUI clock can stay unchanged throughout gameplay.
                 * Never spin waiting for an idle-loop tick. Yield at most
                 * once, only when the clock has actually advanced. */
                now=h1_timer_read_ms();
                unsigned elapsed=now-start,target=frames*16743u/1000u;
                if(!elapsed || elapsed>target+34 || frames>=60){
                    if(!elapsed)++stalls;
                    start=now;frames=0;
                }else if(elapsed<target && !input.exit_requested &&
                         !input.menu_requested && !input.pause_requested){
                    unsigned left=target-elapsed;
                    h3_sleep_ms(left>16?16:left);
                    ++delays;
                    poll();
                    if(h1_timer_read_ms()==now){++stalls;start=now;frames=0;}
                }
            }
            h1_profile_pop();profile_waiting=0;h1_profile_pop();
            h1_profile_frame(profile_core,videos-profile_videos);
            if (trace) h1_diag("FRAME_WAIT_END n=%u", total_frames);
        }
        pacing_report();
        if(!H1_TRACE)h1_diag_batch_end();
        h1_diag("TIMER_STOP_BEGIN"); h1_timer_stop(); h1_diag("TIMER_STOP_END");
        gba_audio_close();h1_profile_dump("exit");
        dump_heartbeats();
        h1_config_save(&config,&input);
        snprintf(line, sizeof(line), "STOP video=%u errors=%u", videos, video_errors); log_line(line);
        h1_diag("SAVE_EXIT_BEGIN enabled=%d", save_enabled);
        if (core->save_sync) core->save_sync();
        pick = save_enabled ? save_checkpoint(&store, save, save_size) : 0;
        if (rtc_enabled && save_checkpoint(&rtc_store, rtc_save, rtc_size) < 0) pick = -1;
        h1_diag("SAVE_EXIT_END status=%d", pick);
        h1_diag("CORE_UNLOAD_BEGIN"); core->unload(); h1_diag("CORE_UNLOAD_END");
        h1_diag("CORE_DEINIT_BEGIN"); core->deinit(); h1_diag("CORE_DEINIT_END");

        /* Do not replay game taps on the desktop or the next file picker. */
        if (pick < 0) {
            game_warning("Save failed; the previous verified slot is retained."); result = 3;
        } else h3_finish_polling();
        if (input.exit_requested) break;
        clear_input(1);
    }
    h1_diag("APP_END result=%d", result);
    return result;
}

int h3_main(void){
    if(h3_init("GameBoy")){
        h3_message_box(0,"H01 窗口创建失败","GameBoy",0);
        return 1;
    }
    int result=h1_app_main();
    h3_shutdown();
    return result;
}
