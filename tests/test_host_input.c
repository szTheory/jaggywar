#include "host_runtime.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"host input line %d: %s\n",__LINE__,#x);return 1;}}while(0)
static void reduce(jw_host_input *i,SDL_Scancode key,bool down,bool repeat)
{SDL_Event e;SDL_zero(e);e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.scancode=key;e.key.repeat=repeat;jw_host_reduce(i,&e);}
static int push(SDL_Scancode key,bool down)
{SDL_Event e;SDL_zero(e);e.type=down?SDL_EVENT_KEY_DOWN:SDL_EVENT_KEY_UP;e.key.scancode=key;return !SDL_PushEvent(&e);}
typedef struct script {unsigned phase,paused_iterations,waits;bool bad,saw_old,saw_zero,resize_requested,resized,restored;uint64_t calls,ticks,cursor,fields,presents_before_resize,presents_before_restore;int queued;jw_host_timeline pending;uint8_t retained[JW_HOST_FRAME_BYTES];} script;
static int copied_frame(void *data,const uint8_t *rgba,uint64_t index)
{script *s=data;(void)index;memcpy(s->retained,rgba,sizeof(s->retained));return 0;}
static int redraw_readback(void *data,SDL_Renderer *renderer,bool populated)
{
    script *s=data;SDL_Surface *raw,*rgba;int x,y;
    if(!populated||!((s->phase==3&&s->resize_requested)||s->phase==10))return 0;
    if(!SDL_SetRenderLogicalPresentation(renderer,0,0,SDL_LOGICAL_PRESENTATION_DISABLED))return 1;
    raw=SDL_RenderReadPixels(renderer,NULL);
    if(!SDL_SetRenderLogicalPresentation(renderer,160,120,SDL_LOGICAL_PRESENTATION_LETTERBOX)){if(raw)SDL_DestroySurface(raw);return 1;}
    if(!raw)return 1;
    rgba=SDL_ConvertSurface(raw,SDL_PIXELFORMAT_RGBA32);SDL_DestroySurface(raw);if(!rgba)return 1;
    if(rgba->w!=500||rgba->h!=300){SDL_DestroySurface(rgba);return 1;}
    for(y=0;y<300;y++)for(x=0;x<500;x++){
        const uint8_t black[4]={0,0,0,255};const uint8_t *expected=black;
        const uint8_t *actual=(const uint8_t *)rgba->pixels+(size_t)y*rgba->pitch+(size_t)x*4;
        if(x>=50&&x<450)expected=s->retained+((size_t)(y*120/300)*160+(size_t)((x-50)*160/400))*4;
        if(memcmp(actual,expected,4)){SDL_DestroySurface(rgba);return 1;}
    }
    SDL_DestroySurface(rgba);if(s->phase==3)s->resized=true;else s->restored=true;return 0;
}
static void window_event(Uint32 type)
{SDL_Event e;SDL_zero(e);e.type=type;SDL_PushEvent(&e);}
static int boundary(void *data,uint64_t fields)
{
    script *s=data;
    if(s->phase)return 0;
    if(fields==1)return push(SDL_SCANCODE_A,true);
    if(fields==2)return push(SDL_SCANCODE_A,false)||push(SDL_SCANCODE_LEFT,true);
    return 0;
}
static void wait_observed(void *data,int milliseconds)
{script *s=data;s->waits++;if(milliseconds<1||milliseconds>10)s->bad=true;}
static void advance(void *data,uint32_t budget,const jw_input *input,const jw_host_view *v)
{
    script *s=data;
    if(!budget||budget>4096||input->pads[0]!=v->input->installed_mask||input->pads[1]||v->input->paused||v->input->minimized)s->bad=true;
    if(s->phase==5){
        if(v->report->fields==s->fields){if(input->pads[0]!=JW_PAD_LEFT)s->bad=true;s->saw_old=true;}
        else {if(input->pads[0]!=0)s->bad=true;s->saw_zero=true;}
    }
}
static void iteration(void *data,const jw_host_view *v)
{
    script *s=data;
    if(s->phase==0&&v->report->pairs&&v->timeline->pending&&!v->input->boundary_open){push(SDL_SCANCODE_P,true);s->phase=2;}
    else if(s->phase==2&&v->input->paused){
        if(v->input->desired_mask!=0)s->bad=true;
        s->calls=v->report->calls;s->ticks=v->report->ticks;s->cursor=v->timeline->cursor;
        s->queued=SDL_GetAudioStreamQueued(v->stream);s->phase=3;
        s->pending=*v->timeline;s->fields=v->report->fields;
        if(!v->timeline->pending||strcmp(SDL_GetWindowTitle(v->window),"Paused · press P · Jaggywar"))s->bad=true;
    }else if(s->phase==3){
        if(!v->input->paused||v->report->calls!=s->calls||v->report->ticks!=s->ticks||memcmp(v->timeline,&s->pending,sizeof(s->pending))||SDL_GetAudioStreamQueued(v->stream)!=s->queued)s->bad=true;
        if(!s->resize_requested){
            SDL_Event e;SDL_zero(e);s->presents_before_resize=v->report->presents;
            if(!SDL_SetWindowSize(v->window,500,300))s->bad=true;
            e.type=SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED;e.window.windowID=SDL_GetWindowID(v->window);e.window.data1=500;e.window.data2=300;
            if(!SDL_PushEvent(&e))s->bad=true;
            s->resize_requested=true;
        }
        if(++s->paused_iterations==3){
            if(!s->resized||v->report->presents<=s->presents_before_resize)s->bad=true;
            window_event(SDL_EVENT_WINDOW_FOCUS_LOST);window_event(SDL_EVENT_WINDOW_MINIMIZED);
            push(SDL_SCANCODE_RIGHT,true);s->phase=4;
        }
    }else if(s->phase==4&&v->input->minimized){
        if(!v->input->paused||!v->input->release_pending||v->input->desired_mask||v->input->installed_mask!=JW_PAD_LEFT||strcmp(SDL_GetWindowTitle(v->window),"Paused · press fresh P · Jaggywar"))s->bad=true;
        s->presents_before_restore=v->report->presents;
        window_event(SDL_EVENT_WINDOW_RESTORED);window_event(SDL_EVENT_WINDOW_FOCUS_GAINED);push(SDL_SCANCODE_P,true);s->phase=10;
    }else if(s->phase==10&&!v->input->minimized){
        if(!v->input->paused||v->report->calls!=s->calls)s->bad=true;
        if(s->restored&&v->report->presents>s->presents_before_restore){push(SDL_SCANCODE_P,false);push(SDL_SCANCODE_P,true);s->phase=5;}
    }else if(s->phase==5&&s->saw_zero&&v->report->fields>s->fields){
        push(SDL_SCANCODE_P,false);push(SDL_SCANCODE_P,true);s->phase=6;
    }else if(s->phase==6&&v->input->paused){
        s->calls=v->report->calls;push(SDL_SCANCODE_R,true);s->phase=7;
    }else if(s->phase==7&&v->report->ticks==0){
        if(!v->input->paused||v->report->calls!=s->calls||v->report->fields||v->input->installed_mask||v->input->desired_mask||v->timeline->cursor||v->timeline->pending||SDL_GetAudioStreamQueued(v->stream))s->bad=true;
        push(SDL_SCANCODE_ESCAPE,true);s->phase=8;
    }
}
static int integration(const char *path)
{
    script s={0};jw_host_hooks hooks={.iteration=iteration,.advance=advance,.wait=wait_observed};jw_host_probe p={.data=&s,.boundary=boundary,.frame=copied_frame,.before_present=redraw_readback,.hooks=&hooks};
    jw_host_options o={path,&p};jw_host_report r;jw_host_error e;
    {int result=jw_host_run(&o,&r,&e);if(result)fprintf(stderr,"%s: %s\n",e.stage,e.detail);CHECK(!result);}
    CHECK(s.phase==8&&!s.bad&&s.paused_iterations==3&&s.saw_old&&s.saw_zero&&s.waits&&s.resized&&s.restored);return 0;
}
static int reducer(void)
{
    jw_host_input i={0};SDL_Event e;
    reduce(&i,SDL_SCANCODE_LEFT,true,false);reduce(&i,SDL_SCANCODE_RIGHT,true,false);
    CHECK(i.desired_mask==(JW_PAD_LEFT|JW_PAD_RIGHT));i.boundary_open=true;jw_host_latch(&i);
    reduce(&i,SDL_SCANCODE_P,true,false);CHECK(i.paused&&i.desired_mask==0);
    CHECK(i.installed_mask==(JW_PAD_LEFT|JW_PAD_RIGHT));
    reduce(&i,SDL_SCANCODE_P,true,false);CHECK(i.paused);
    reduce(&i,SDL_SCANCODE_P,false,false);reduce(&i,SDL_SCANCODE_P,true,true);CHECK(i.paused);
    reduce(&i,SDL_SCANCODE_P,true,false);CHECK(!i.paused);
    i.boundary_open=true;jw_host_latch(&i);CHECK(i.installed_mask==0);
    reduce(&i,SDL_SCANCODE_LEFT,true,false);CHECK(i.desired_mask==0);
    reduce(&i,SDL_SCANCODE_LEFT,false,false);reduce(&i,SDL_SCANCODE_LEFT,true,false);CHECK(i.desired_mask==JW_PAD_LEFT);
    i.boundary_open=true;jw_host_latch(&i);
    SDL_zero(e);e.type=SDL_EVENT_WINDOW_FOCUS_LOST;jw_host_reduce(&i,&e);
    CHECK(i.paused&&i.focus_paused&&i.release_pending&&i.installed_mask==JW_PAD_LEFT&&i.desired_mask==0);
    e.type=SDL_EVENT_WINDOW_FOCUS_GAINED;jw_host_reduce(&i,&e);CHECK(i.paused);
    reduce(&i,SDL_SCANCODE_RIGHT,false,false);reduce(&i,SDL_SCANCODE_P,false,false);reduce(&i,SDL_SCANCODE_P,true,false);
    CHECK(!i.paused);reduce(&i,SDL_SCANCODE_RIGHT,true,false);
    CHECK(i.desired_mask==JW_PAD_RIGHT);jw_host_latch(&i);CHECK(i.installed_mask==JW_PAD_LEFT);
    i.boundary_open=true;jw_host_latch(&i);CHECK(i.installed_mask==0&&!i.release_pending);
    i.boundary_open=true;jw_host_latch(&i);CHECK(i.installed_mask==JW_PAD_RIGHT);
    SDL_zero(e);e.type=SDL_EVENT_WINDOW_MINIMIZED;jw_host_reduce(&i,&e);CHECK(i.paused&&i.minimized);
    reduce(&i,SDL_SCANCODE_P,false,false);reduce(&i,SDL_SCANCODE_P,true,false);CHECK(i.paused);
    e.type=SDL_EVENT_WINDOW_RESTORED;jw_host_reduce(&i,&e);CHECK(i.paused&&!i.minimized);
    reduce(&i,SDL_SCANCODE_R,true,false);CHECK(i.reset&&i.paused);
    SDL_zero(e);e.type=SDL_EVENT_WINDOW_CLOSE_REQUESTED;jw_host_reduce(&i,&e);CHECK(i.quit);
    return 0;
}
int main(int argc,char **argv)
{
    CHECK(argc==2);CHECK(!integration(argv[1]));CHECK(!reducer());
    puts("host input: actual guest pause freeze, safe latching, fresh keys and focus semantics passed");return 0;
}
