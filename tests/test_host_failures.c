#include "host_runtime.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"host failures line %d: %s\n",__LINE__,#x);return 1;}}while(0)
typedef struct fault {const char *target;unsigned nth,seen,iterations,cleanup_count,rank;uint64_t cleanup_mask,calls,event_calls;bool fired,bad;int output_kind;SDL_AudioDeviceID device,physical,capture;} fault;
static void removal_event(fault *f)
{
    SDL_Event e;SDL_zero(e);e.type=SDL_EVENT_AUDIO_DEVICE_REMOVED;e.adevice.which=f->physical;
    if(f->output_kind==7)e.adevice.which=f->device;
    if(f->output_kind==10||f->output_kind==11)e.adevice.which=f->physical^UINT32_C(0x40000000);
    if(f->output_kind==12||f->output_kind==13){e.adevice.which=f->capture;e.adevice.recording=true;}
    if(f->output_kind==14||f->output_kind==15){e.adevice.which=f->device;e.adevice.recording=true;}
    if(!SDL_PushEvent(&e))f->bad=true;
    f->fired=true;f->event_calls=f->calls;
}
static bool fail(void *data,const char *stage)
{fault *f=data;if(!strcmp(stage,f->target)&&++f->seen==f->nth){f->fired=true;return true;}return false;}
static void cleanup(void *data,const char *name)
{
    static const char *names[6]={"stream","texture","renderer","window","machine","SDL"};
    fault *f=data;unsigned i;
    for(i=0;i<6;i++)if(!strcmp(name,names[i]))break;
    if(i==6||(f->cleanup_count&&i<=f->rank)||(f->cleanup_mask&(UINT64_C(1)<<i)))f->bad=true;
    else {f->rank=i;f->cleanup_count++;f->cleanup_mask|=UINT64_C(1)<<i;}
    SDL_SetError("cleanup changed the SDL error");
}
static void push(SDL_Scancode code,bool down)
{SDL_Event e;SDL_zero(e);e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.scancode=code;SDL_PushEvent(&e);}
static void iteration(void *data,const jw_host_view *v)
{
    fault *f=data;f->iterations++;
    f->device=SDL_GetAudioStreamDevice(v->stream);
    f->calls=v->report->calls;
    if(f->iterations==1&&f->output_kind>=8){
        int count=0;SDL_AudioDeviceID *ids=SDL_GetAudioPlaybackDevices(&count);
        if(!ids||count!=1||!SDL_IsAudioDevicePhysical(ids[0]))f->bad=true;
        else f->physical=ids[0];
        SDL_free(ids);
        if(f->output_kind==12||f->output_kind==13){
            ids=SDL_GetAudioRecordingDevices(&count);
            if(!ids||count<1||!SDL_IsAudioDevicePhysical(ids[0])||SDL_IsAudioDevicePlayback(ids[0]))f->bad=true;
            else f->capture=ids[0];
            SDL_free(ids);
        }
    }
    if(f->iterations==1){
        if(!strcmp(f->target,"audio pause")||!strcmp(f->target,"window title")||(!strcmp(f->target,"audio resume")&&f->nth==2))push(SDL_SCANCODE_P,true);
        if(!strcmp(f->target,"machine reset")||!strcmp(f->target,"audio clear"))push(SDL_SCANCODE_R,true);
        if(!strcmp(f->target,"audio shutdown pause")){SDL_Event e;SDL_zero(e);e.type=SDL_EVENT_QUIT;SDL_PushEvent(&e);}
        if(f->output_kind==6){SDL_Event e;SDL_zero(e);e.type=SDL_EVENT_AUDIO_DEVICE_REMOVED;e.adevice.which=SDL_GetAudioStreamDevice(v->stream);SDL_PushEvent(&e);}
        if(f->output_kind==8||f->output_kind==10||f->output_kind==12||f->output_kind==14)removal_event(f);
    }
    if(f->iterations==2&&!strcmp(f->target,"audio resume")&&f->nth==2){push(SDL_SCANCODE_P,false);push(SDL_SCANCODE_P,true);}
    if(f->output_kind>=10&&f->fired&&v->report->calls>=f->event_calls+3)push(SDL_SCANCODE_ESCAPE,true);
    if(f->iterations>1000){f->bad=true;push(SDL_SCANCODE_ESCAPE,true);}
}
static void wait_event(void *data,int milliseconds)
{
    fault *f=data;(void)milliseconds;
    if((f->output_kind==7||f->output_kind==9||f->output_kind==11||f->output_kind==13||f->output_kind==15)&&!f->fired)removal_event(f);
}
static void advance(void *data,uint32_t budget,const jw_input *in,const jw_host_view *v)
{fault *f=data;(void)budget;(void)in;(void)v;if(f->fired&&f->output_kind<10)f->bad=true;}
static void output(void *data,jw_advance_result *r)
{
    fault *f=data;if(!f->output_kind||f->output_kind>=6)return;f->fired=true;
    if(f->output_kind==1){r->video.valid=1;r->video.pixels=NULL;r->stop_reason=JW_STOP_OUTPUT;}
    if(f->output_kind==2){r->audio.valid=1;r->audio.samples=NULL;r->stop_reason=JW_STOP_OUTPUT;}
    if(f->output_kind==3){r->audio.valid=r->video.valid=0;r->stop_reason=JW_STOP_OUTPUT;}
    if(f->output_kind==4)r->status=JW_GUEST_FAULT;
    if(f->output_kind==5)r->retired_instructions=UINT32_MAX;
}
static int one(const char *path,const char *target,unsigned nth,uint64_t mask,int kind)
{
    char detail[4097];fault f={.target=target,.nth=nth,.output_kind=kind};jw_host_hooks h={.iteration=iteration,.fail=fail,.failure_detail=detail,.cleanup=cleanup,.advance=advance,.output=output,.wait=wait_event};
    jw_host_probe p={.data=&f,.hooks=&h};jw_host_options o={path,&p};jw_host_report r;jw_host_error e;int result;
    memset(detail,'x',sizeof(detail)-1);memcpy(detail,"injected operation: ",20);detail[sizeof(detail)-1]=0;
    result=jw_host_run(&o,&r,&e);
    if(kind>=10){
        CHECK(!result&&f.fired&&!f.bad&&r.calls>=f.event_calls+3&&r.cleanup_mask==63);
        jw_host_error_dispose(&e);printf("HOST_IGNORED_REMOVAL_OK case=%d\n",kind);return 0;
    }
    if(!result||strcmp(e.stage,target)||!e.detail||!e.recovery||!e.recovery[0]||f.bad||r.cleanup_mask!=mask||f.cleanup_mask!=mask||(!kind&&!f.fired)){
        fprintf(stderr,"fault %s result %d stage %s mask %llu/%llu fired %d bad %d\n",target,result,e.stage,(unsigned long long)r.cleanup_mask,(unsigned long long)mask,f.fired,f.bad);
        jw_host_error_dispose(&e);return 1;
    }
    if(!kind)CHECK(!strcmp(e.detail,detail));
    jw_host_error_dispose(&e);CHECK(!e.detail&&!e.recovery);
    printf("HOST_FAILURE_OK %s cleanup=%llu\n",target,(unsigned long long)mask);return 0;
}
int main(int argc,char **argv)
{
    static const struct {const char *name;uint64_t mask;} cases[]={
        {"profile query",0},{"machine create",0},{"guest admission",16},{"SDL init",48},
        {"window create",48},{"renderer create",56},{"window show",60},{"window minimum",60},{"render geometry",60},
        {"texture create",60},{"texture sampling",62},{"audio enumerate",62},{"audio open",62},{"audio device query",63},
        {"audio resume",63},{"audio queue",63},{"drawable query",63},{"render color",63},
        {"render clear",63},{"render texture",63},{"render present",63},{"texture upload",63},
        {"audio put",63},{"audio pause",63},{"window title",63},{"machine reset",63},
        {"audio clear",63},{"machine advance",63},{"audio shutdown pause",63}};
    size_t i;
    if(argc==4&&!strcmp(argv[1],"--case"))return one(argv[3],argv[2],1,63,0);
    CHECK(argc==2);
    for(i=0;i<sizeof(cases)/sizeof(cases[0]);i++)CHECK(!one(argv[1],cases[i].name,1,cases[i].mask,0));
    CHECK(!one(argv[1],"audio resume",2,63,0));
    CHECK(!one(argv[1],"video conversion",1,63,1));CHECK(!one(argv[1],"audio cadence",1,63,2));
    CHECK(!one(argv[1],"machine output",1,63,3));CHECK(!one(argv[1],"machine advance",999,63,4));
    CHECK(!one(argv[1],"machine progress",1,63,5));CHECK(!one(argv[1],"audio device",1,63,6));
    CHECK(!one(argv[1],"audio device",1,63,7));
    CHECK(!one(argv[1],"audio device",1,63,8));CHECK(!one(argv[1],"audio device",1,63,9));
    for(i=10;i<=15;i++)CHECK(!one(argv[1],"unrelated removal",1,63,(int)i));
    puts("HOST_FAILURES_COMPLETE checked-operation failures preserve full diagnostics and exact ownership cleanup");return 0;
}
