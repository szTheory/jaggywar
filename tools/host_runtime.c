#define _POSIX_C_SOURCE 200809L
#include "host_runtime.h"
#include <errno.h>
#include <fcntl.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static uint64_t ceil64(uint64_t t) { return t/64+(t%64!=0); }
static bool injected(const jw_host_hooks *,void *,const char *);
static uint32_t key_mask(SDL_Scancode key)
{
    return key==SDL_SCANCODE_LEFT?JW_PAD_LEFT:key==SDL_SCANCODE_RIGHT?JW_PAD_RIGHT:key==SDL_SCANCODE_A?JW_PAD_A:0;
}
void jw_host_reduce(jw_host_input *in,const SDL_Event *ev)
{
    SDL_Scancode key; bool down;
    if(ev->type==SDL_EVENT_QUIT||ev->type==SDL_EVENT_WINDOW_CLOSE_REQUESTED){in->quit=true;return;}
    if(ev->type==SDL_EVENT_WINDOW_MINIMIZED||ev->type==SDL_EVENT_WINDOW_FOCUS_LOST){
        size_t i;
        for(i=0;i<SDL_SCANCODE_COUNT;i++)if(in->held[i])in->suppressed[i]=true;
        in->desired_mask=0;in->release_pending=true;in->paused=true;in->focus_paused=true;
        if(ev->type==SDL_EVENT_WINDOW_MINIMIZED)in->minimized=true;
        return;
    }
    if(ev->type==SDL_EVENT_WINDOW_RESTORED){in->minimized=false;return;}
    if(ev->type!=SDL_EVENT_KEY_DOWN&&ev->type!=SDL_EVENT_KEY_UP)return;
    key=ev->key.scancode;if(key<=SDL_SCANCODE_UNKNOWN||key>=SDL_SCANCODE_COUNT)return;
    down=ev->type==SDL_EVENT_KEY_DOWN;
    if(!down){in->held[key]=false;in->suppressed[key]=false;in->desired_mask&=~key_mask(key);return;}
    if(in->held[key]||ev->key.repeat)return;
    in->held[key]=true;
    if(key==SDL_SCANCODE_ESCAPE){in->quit=true;return;}
    if(in->suppressed[key])return;
    if(key==SDL_SCANCODE_P){
        size_t i;if(in->minimized)return;
        in->paused=!in->paused;in->focus_paused=false;
        if(in->paused)for(i=0;i<SDL_SCANCODE_COUNT;i++)if(in->held[i]&&key_mask((SDL_Scancode)i))in->suppressed[i]=true;
        if(in->paused)in->desired_mask=0;
        return;
    }
    if(key==SDL_SCANCODE_R){in->reset=true;return;}
    if(in->paused){in->suppressed[key]=true;return;}
    in->desired_mask|=key_mask(key);
}
void jw_host_latch(jw_host_input *in)
{
    if(!in->boundary_open)return;
    in->installed_mask=in->release_pending?0:in->desired_mask;
    in->release_pending=false;in->boundary_open=false;
}
const char *jw_host_title(const jw_host_input *in)
{return in->paused?(in->focus_paused?"Paused · press fresh P · Jaggywar":"Paused · press P · Jaggywar"):"Jaggywar";}
static bool removed_selected(const SDL_Event *event,SDL_AudioDeviceID logical,SDL_AudioDeviceID physical)
{return event->type==SDL_EVENT_AUDIO_DEVICE_REMOVED&&!event->adevice.recording&&(event->adevice.which==logical||event->adevice.which==physical);}
static bool host_wait(const jw_host_hooks *hooks,void *data,jw_host_input *input,int milliseconds,SDL_AudioDeviceID device,SDL_AudioDeviceID physical,bool *disconnected)
{
    SDL_Event e;
    if(hooks&&hooks->wait)hooks->wait(data,milliseconds);
    if(SDL_WaitEventTimeout(&e,milliseconds)){
        if(removed_selected(&e,device,physical))*disconnected=true;
        jw_host_reduce(input,&e);
        return e.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED||e.type==SDL_EVENT_WINDOW_RESTORED||e.type==SDL_EVENT_WINDOW_EXPOSED;
    }
    return false;
}
int jw_host_rgba(const jw_video *v,const jw_profile *p,uint8_t *out,size_t size)
{
    size_t x,y,storage;
    if(!v||!p||!out||v->valid!=1||!v->pixels||v->format!=JW_PIXELS_XRGB8888||v->interlaced||
       v->width!=JW_HOST_WIDTH||v->height!=JW_HOST_HEIGHT||size<JW_HOST_FRAME_BYTES||
       p->max_video_height<v->height||p->max_video_width<v->width||
       p->max_video_width>SIZE_MAX/p->max_video_height)return 0;
    storage=(size_t)p->max_video_width*p->max_video_height;
    if(v->stride_pixels<v->width||storage<v->width||
       v->stride_pixels>(storage-v->width)/(v->height-1))return 0;
    for(y=0;y<v->height;y++)for(x=0;x<v->width;x++){
        uint32_t c=v->pixels[y*v->stride_pixels+x];size_t n=(y*v->width+x)*4;
        out[n]=(uint8_t)(c>>16);out[n+1]=(uint8_t)(c>>8);out[n+2]=(uint8_t)c;out[n+3]=255;
    }
    return 1;
}
int jw_host_audio_offer(jw_host_timeline *t,const jw_audio *a,uint64_t tick)
{
    uint64_t start,end;
    if(!t||!a||t->pending||a->valid!=1||!a->samples||!a->frame_periods||a->frames!=1||
       a->channels!=2||a->format!=JW_AUDIO_S16_INTERLEAVED||a->sample_rate!=1500||
       a->rate_numerator!=48000||a->rate_denominator!=32||a->ticks_per_frame!=2048||
       a->cadence_varies||a->frame_periods[0]!=2048||tick>UINT64_MAX-2048||
       (t->offered&&(tick<t->last_tick||tick-t->last_tick<2048)))return 0;
    start=ceil64(tick);end=ceil64(tick+2048);
    if(start<t->cursor||end-start!=32)return 0;
    t->pair[0]=a->samples[0];t->pair[1]=a->samples[1];t->start=start;t->end=end;
    t->last_tick=tick;t->offered=true;t->pending=true;return 1;
}
int jw_host_audio_prepare(const jw_host_timeline *t,uint64_t tick,size_t free_frames,
    int16_t *out,size_t capacity,size_t *frames,jw_host_audio_commit_state *commit)
{
    uint64_t limit,cursor;size_t n=0,bound;
    if(!t||!out||!frames||!commit||capacity>JW_HOST_QUEUE_MAX||free_frames>JW_HOST_QUEUE_MAX)return 0;
    *frames=0;commit->cursor=t->cursor;commit->consume=false;
    bound=free_frames<capacity?free_frames:capacity;cursor=t->cursor;
    limit=t->pending?t->start:tick/64;
    if(t->pending&&cursor>t->start)return 0;
    while(cursor<limit&&n<bound){out[n*2]=0;out[n*2+1]=0;n++;cursor++;}
    if(t->pending&&cursor==t->start){
        if(bound-n>=32){size_t i;for(i=0;i<32;i++){out[(n+i)*2]=t->pair[0];out[(n+i)*2+1]=t->pair[1];}
            n+=32;cursor=t->end;commit->consume=true;
        }else if(!n)return JW_HOST_BACKPRESSURE;
    }
    commit->cursor=cursor;*frames=n;return 1;
}
void jw_host_audio_commit(jw_host_timeline *t,const jw_host_audio_commit_state *c)
{t->cursor=c->cursor;if(c->consume)t->pending=false;}
int jw_host_audio_put(SDL_AudioStream *stream,jw_host_timeline *t,const int16_t *data,size_t frames,const jw_host_audio_commit_state *commit)
{
    if(!t||!commit||!data||!frames||frames>JW_HOST_QUEUE_MAX||frames>(size_t)INT_MAX/4)return 0;
    if(!SDL_PutAudioStreamData(stream,data,(int)(frames*4)))return 0;
    jw_host_audio_commit(t,commit);return 1;
}
int jw_host_budget(jw_host_clock *c,uint64_t now,uint64_t tick,uint64_t end,uint32_t *budget)
{
    uint64_t elapsed,seconds,remainder,delta,wall,limit,room;
    *budget=0;
    if(!c->initialized){c->epoch_ns=now;c->epoch_tick=tick;c->initialized=true;}
    if(now<c->epoch_ns)return 0;
    elapsed=now-c->epoch_ns;seconds=elapsed/UINT64_C(1000000000);remainder=elapsed%UINT64_C(1000000000);
    if(seconds>UINT64_MAX/3072000)return 0;
    delta=seconds*3072000;
    remainder=remainder*3072000/UINT64_C(1000000000);
    if(delta>UINT64_MAX-remainder)return 0;
    delta+=remainder;if(c->epoch_tick>UINT64_MAX-delta)return 0;wall=c->epoch_tick+delta;
    if(wall>UINT64_MAX-262144)return 0;
    limit=wall+262144;if(tick>limit||end>limit)return 1;
    room=limit-(tick>end?tick:end);if(room<=2112)return 1;room-=2112;
    *budget=(uint32_t)(room>4096?4096:room);return 1;
}
static int draw_checked(SDL_Renderer *renderer,SDL_Texture *texture,bool populated,const jw_host_hooks *hooks,void *data,const char **stage)
{
    *stage="render color";if(injected(hooks,data,*stage)||!SDL_SetRenderDrawColor(renderer,0,0,0,255))return 0;
    *stage="render clear";if(injected(hooks,data,*stage)||!SDL_RenderClear(renderer))return 0;
    *stage="render texture";return !populated||(!injected(hooks,data,*stage)&&SDL_RenderTexture(renderer,texture,NULL,NULL));
}
int jw_host_draw(SDL_Renderer *renderer,SDL_Texture *texture,bool populated)
{const char *stage;return draw_checked(renderer,texture,populated,NULL,NULL,&stage);}
void jw_host_error_dispose(jw_host_error *e)
{
    if(e->owns_detail)free((void *)e->detail);
    if(e->owns_recovery)free((void *)e->recovery);
    memset(e,0,sizeof(*e));
}
static const char *error_copy(const char *text,bool *owned)
{
    size_t size=strlen(text)+1;char *copy=malloc(size);
    *owned=copy!=NULL;if(!copy)return "out of memory capturing operation detail";
    memcpy(copy,text,size);return copy;
}
static int host_error(jw_host_error *e,const char *stage,const char *detail,const char *recovery)
{
    snprintf(e->stage,sizeof(e->stage),"%s",stage);
    e->detail=error_copy(detail&&detail[0]?detail:"operation refused",&e->owns_detail);
    e->recovery=error_copy(recovery,&e->owns_recovery);return 1;
}
static bool injected(const jw_host_hooks *hooks,void *data,const char *stage)
{
    if(hooks&&hooks->fail&&hooks->fail(data,stage)){
        SDL_SetError("%s",hooks->failure_detail?hooks->failure_detail:"injected checked-operation failure");return true;
    }
    return false;
}
/* Read at most capacity bytes; the caller passes profile.max_content_bytes + 1,
 * so a file may hold at most capacity - 1 content bytes. This route is
 * hard-coded to profile 2 and is not a profile-6 admission path. */
static int read_guest(const char *path,uint8_t *bytes,size_t capacity,size_t *size)
{
    struct stat s;size_t n=0;int fd=open(path,O_RDONLY|O_NONBLOCK);int saved=0;
    if(fd<0)return 0;
    if(capacity==0||fstat(fd,&s)||!S_ISREG(s.st_mode)||s.st_size<0||(size_t)s.st_size>capacity-1u){(void)close(fd);errno=EINVAL;return 0;}
    while(n<capacity){
        ssize_t got=read(fd,bytes+n,capacity-n);
        if(got<0){if(errno==EINTR)continue;saved=errno;break;}
        if(!got)break;
        n+=(size_t)got;
    }
    if(close(fd)&&!saved)saved=errno;
    if(saved){errno=saved;return 0;}
    *size=n;return n<capacity;
}
static uint64_t host_now(const jw_host_hooks *hooks,void *data)
{return hooks&&hooks->now_ns?hooks->now_ns(data):SDL_GetTicksNS();}
int jw_host_run(const jw_host_options *o,jw_host_report *r,jw_host_error *e)
{
    jw_profile profile; jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    jw_machine *machine=NULL;SDL_Window *window=NULL;SDL_Renderer *renderer=NULL;
    SDL_Texture *texture=NULL;SDL_AudioStream *stream=NULL;SDL_AudioSpec spec={SDL_AUDIO_S16,2,48000};
    jw_host_input input={0};jw_host_timeline timeline={0};jw_host_clock clock={0};
    uint8_t bytes[JW_MAX_CONTENT_BYTES+1],rgba[JW_HOST_FRAME_BYTES];int16_t audio[JW_HOST_QUEUE_MAX*2];
    size_t size=0;bool initialized=false,populated=false,device_paused=false,redraw=true,disconnected=false;
    SDL_AudioDeviceID audio_device=0,physical_device=0;
    uint64_t start=SDL_GetPerformanceCounter(),frequency=SDL_GetPerformanceFrequency();
    uint64_t last_frame=0,last_iteration=0,drain_start=0,frame_active=0,progress_active=0,last_field_tick=0;
    bool drain_active=false,active_last=false;
    int previous_queued=0,failed=1;const jw_host_probe *probe=o?o->probe:NULL;
    const jw_host_hooks *hooks=probe?probe->hooks:NULL;
    memset(r,0,sizeof(*r));memset(e,0,sizeof(*e));
#define FAIL(stage,detail,recovery) do {host_error(e,stage,detail,recovery);goto cleanup;}while(0)
#define SDL_OP(stage,expr) do {if(injected(hooks,probe?probe->data:NULL,stage)||!(expr))FAIL(stage,SDL_GetError(),"check the SDL runtime and selected device, then retry");}while(0)
#define API_INJECT(stage) do {if(injected(hooks,probe?probe->data:NULL,stage))FAIL(stage,SDL_GetError(),"check the core and selected guest, then retry");}while(0)
    if(!o||!o->guest_path)FAIL("content","missing guest path","use jaggywar-host <guest.jgd>");
    if(SDL_GetVersion()!=SDL_VERSIONNUM(3,4,10))FAIL("SDL runtime","expected SDL3 3.4.10","select the matching external SDL runtime");
    API_INJECT("profile query");
    {jw_status s=jw_profile_query(config.profile_id,&profile);if(s!=JW_OK)FAIL("profile query",jw_status_string(s),"use the selected API 3 profile 2 library");
     /* Query before reading: the fixed stack buffer cannot hold a larger queried
      * bound, so refuse rather than truncate. This stays a profile-2 route and is
      * not a profile-6 admission path. */
     if((size_t)profile.max_content_bytes+1u>sizeof(bytes))FAIL("content read","profile content bound exceeds the host buffer","select a profile 2 library with a bounded content size");
     if(!read_guest(o->guest_path,bytes,(size_t)profile.max_content_bytes+1u,&size))FAIL("content read",strerror(errno),"check the guest path, regular-file type and bounded size");
     API_INJECT("machine create");
     s=jw_machine_create(&config,&machine);if(s!=JW_OK)FAIL("machine create",jw_status_string(s),"check available memory and the core library");
     API_INJECT("guest admission");
     s=jw_machine_load(machine,bytes,size);if(s!=JW_OK)FAIL("guest admission",jw_status_string(s),"select a supported profile 2 JGD1 guest");}
    initialized=true;SDL_OP("SDL init",SDL_Init(SDL_INIT_VIDEO|SDL_INIT_AUDIO));
    /* Match SDL's combined constructor: renderer setup may recreate a window.
     * Keep it hidden until that work completes, avoiding transient focus loss. */
    SDL_OP("window create",window=SDL_CreateWindow("Jaggywar",800,600,SDL_WINDOW_HIDDEN|SDL_WINDOW_RESIZABLE|SDL_WINDOW_HIGH_PIXEL_DENSITY));
    SDL_OP("renderer create",renderer=SDL_CreateRenderer(window,NULL));
    SDL_OP("window show",SDL_ShowWindow(window));
    SDL_OP("window minimum",SDL_SetWindowMinimumSize(window,320,240));
    SDL_OP("render geometry",SDL_SetRenderLogicalPresentation(renderer,JW_HOST_WIDTH,JW_HOST_HEIGHT,SDL_LOGICAL_PRESENTATION_LETTERBOX));
    SDL_OP("texture create",texture=SDL_CreateTexture(renderer,SDL_PIXELFORMAT_RGBA32,SDL_TEXTUREACCESS_STREAMING,JW_HOST_WIDTH,JW_HOST_HEIGHT));
    SDL_OP("texture sampling",SDL_SetTextureScaleMode(texture,SDL_SCALEMODE_NEAREST));
    {
        int count=0;SDL_AudioDeviceID *devices=NULL;
        SDL_OP("audio enumerate",devices=SDL_GetAudioPlaybackDevices(&count));
        if(count<1){SDL_free(devices);FAIL("audio enumerate","no physical playback device is available","connect a playback device and restart the host");}
        physical_device=devices[0];SDL_free(devices);
        if(!SDL_IsAudioDevicePhysical(physical_device)||!SDL_IsAudioDevicePlayback(physical_device))FAIL("audio selection","enumeration did not identify a physical playback device","check the SDL audio backend and restart");
    }
    /* Pin one concrete route: default-opened logical devices can migrate and
     * SDL's zombie device continues draining after physical removal. */
    SDL_OP("audio open",stream=SDL_OpenAudioDeviceStream(physical_device,&spec,NULL,NULL));
    audio_device=SDL_GetAudioStreamDevice(stream);
    SDL_OP("audio device query",SDL_GetAudioDeviceFormat(SDL_GetAudioStreamDevice(stream),&r->device_spec,&r->device_frames));
    SDL_OP("audio resume",SDL_ResumeAudioStreamDevice(stream));
    r->cocoa=strcmp(SDL_GetCurrentVideoDriver(),"cocoa")==0;
    r->dummy_audio=strcmp(SDL_GetCurrentAudioDriver(),"dummy")==0;
    r->shown=(SDL_GetWindowFlags(window)&(SDL_WINDOW_HIDDEN|SDL_WINDOW_MINIMIZED))==0;
    input.boundary_open=true;last_frame=last_iteration=host_now(hooks,probe?probe->data:NULL);
    for(;;){
        SDL_Event event;uint64_t now=host_now(hooks,probe?probe->data:NULL),delta;uint32_t budget;int queued,w,h;
        jw_host_view view={&input,&timeline,r,stream,window,now};
        if(hooks&&hooks->iteration)hooks->iteration(probe->data,&view);
        if(probe&&input.boundary_open&&probe->boundary&&probe->boundary(probe->data,r->fields))FAIL("test input","event injection refused","inspect the verification script");
        while(SDL_PollEvent(&event)){
            if(removed_selected(&event,audio_device,physical_device))disconnected=true;
            jw_host_reduce(&input,&event);
            if(event.type==SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED||event.type==SDL_EVENT_WINDOW_EXPOSED||event.type==SDL_EVENT_WINDOW_RESTORED)redraw=true;
        }
        if(input.quit){if(probe&&probe->accepted_quit)probe->accepted_quit(probe->data);break;}
        if(disconnected)FAIL("audio device","selected device disconnected","check the selected audio device and retry");
        if(now<last_iteration)FAIL("host clock","monotonic clock moved backwards","restart the host");
        delta=now-last_iteration;if(delta>r->max_pump_gap_ns)r->max_pump_gap_ns=delta;
        if(injected(hooks,probe?probe->data:NULL,"audio queue"))FAIL("audio queue",SDL_GetError(),"check the audio device and retry");
        queued=hooks&&hooks->queued?hooks->queued(probe->data,stream):SDL_GetAudioStreamQueued(stream);
        if(queued<0)FAIL("audio queue",SDL_GetError(),"check the audio device and retry");
        if(queued>JW_HOST_QUEUE_MAX*4||queued%4)FAIL("audio queue","source byte bound or alignment exceeded","check the SDL stream input format");
        if((uint32_t)queued>r->queue_high_bytes)r->queue_high_bytes=(uint32_t)queued;
        if(!input.paused&&queued){
            if(!drain_active||queued<previous_queued){drain_start=now;drain_active=true;}
            else if(now-drain_start>=UINT64_C(2000000000))FAIL("audio drain","source queue did not drain within two seconds","check the audio device and retry");
        }else drain_active=false;
        previous_queued=queued;
        if(delta>UINT64_C(250000000)&&!input.paused){SDL_Event lost;SDL_zero(lost);lost.type=SDL_EVENT_WINDOW_FOCUS_LOST;jw_host_reduce(&input,&lost);r->stalls++;}
        if(active_last&&!input.paused){
            if(delta>=UINT64_C(2000000000)-progress_active)FAIL("machine progress","no guest progress within two active seconds","check the core and guest profile");
            progress_active+=delta;
            if(delta>=UINT64_C(2000000000)-frame_active)FAIL("video progress","no complete frame within two active seconds","check the guest output and retry");
            frame_active+=delta;
        }
        active_last=false;
        last_iteration=now;
        if(input.reset){
            bool paused=input.paused,focus=input.focus_paused,minimized=input.minimized;
            bool p_down=input.held[SDL_SCANCODE_P],r_down=input.held[SDL_SCANCODE_R];
            jw_status s;API_INJECT("machine reset");s=jw_machine_reset(machine);if(s!=JW_OK)FAIL("machine reset",jw_status_string(s),"retry the guest from a fresh launch");
            SDL_OP("audio clear",SDL_ClearAudioStream(stream));memset(&timeline,0,sizeof(timeline));memset(&clock,0,sizeof(clock));
            memset(&input,0,sizeof(input));input.paused=paused;input.focus_paused=focus;input.minimized=minimized;input.boundary_open=true;
            input.held[SDL_SCANCODE_P]=p_down;input.held[SDL_SCANCODE_R]=r_down;
            r->ticks=r->fields=r->pairs=0;r->resets++;populated=false;redraw=true;last_frame=now;drain_active=false;frame_active=progress_active=0;last_field_tick=0;
        }
        if(input.paused!=device_paused){
            if(input.paused){SDL_OP("audio pause",SDL_PauseAudioStreamDevice(stream));r->pauses++;if(input.focus_paused)r->focus_pauses++;}
            else {SDL_OP("audio resume",SDL_ResumeAudioStreamDevice(stream));clock.initialized=false;last_frame=now;drain_active=false;}
            device_paused=input.paused;
        }
        if(strcmp(SDL_GetWindowTitle(window),jw_host_title(&input)))SDL_OP("window title",SDL_SetWindowTitle(window,jw_host_title(&input)));
        SDL_OP("drawable query",SDL_GetCurrentRenderOutputSize(renderer,&w,&h));
        if(hooks&&hooks->drawable&&!hooks->drawable(probe->data,&w,&h))FAIL("drawable query",SDL_GetError(),"check the window and display");
        if(redraw&&w>0&&h>0&&!input.minimized){
            const char *stage;
            if(!draw_checked(renderer,texture,populated,hooks,probe?probe->data:NULL,&stage))FAIL(stage,SDL_GetError(),"check the renderer and display, then retry");
            if(probe&&probe->before_present&&probe->before_present(probe->data,renderer,populated))FAIL("test readback","presented pixels differ","inspect the raw and rendered frame evidence");
            if(probe&&probe->before_present)r->readbacks++;
            SDL_OP("render present",SDL_RenderPresent(renderer));r->presents++;redraw=false;
        }
        if(input.paused||input.minimized||w<=0||h<=0){r->waits++;redraw|=host_wait(hooks,probe?probe->data:NULL,&input,10,audio_device,physical_device,&disconnected);continue;}
        active_last=true;
        jw_host_latch(&input);
        {
            size_t frames=0; jw_host_audio_commit_state commit;size_t free_frames=JW_HOST_QUEUE_MAX-(size_t)queued/4;
            int prepared=jw_host_audio_prepare(&timeline,r->ticks,free_frames,audio,JW_HOST_QUEUE_TARGET,&frames,&commit);
            if(!prepared)FAIL("audio conversion","invalid absolute timeline","select the supported guest cadence");
            if(frames){size_t i;
                if(frames>(size_t)INT_MAX/4)FAIL("audio byte count","conversion overflow","restart the host");
                SDL_OP("audio put",jw_host_audio_put(stream,&timeline,audio,frames,&commit));r->audio_frames+=frames;
                previous_queued=queued+(int)(frames*4);
                for(i=0;i<frames;i++)if(audio[i*2]||audio[i*2+1])r->nonzero_frames++;
                continue;
            }
            if(timeline.pending||queued>=JW_HOST_QUEUE_TARGET*4){active_last=false;r->waits++;redraw|=host_wait(hooks,probe?probe->data:NULL,&input,1,audio_device,physical_device,&disconnected);continue;}
        }
        if(timeline.end>UINT64_MAX/64)FAIL("host clock","pending endpoint overflow","restart the host");
        if(!jw_host_budget(&clock,now,r->ticks,timeline.end*64,&budget))FAIL("host clock","time arithmetic overflow","restart the host");
        {uint32_t capacity=(uint32_t)(JW_HOST_QUEUE_MAX-(size_t)queued/4)*64;
         capacity=capacity>2112?capacity-2112:0;if(budget>capacity)budget=capacity;}
        if(!budget){active_last=false;r->waits++;redraw|=host_wait(hooks,probe?probe->data:NULL,&input,1,audio_device,physical_device,&disconnected);continue;}
        {
            jw_input in={{input.installed_mask,0}};jw_advance_result result; jw_status status;
            if(hooks&&hooks->advance)hooks->advance(probe->data,budget,&in,&view);
            if(probe&&probe->machine_call)probe->machine_call(probe->data);
            r->calls++;if(input.quit)r->calls_after_quit++;
            if(budget>r->max_budget)r->max_budget=budget;
            API_INJECT("machine advance");
            status=jw_machine_advance(machine,budget,&in,&result);
            if(hooks&&hooks->output)hooks->output(probe->data,&result);
            if(status!=JW_OK||result.status!=JW_OK)FAIL("machine advance",jw_status_string(status!=JW_OK?status:result.status),"select a supported guest or inspect its fault");
            if(result.stop_reason!=JW_STOP_OUTPUT&&result.stop_reason!=JW_STOP_BUDGET&&result.stop_reason!=JW_STOP_WAITING)
                FAIL("machine stop","unexpected stop reason","check the selected guest");
            if(result.stop_reason==JW_STOP_OUTPUT&&!result.video.valid&&!result.audio.valid)
                FAIL("machine output","declared output is absent","check the core output contract");
            if(result.actual_steps>budget||r->ticks>UINT64_MAX-result.actual_steps||
               result.retired_instructions>result.actual_steps||result.idle_ticks>result.actual_steps||
               result.virtual_ticks!=result.actual_steps||(uint64_t)result.retired_instructions+result.idle_ticks+result.interrupt_entries!=result.actual_steps)
                FAIL("machine progress","inconsistent bounded work counters","check the core and guest profile");
            if(!result.actual_steps){
                if(result.video.valid||result.audio.valid)FAIL("machine progress","output declared without committed work","check the core profile");
                r->zero_progress_calls++;r->waits++;redraw|=host_wait(hooks,probe?probe->data:NULL,&input,1,audio_device,physical_device,&disconnected);continue;
            }
            progress_active=0;
            r->ticks+=result.actual_steps;
            if((result.video.valid||result.audio.valid)&&result.stop_reason!=JW_STOP_OUTPUT)FAIL("machine output","event stop reason differs","check the core output contract");
            if(!result.video.valid&&!result.audio.valid)r->no_output_calls++;
            if(result.video.valid){
                if(result.video.field_index!=r->fields||!jw_host_rgba(&result.video,&profile,rgba,sizeof(rgba)))FAIL("video conversion","invalid frame shape, extent or sequence","use the supported complete 160×120 guest output");
                if(probe&&probe->frame&&probe->frame(probe->data,rgba,r->fields))FAIL("test raw frame","guest semantic feature differs","inspect the guest and input script");
                SDL_OP("texture upload",SDL_UpdateTexture(texture,NULL,rgba,JW_HOST_WIDTH*4));r->uploads++;r->fields++;
                if(r->interval_count<16){r->frame_intervals_ns[r->interval_count]=now-last_frame;r->field_work_ticks[r->interval_count]=r->ticks-last_field_tick;r->interval_count++;}
                populated=true;redraw=true;input.boundary_open=true;last_frame=now;last_field_tick=r->ticks;frame_active=0;
            }
            if(result.audio.valid){
                if(!jw_host_audio_offer(&timeline,&result.audio,r->ticks))FAIL("audio cadence","unsupported or malformed sparse audio","use 1500 Hz/P2048 S16 stereo guest output");
                r->pairs++;
            }
            {uint64_t wall=0,lead,pending_lead;jw_host_clock origin=clock;uint32_t ignored;
             origin.epoch_tick=0;
             if(!jw_host_budget(&origin,now,0,0,&ignored))FAIL("host clock","elapsed-time conversion overflow","restart the host");
             /* budget already checked this split arithmetic; derive its epoch tick. */
             wall=clock.epoch_tick+((now-clock.epoch_ns)/UINT64_C(1000000000))*3072000+((now-clock.epoch_ns)%UINT64_C(1000000000))*3072000/UINT64_C(1000000000);
             lead=r->ticks>wall?r->ticks-wall:0;
             if(timeline.end>UINT64_MAX/64)FAIL("host lead","presentation endpoint overflow","restart the host");
             pending_lead=timeline.end*64>wall?timeline.end*64-wall:0;
             if(lead>262144||pending_lead>262144)FAIL("host lead","machine or presentation lead exceeded","check bounded work admission");
             if(lead>r->max_lead_ticks)r->max_lead_ticks=lead;
             if(pending_lead>r->max_pending_lead_ticks)r->max_pending_lead_ticks=pending_lead;}
        }
    }
    failed=0;
cleanup:
#define OBSERVE_CLEANUP(name) do {if(hooks&&hooks->cleanup)hooks->cleanup(probe->data,name);}while(0)
    if(stream){if((injected(hooks,probe?probe->data:NULL,"audio shutdown pause")||!SDL_PauseAudioStreamDevice(stream))&&!failed)failed=host_error(e,"audio shutdown pause",SDL_GetError(),"check the audio device and retry");OBSERVE_CLEANUP("stream");SDL_DestroyAudioStream(stream);r->cleanup_mask|=1;}
    if(texture){OBSERVE_CLEANUP("texture");SDL_DestroyTexture(texture);r->cleanup_mask|=2;}
    if(renderer){OBSERVE_CLEANUP("renderer");SDL_DestroyRenderer(renderer);r->cleanup_mask|=4;}
    if(window){OBSERVE_CLEANUP("window");SDL_DestroyWindow(window);r->cleanup_mask|=8;}
    if(machine){OBSERVE_CLEANUP("machine");jw_machine_destroy(machine);r->cleanup_mask|=16;}
    if(initialized){OBSERVE_CLEANUP("SDL");SDL_Quit();r->cleanup_mask|=32;}
    {uint64_t elapsed=SDL_GetPerformanceCounter()-start;
     r->elapsed_ns=(elapsed/frequency)*UINT64_C(1000000000)+(elapsed%frequency)*UINT64_C(1000000000)/frequency;}
    if(!failed&&probe&&probe->finish&&probe->finish(probe->data,r))failed=host_error(e,"test completion","required evidence is absent","inspect the verification report");
    return failed;
#undef SDL_OP
#undef API_INJECT
#undef OBSERVE_CLEANUP
#undef FAIL
}
