#include "host_runtime.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"host loop line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static int budgets(void)
{
    jw_host_clock c={0,0,true};uint32_t b;
    CHECK(jw_host_budget(&c,0,100,262144-2111,&b)&&b==0);
    CHECK(jw_host_budget(&c,0,262144-2112-1,0,&b)&&b==1);
    CHECK(jw_host_budget(&c,0,262144-2112,0,&b)&&b==0);
    CHECK(jw_host_budget(&c,0,0,0,&b)&&b==4096);
    CHECK(jw_host_budget(&c,0,262145,0,&b)&&b==0);
    CHECK(jw_host_budget(&c,UINT64_C(1000000000000000),0,0,&b)&&b<=4096);
    c.epoch_ns=5;CHECK(!jw_host_budget(&c,4,0,0,&b));
    c.epoch_ns=0;c.epoch_tick=UINT64_MAX-100;CHECK(!jw_host_budget(&c,1,0,0,&b));
    memset(&c,0,sizeof(c));CHECK(jw_host_budget(&c,UINT64_MAX-100,99,99,&b)&&b==4096);
    CHECK(jw_host_budget(&c,UINT64_MAX,99,99,&b)&&b<=4096);
    return 0;
}
enum mode {STUCK,MATURE_STALL,STALL,ZERO_DRAWABLE,NO_FRAME,NO_PROGRESS,MALFORMED};
typedef struct scenario {enum mode mode;uint64_t now,calls_at_pause;unsigned iterations,paused;bool bad,resumed;} scenario;
static uint64_t now_ns(void *data)
{
    scenario *s=data;uint64_t step=(s->mode==NO_FRAME||s->mode==NO_PROGRESS)?100000000:10000000;
    if(s->mode==MATURE_STALL&&s->iterations==2)step=2100000000;
    if(s->mode==STALL&&s->iterations==4)step=251000000;
    s->now+=step;return s->now;
}
static int queued(void *data,SDL_AudioStream *stream)
{scenario *s=data;(void)stream;return s->mode==STUCK||s->mode==MATURE_STALL?16384:0;}
static void push(Uint32 type,SDL_Scancode key)
{SDL_Event e;SDL_zero(e);e.type=type;e.key.scancode=key;SDL_PushEvent(&e);}
static void iteration(void *data,const jw_host_view *v)
{
    scenario *s=data;s->iterations++;
    if(s->iterations>500){s->bad=true;push(SDL_EVENT_QUIT,SDL_SCANCODE_UNKNOWN);}
    if(s->mode==STALL&&v->report->stalls){
        if(v->input->paused){
            if(!s->paused)s->calls_at_pause=v->report->calls;
            if(v->report->calls!=s->calls_at_pause)s->bad=true;
            if(++s->paused==3)push(SDL_EVENT_KEY_DOWN,SDL_SCANCODE_P);
        }else {s->resumed=true;if(v->report->calls>s->calls_at_pause+3)push(SDL_EVENT_QUIT,SDL_SCANCODE_UNKNOWN);}
    }
    if(s->mode==ZERO_DRAWABLE){
        if(s->iterations<=6&&v->report->calls)s->bad=true;
        if(s->iterations>6&&v->report->calls>3)push(SDL_EVENT_QUIT,SDL_SCANCODE_UNKNOWN);
    }
}
static bool drawable(void *data,int *w,int *h)
{scenario *s=data;if(s->mode==ZERO_DRAWABLE&&s->iterations<=6)*w=*h=0;return true;}
static void output(void *data,jw_advance_result *r)
{
    scenario *s=data;
    if(s->mode==NO_FRAME||s->mode==NO_PROGRESS){r->video.valid=r->audio.valid=0;r->stop_reason=JW_STOP_BUDGET;}
    if(s->mode==NO_PROGRESS){r->actual_steps=r->retired_instructions=r->interrupt_entries=r->idle_ticks=r->virtual_ticks=0;}
    if(s->mode==MALFORMED){r->video.valid=1;r->video.pixels=NULL;r->stop_reason=JW_STOP_OUTPUT;}
}
static int production(const char *path,enum mode mode)
{
    scenario s={.mode=mode,.now=1000000000};jw_host_hooks h={.iteration=iteration,.now_ns=now_ns,.queued=queued,.drawable=drawable,.output=output};
    jw_host_probe p={.data=&s,.hooks=&h};jw_host_options o={path,&p};jw_host_report r;jw_host_error e;int result;
    result=jw_host_run(&o,&r,&e);
    if(mode==STUCK||mode==MATURE_STALL){CHECK(result&&strstr(e.stage,"audio drain"));CHECK(r.calls==0&&s.now<=UINT64_C(3300000000)&&!r.stalls);}
    else if(mode==STALL){CHECK(!result&&!s.bad&&s.resumed&&r.stalls==1&&r.max_pump_gap_ns>250000000);}
    else if(mode==ZERO_DRAWABLE){CHECK(!result&&!s.bad&&r.calls>3);}
    else if(mode==NO_FRAME){CHECK(result&&strstr(e.stage,"video progress")&&r.no_output_calls>1);}
    else if(mode==NO_PROGRESS){CHECK(result&&strstr(e.stage,"machine progress")&&r.zero_progress_calls>1);}
    else CHECK(result&&strstr(e.stage,"video conversion"));
    CHECK(r.cleanup_mask==63&&r.max_budget<=4096&&r.max_lead_ticks<=262144&&r.max_pending_lead_ticks<=262144);
    jw_host_error_dispose(&e);
    return 0;
}
static int actual_device(void)
{
    int16_t samples[4096]={0};SDL_AudioSpec spec={SDL_AUDIO_S16,2,48000};SDL_AudioStream *stream;int before,after;uint64_t start;
    CHECK(SDL_Init(SDL_INIT_AUDIO));stream=SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK,&spec,NULL,NULL);CHECK(stream);
    CHECK(SDL_PauseAudioStreamDevice(stream));CHECK(SDL_PutAudioStreamData(stream,samples,sizeof(samples)));
    before=SDL_GetAudioStreamQueued(stream);CHECK(before==(int)sizeof(samples));SDL_Delay(20);CHECK(SDL_GetAudioStreamQueued(stream)==before);
    CHECK(SDL_ResumeAudioStreamDevice(stream));start=SDL_GetTicksNS();
    do{SDL_Delay(5);after=SDL_GetAudioStreamQueued(stream);CHECK(after>=0);}while(after==before&&SDL_GetTicksNS()-start<500000000);
    CHECK(after<before);SDL_DestroyAudioStream(stream);SDL_Quit();return 0;
}
int main(int argc,char **argv)
{
    unsigned i;CHECK(argc==2);CHECK(!budgets());
    for(i=STUCK;i<=MALFORMED;i++)CHECK(!production(argv[1],(enum mode)i));
    CHECK(!actual_device());puts("host loop: checked lead/headroom, deadlines, stalls, no-output/no-progress and real queue drain passed");return 0;
}
