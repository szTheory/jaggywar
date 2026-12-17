#include "host_runtime.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#ifndef JW_SOURCE_COMMIT
#define JW_SOURCE_COMMIT "unknown"
#endif
typedef struct smoke {uint64_t boundary,field,calls,calls_at_quit;bool injected,started,moved,black,quit,background_policy,owned_input_focus;int drawable_width,drawable_height;uint8_t frame[JW_HOST_FRAME_BYTES];} smoke;
static void machine_call(void *data){smoke *s=data;s->calls++;}
static void accepted_quit(void *data){smoke *s=data;s->quit=true;s->calls_at_quit=s->calls;}
static int key(SDL_Scancode code,bool down)
{SDL_Event e;SDL_zero(e);e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.scancode=code;e.key.down=down;return !SDL_PushEvent(&e);}
static int boundary(void *data,uint64_t fields)
{
    smoke *s=data;
    if(s->injected&&s->boundary==fields)return 0;
    s->injected=true;s->boundary=fields;
    if(fields==1)return key(SDL_SCANCODE_A,true);
    if(fields==2)return key(SDL_SCANCODE_A,false)||key(SDL_SCANCODE_LEFT,true);
    if(fields==3)return key(SDL_SCANCODE_LEFT,false);
    if(fields>=11){SDL_Event e;SDL_zero(e);e.type=SDL_EVENT_QUIT;return !SDL_PushEvent(&e);}
    return 0;
}
static bool color(const uint8_t *p,unsigned x,unsigned y,unsigned rgb)
{const uint8_t *b=p+(y*160+x)*4;return b[0]==(rgb>>16)&&b[1]==((rgb>>8)&255)&&b[2]==(rgb&255)&&b[3]==255;}
static int frame(void *data,const uint8_t *p,uint64_t index)
{
    smoke *s=data;
    if(!color(p,0,0,0)||!color(p,159,0,0)||!color(p,0,119,0)||!color(p,159,119,0)||
       !color(p,4,16,0xffffff)||!color(p,155,115,0xffffff))return 1;
    if(index==1){
        if(!color(p,72,96,0x00ffff)||!color(p,87,99,0x00ffff)||!color(p,80,24,0xffff00)||!color(p,87,31,0xffff00))return 1;
        s->started=true;
    }
    if(index==2){
        if(!color(p,64,96,0x00ffff)||!color(p,79,99,0x00ffff)||!color(p,87,96,0)||!color(p,80,32,0xffff00))return 1;
        s->moved=true;
    }
    memcpy(s->frame,p,sizeof(s->frame));s->field=index;return 0;
}
static int readback(void *data,SDL_Renderer *renderer,bool populated)
{
    smoke *s=data;SDL_Surface *raw=SDL_RenderReadPixels(renderer,NULL),*rgba;int x,y,result=0;
    if(!raw)return 1;
    {SDL_Window *window=SDL_GetRenderWindow(renderer);
     if(!window||(SDL_GetWindowFlags(window)&(SDL_WINDOW_HIDDEN|SDL_WINDOW_MINIMIZED))||!SDL_GetRenderOutputSize(renderer,&s->drawable_width,&s->drawable_height)||s->drawable_width<1||s->drawable_height<1){SDL_DestroySurface(raw);return 1;}
     if(!strcmp(SDL_GetCurrentVideoDriver(),"cocoa")&&((SDL_GetWindowFlags(window)&SDL_WINDOW_INPUT_FOCUS)||SDL_GetKeyboardFocus()!=NULL)){
         s->owned_input_focus=true;SDL_DestroySurface(raw);return 1;
     }}
    rgba=SDL_ConvertSurface(raw,SDL_PIXELFORMAT_RGBA32);SDL_DestroySurface(raw);if(!rgba)return 1;
    if(rgba->w<=0||rgba->h<=0){SDL_DestroySurface(rgba);return 1;}
    for(y=0;y<rgba->h&&!result;y++)for(x=0;x<rgba->w;x++){
        const uint8_t *p=(const uint8_t *)rgba->pixels+(size_t)y*rgba->pitch+(size_t)x*4;
        const uint8_t *expected=s->frame+((size_t)(y*120/rgba->h)*160+(size_t)(x*160/rgba->w))*4;
        if(populated?(p[0]!=expected[0]||p[1]!=expected[1]||p[2]!=expected[2]):(p[0]||p[1]||p[2])){result=1;break;}
    }
    if(!populated&&!result)s->black=true;
    SDL_DestroySurface(rgba);return result;
}
static int finish(void *data,const jw_host_report *r)
{
    smoke *s=data;const char *driver=getenv("SDL_VIDEO_DRIVER");
    return !s->started||!s->moved||!s->black||!s->quit||s->calls_at_quit!=s->calls||s->calls!=r->calls||!r->shown||!r->pairs||!r->nonzero_frames||
        r->cleanup_mask!=63||r->calls_after_quit||r->uploads!=r->fields||r->readbacks<3||
        (driver&&!strcmp(driver,"cocoa")&&!r->cocoa);
}
int jw_host_verify_window(const char *path)
{
    smoke script={0};jw_host_probe probe={.data=&script,.boundary=boundary,.frame=frame,.before_present=readback,.finish=finish,.machine_call=machine_call,.accepted_quit=accepted_quit};
    jw_host_options o={path,&probe};jw_host_report r={0};jw_host_error e={0};
    int result;
    /* Developer qualification only: these pinned public SDL hints must be set
     * before SDL_Init, and never change the normal null-probe interactive path.
     * SDL3 3.4.10 Cocoa startup/show honors these without hiding the window. */
    if(!SDL_SetHintWithPriority(SDL_HINT_MAC_BACKGROUND_APP,"1",SDL_HINT_OVERRIDE)||
       !SDL_SetHintWithPriority(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN,"0",SDL_HINT_OVERRIDE)||
       !SDL_SetHintWithPriority(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED,"0",SDL_HINT_OVERRIDE)||
       !SDL_GetHintBoolean(SDL_HINT_MAC_BACKGROUND_APP,false)||
       SDL_GetHintBoolean(SDL_HINT_WINDOW_ACTIVATE_WHEN_SHOWN,true)||
       SDL_GetHintBoolean(SDL_HINT_WINDOW_ACTIVATE_WHEN_RAISED,true)){
        fputs("Jaggywar: background qualification hint policy refused before SDL init.\n",stderr);return 1;
    }
    script.background_policy=true;
    result=jw_host_run(&o,&r,&e);
    if(result||!r.shown||r.fields<3||!r.audio_frames||!r.presents){
        fprintf(stderr,"Jaggywar: %s failed: %s. Next: %s.\n",e.stage,e.detail,e.recovery);jw_host_error_dispose(&e);return 1;
    }
    printf("{\"schema\":1,\"passed\":true,\"video_driver\":\"%s\",\"shown\":true,\"audio_driver\":\"%s\",\"started\":true,\"moved\":true,\"fields\":%"PRIu64",\"pairs\":%"PRIu64",\"presents\":%"PRIu64",\"readbacks\":%"PRIu64",\"audio_frames\":%"PRIu64",\"nonzero_frames\":%"PRIu64",\"ticks\":%"PRIu64",\"calls\":%"PRIu64",\"queue_high_bytes\":%u,\"device_rate\":%d,\"device_channels\":%d,\"device_format\":%u,\"device_frames\":%d,\"elapsed_ns\":%"PRIu64",\"cleanup_mask\":%"PRIu64",\"calls_after_quit\":%"PRIu64",",
        r.cocoa?"cocoa":"dummy",r.dummy_audio?"dummy":"external",r.fields,r.pairs,r.presents,r.readbacks,r.audio_frames,r.nonzero_frames,r.ticks,r.calls,r.queue_high_bytes,r.device_spec.freq,r.device_spec.channels,(unsigned)r.device_spec.format,r.device_frames,r.elapsed_ns,r.cleanup_mask,r.calls_after_quit);
    printf("\"background_policy\":%s,\"owned_input_focus\":%s,\"commit\":\"%s\",",script.background_policy?"true":"false",script.owned_input_focus?"true":"false",JW_SOURCE_COMMIT);
    printf("\"api_version\":2,\"profile_id\":2,\"sdl_compiled\":%d,\"sdl_runtime\":%d,\"uploads\":%"PRIu64",\"drawable_width\":%d,\"drawable_height\":%d,\"raw_rate\":1500,\"rate_numerator\":48000,\"rate_denominator\":32,\"period_ticks\":2048,\"span_frames\":32,\"silence\":\"absolute-gaps\",\"tail\":\"finite-interval\",",SDL_VERSION,SDL_GetVersion(),r.uploads,script.drawable_width,script.drawable_height);
    printf("\"metrics\":{\"max_budget\":%u,\"max_lead_ticks\":%"PRIu64",\"max_pending_lead_ticks\":%"PRIu64",\"max_pump_gap_ns\":%"PRIu64",\"pauses\":%"PRIu64",\"focus_pauses\":%"PRIu64",\"stalls\":%"PRIu64",\"waits\":%"PRIu64",\"no_output_calls\":%"PRIu64",\"frame_intervals_ns\":[",r.max_budget,r.max_lead_ticks,r.max_pending_lead_ticks,r.max_pump_gap_ns,r.pauses,r.focus_pauses,r.stalls,r.waits,r.no_output_calls);
    {uint32_t i;for(i=0;i<r.interval_count;i++)printf("%s%"PRIu64,i?",":"",r.frame_intervals_ns[i]);
     fputs("],\"field_work_ticks\":[",stdout);for(i=0;i<r.interval_count;i++)printf("%s%"PRIu64,i?",":"",r.field_work_ticks[i]);}
    puts("]}}");
    return 0;
}
