#ifndef JW_GUEST_CAPTURE_H
#define JW_GUEST_CAPTURE_H
#include "jaggywar/jaggywar.h"
#include <string.h>

/* Public profile-2 transport only. No guest addresses, rules, expected pixels,
 * input interpretation, rendering, source fixture identity or private state. */
enum {GC_MAX_EVENTS=4096,GC_MAX_FIELDS=64,GC_MAX_PAIRS=4096,GC_MAX_PIXELS=19200};
#define GC_MAX_WORK UINT64_C(64000000)
typedef enum gc_status {GC_OK=0,GC_ARGUMENT,GC_API_ERROR,GC_WORK_LIMIT,
    GC_EVENT_LIMIT,GC_SHAPE_ERROR,GC_NO_PROGRESS} gc_status;
typedef enum gc_kind {GC_VIDEO=1,GC_AUDIO=2} gc_kind;
typedef struct gc_event {uint64_t tick;gc_kind kind;size_t payload;} gc_event;
typedef struct gc_field {
    uint64_t index;uint32_t width,height;size_t stride;
    uint32_t valid,interlaced; jw_pixel_format format;
    uint32_t pixels[GC_MAX_PIXELS];
} gc_field;
typedef struct gc_pair {
    int16_t samples[2];uint32_t period,rate_numerator,rate_denominator,sample_rate;
    size_t frames;uint32_t channels,valid,ticks_per_frame,cadence_varies;jw_audio_format format;
} gc_pair;
typedef struct guest_capture {
    jw_machine *machine;uint64_t tick,work_limit;
    size_t event_count,field_count,pair_count;
    jw_stop_reason last_stop;uint32_t last_steps;jw_status last_status;
    gc_event events[GC_MAX_EVENTS];gc_field fields[GC_MAX_FIELDS];gc_pair pairs[GC_MAX_PAIRS];
} guest_capture;
static inline gc_status gc_load(guest_capture *c,const uint8_t *bytes,size_t size,uint64_t work_limit)
{
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
    if(!c || !bytes || !work_limit || work_limit>GC_MAX_WORK)return GC_ARGUMENT;
    memset(c,0,sizeof(*c));c->work_limit=work_limit;
    c->last_status=jw_machine_create(&config,&c->machine);
    if(c->last_status!=JW_OK)return GC_API_ERROR;
    c->last_status=jw_machine_load(c->machine,bytes,size);
    if(c->last_status!=JW_OK){jw_machine_destroy(c->machine);c->machine=NULL;return GC_API_ERROR;}
    return GC_OK;
}
static inline void gc_close(guest_capture *c)
{if(c){jw_machine_destroy(c->machine);c->machine=NULL;}}
static inline gc_status gc_reset(guest_capture *c)
{
    jw_machine *machine;uint64_t limit;
    if(!c||!c->machine)return GC_ARGUMENT;
    machine=c->machine;limit=c->work_limit;
    if(jw_machine_reset(machine)!=JW_OK)return GC_API_ERROR;
    memset(c,0,sizeof(*c));c->machine=machine;c->work_limit=limit;return GC_OK;
}
static inline gc_status gc_step(guest_capture *c,uint32_t requested,const jw_input *input)
{
    jw_advance_result r;uint64_t remaining;size_t i,y;
    if(!c || !c->machine || !input || !requested || requested>JW_MAX_WORK_STEPS)return GC_ARGUMENT;
    if(c->tick>=c->work_limit)return GC_WORK_LIMIT;
    /* Reserve both possible same-tick events before committing any work. */
    if(c->event_count>GC_MAX_EVENTS-2 || c->field_count>=GC_MAX_FIELDS || c->pair_count>=GC_MAX_PAIRS)return GC_EVENT_LIMIT;
    remaining=c->work_limit-c->tick;if(requested>remaining)requested=(uint32_t)remaining;
    c->last_status=jw_machine_advance(c->machine,requested,input,&r);
    c->last_stop=r.stop_reason;c->last_steps=r.actual_steps;c->tick+=r.actual_steps;
    if(r.video.valid){
        const jw_video *v=&r.video;gc_field *f=&c->fields[c->field_count];
        if(!v->pixels || !v->width || v->width>160 || !v->height || v->height>120 ||
           v->stride_pixels<v->width || v->stride_pixels>160 ||
           (v->height-1)>(GC_MAX_PIXELS-v->width)/v->stride_pixels || v->interlaced || v->format!=JW_PIXELS_XRGB8888)return GC_SHAPE_ERROR;
        f->index=v->field_index;f->width=v->width;f->height=v->height;f->stride=v->stride_pixels;
        f->valid=v->valid;f->interlaced=v->interlaced;f->format=v->format;
        for(y=0;y<v->height;++y)memcpy(f->pixels+y*v->width,v->pixels+y*v->stride_pixels,v->width*sizeof(uint32_t));
        c->events[c->event_count++]=(gc_event){c->tick,GC_VIDEO,c->field_count++};
    }
    if(r.audio.valid){
        gc_pair *p=&c->pairs[c->pair_count];
        if(!r.audio.samples || !r.audio.frame_periods || r.audio.frames!=1 || r.audio.channels!=2 || r.audio.format!=JW_AUDIO_S16_INTERLEAVED || r.audio.cadence_varies)return GC_SHAPE_ERROR;
        for(i=0;i<2;++i)p->samples[i]=r.audio.samples[i];
        p->period=r.audio.frame_periods[0];p->rate_numerator=r.audio.rate_numerator;p->rate_denominator=r.audio.rate_denominator;p->sample_rate=r.audio.sample_rate;
        p->frames=r.audio.frames;p->channels=r.audio.channels;p->valid=r.audio.valid;p->format=r.audio.format;
        p->ticks_per_frame=r.audio.ticks_per_frame;p->cadence_varies=r.audio.cadence_varies;
        c->events[c->event_count++]=(gc_event){c->tick,GC_AUDIO,c->pair_count++};
    }
    /* Earlier committed output is copied even when a later same-tick fault
     * is authoritative. The error is never treated as a successful capture. */
    if(c->last_status!=JW_OK)return GC_API_ERROR;
    return r.actual_steps ? GC_OK : GC_NO_PROGRESS;
}
static inline gc_status gc_until_field(guest_capture *c,uint32_t chunk,const jw_input *input)
{
    size_t fields=c ? c->field_count : 0;gc_status status;
    do{status=gc_step(c,chunk,input);if(status!=GC_OK)return status;}while(c->field_count==fields);
    return GC_OK;
}
static inline gc_status gc_run(guest_capture *c,uint32_t work,uint32_t chunk,const jw_input *input)
{
    uint32_t left=work;gc_status status;
    if(!c || !c->machine || !input || !chunk || chunk>JW_MAX_WORK_STEPS)return GC_ARGUMENT;
    while(left){status=gc_step(c,left<chunk ? left : chunk,input);if(status!=GC_OK)return status;left-=c->last_steps;}
    return GC_OK;
}
static inline gc_status gc_read(const guest_capture *c,uint32_t address,uint8_t *bytes,size_t count)
{
    size_t copied=0;
    return c && c->machine && jw_machine_read_ram(c->machine,address,bytes,count,&copied)==JW_OK && copied==count ? GC_OK : GC_API_ERROR;
}
static inline int gc_same_state(const jw_state *a,const jw_state *b)
{
#define GC_STATE(member) if(a->member!=b->member)return 0
    unsigned i;GC_STATE(content);GC_STATE(load_address);GC_STATE(payload_bytes);GC_STATE(entry_address);GC_STATE(initial_stack);
    GC_STATE(pc);GC_STATE(sp);GC_STATE(total_steps);GC_STATE(sr);GC_STATE(stopped);
    for(i=0;i<8;i++)GC_STATE(d[i]);
    for(i=0;i<7;i++)GC_STATE(a[i]);
    for(i=0;i<2;i++)GC_STATE(pads[i]);
    GC_STATE(retired_instructions);GC_STATE(interrupt_entries);GC_STATE(idle_ticks);GC_STATE(virtual_ticks);
    GC_STATE(tom.pit0);GC_STATE(tom.pit1);GC_STATE(tom.pending);GC_STATE(tom.enabled);GC_STATE(tom.priority_restored);
    GC_STATE(tom.object_pending);GC_STATE(tom.object_enabled);GC_STATE(tom.period);GC_STATE(tom.countdown);
    GC_STATE(video_olp);GC_STATE(video_mode);GC_STATE(video_phase);GC_STATE(video_fields);
    GC_STATE(audio_mode);GC_STATE(audio_divider);GC_STATE(audio_phase);GC_STATE(audio_pairs);
    GC_STATE(fault);GC_STATE(fault_pc);GC_STATE(fault_address);GC_STATE(fault_opcode);GC_STATE(fault_opcode_valid);
    GC_STATE(fault_processor);
#undef GC_STATE
    return 1;
}
#endif
