#include "jaggywar/jaggywar.h"
#include "guest_capture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
enum {BOOT_FIELD=38492,TIMER_START=38495,PIT_PERIOD=131072,IRQ_FIRST=TIMER_START+PIT_PERIOD+1,
      FIELD_OFFSET=99,AUDIO_OFFSET=109,RETURN_OFFSET=65648};
static int pixels(const jw_video *v,uint32_t color)
{
    unsigned i;CHECK(v->valid && v->width==160 && v->height==120 && v->stride_pixels==160 && v->format==JW_PIXELS_XRGB8888 && !v->interlaced);
    for(i=0;i<19200;++i)CHECK(v->pixels[i]==(i<8 ? color : 0));
    return 0;
}
static uint32_t be32(const uint8_t *p)
{return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}
static int replay(guest_capture *c,const uint8_t *image,size_t size,uint32_t chunk)
{
    static const uint32_t masks[]={JW_PAD_A,0,JW_PAD_A};jw_input input={{0,0}};jw_state s;
    uint8_t state[8];unsigned i,j;
    CHECK(gc_load(c,image,size,600000)==GC_OK && gc_until_field(c,chunk,&input)==GC_OK && c->tick==BOOT_FIELD);
    for(i=0;i<3;++i){
        input.pads[0]=masks[i];
        CHECK(gc_until_field(c,chunk,&input)==GC_OK && c->tick==IRQ_FIRST+(uint64_t)i*PIT_PERIOD+FIELD_OFFSET);
        CHECK(gc_read(c,0x1200,state,sizeof(state))==GC_OK && be32(state)==i+1 && state[7]==(i==1 ? 0xff : 0xfd));
    }
    CHECK(gc_run(c,(uint32_t)(IRQ_FIRST+2*PIT_PERIOD+RETURN_OFFSET+1000-c->tick),chunk,&input)==GC_OK);
    CHECK(c->field_count==4 && c->pair_count==96 && c->event_count==100);
    CHECK(jw_machine_inspect(c->machine,&s)==JW_OK && s.interrupt_entries==3 && s.sp==0x200000 && !s.audio_mode && !s.video_mode && !s.tom.pending && s.tom.priority_restored && s.video_fields==4 && s.audio_pairs==96);
    for(i=0;i<4;++i){
        const gc_field *f=&c->fields[i];CHECK(f->index==i && f->width==160 && f->height==120 && f->stride==160);
        for(j=0;j<19200;++j)CHECK(f->pixels[j]==(j<8 ? (i==1 || i==3 ? 0x00ffffu : 0xffff00u) : 0));
    }
    for(i=0;i<96;++i){
        const gc_pair *p=&c->pairs[i];CHECK(p->samples[0]==(i%2 ? -16384 : 16384) && p->samples[1]==(i%2 ? 16384 : -16384));
        CHECK(p->period==2048 && p->rate_numerator==48000 && p->rate_denominator==32 && p->sample_rate==1500);
    }
    for(i=0;i<c->event_count;++i){
        const gc_event *e=&c->events[i];uint64_t expected;
        if(e->kind==GC_VIDEO)expected=e->payload ? IRQ_FIRST+(e->payload-1)*PIT_PERIOD+FIELD_OFFSET : BOOT_FIELD;
        else{CHECK(e->kind==GC_AUDIO);expected=IRQ_FIRST+(e->payload/32)*PIT_PERIOD+AUDIO_OFFSET+(e->payload%32+1)*2048;}
        CHECK(e->tick==expected && (!i || e->tick>=c->events[i-1].tick));
    }
    return 0;
}
static int partitions(const uint8_t *image,size_t size)
{
    static const uint32_t chunks[]={1,17,257};guest_capture *a=calloc(1,sizeof(*a)),*b=calloc(1,sizeof(*b));
    jw_input input={{0,0}};jw_state before,after;unsigned i;size_t j;uint8_t bytes[1];
    CHECK(a && b && !replay(a,image,size,JW_MAX_WORK_STEPS));
    for(i=0;i<3;++i){
        CHECK(!replay(b,image,size,chunks[i]) && a->tick==b->tick && a->event_count==b->event_count);
        for(j=0;j<a->event_count;++j)CHECK(a->events[j].tick==b->events[j].tick && a->events[j].kind==b->events[j].kind && a->events[j].payload==b->events[j].payload);
        for(j=0;j<a->field_count;++j)CHECK(!memcmp(a->fields[j].pixels,b->fields[j].pixels,sizeof(a->fields[j].pixels)));
        for(j=0;j<a->pair_count;++j)CHECK(a->pairs[j].samples[0]==b->pairs[j].samples[0] && a->pairs[j].samples[1]==b->pairs[j].samples[1] && a->pairs[j].period==b->pairs[j].period);
        gc_close(b);
    }
    CHECK(jw_machine_inspect(a->machine,&before)==JW_OK);
    a->event_count=GC_MAX_EVENTS;CHECK(gc_step(a,1,&input)==GC_EVENT_LIMIT);
    CHECK(jw_machine_inspect(a->machine,&after)==JW_OK && before.total_steps==after.total_steps && before.pc==after.pc);
    a->event_count=100;a->work_limit=a->tick;CHECK(gc_step(a,1,&input)==GC_WORK_LIMIT);
    CHECK(gc_step(a,0,&input)==GC_ARGUMENT && gc_step(a,JW_MAX_WORK_STEPS+1,&input)==GC_ARGUMENT);
    CHECK(gc_read(a,JW_ARENA_BYTES,bytes,257)==GC_API_ERROR);
    gc_close(a);
    CHECK(gc_load(a,image,size,1)==GC_OK && gc_run(a,2,17,&input)==GC_WORK_LIMIT && a->tick==1 && !a->event_count);gc_close(a);
    {static const uint8_t minimal[]={
        'J','G','D','1',0,1,0,32,0,0,0,2,0,0,0x10,0,0,0,0x10,0,0,0x20,0,0,0,0,0,8,0,0,0,0,
        0x70,0x2a,0x4e,0x72,0x27,0,0,0};
     CHECK(gc_load(a,minimal,sizeof(minimal),10)==GC_OK && gc_run(a,10,10,&input)==GC_NO_PROGRESS && a->tick==2 && !a->event_count);
     gc_close(a);}
    CHECK(gc_load(a,image,size,GC_MAX_WORK+1)==GC_ARGUMENT);
    free(a);free(b);return 0;
}
static int check(const char *path,int wrong)
{
    FILE *f=fopen(path,"rb");uint8_t image[JW_MAX_CONTENT_BYTES+1];size_t size;
    jw_config config={JW_API_VERSION,2};jw_machine *m=NULL;jw_advance_result r;jw_input input={{0,0}};jw_state s;
    uint64_t tick=0;uint8_t state[8];size_t copied;unsigned k,j;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==39712);
    /* The only two input-read instructions in the code extent are these named
     * word/absolute sites. Expected locations are from the source listing. */
    {unsigned address,reads=0;
     for(address=0x1300;address+6<=0x1734;address+=2){
        const uint8_t *p=image+32+address-0x1000;unsigned op=((unsigned)p[0]<<8)|p[1];
        if((op&0xf1ff)==0x3039 && (be32(p+2)==0xf14000 || be32(p+2)==0xf14002)){
            CHECK(address==(reads ? 0x139au : 0x1394u));++reads;
        }
     }
     CHECK(reads==2);}
    CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.stop_reason==JW_STOP_OUTPUT && r.video.valid && r.video.width==160 && r.video.height==120);
    tick=r.actual_steps;
    if(tick!=(uint64_t)(wrong ? BOOT_FIELD+1 : BOOT_FIELD)){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: timed bootstrap tick differs\n");jw_machine_destroy(m);return 1;
    }
    CHECK(!pixels(&r.video,0xffff00) && r.video.field_index==0 && !r.audio.valid);
    for(k=0;k<2;++k){
        uint64_t irq=IRQ_FIRST+(uint64_t)k*PIT_PERIOD,field=irq+FIELD_OFFSET,enable=irq+AUDIO_OFFSET;
        input.pads[0]=k ? 0 : JW_PAD_A;
        /* Named sample boundaries come from source instruction counting:
         * IRQ,clear,row,JOYSTICK,JOYBUTS. Sample only these two instructions. */
        CHECK(jw_machine_advance(m,(uint32_t)(irq+2-tick),&input,&r)==JW_OK && !r.video.valid && !r.audio.valid);
        tick+=r.actual_steps;CHECK(tick==irq+2 && jw_machine_inspect(m,&s)==JW_OK && s.pc==0x1394 && s.interrupt_entries==k+1 && s.sp==0x1ffffa && (s.sr&0x700)==0x200);
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && jw_machine_inspect(m,&s)==JW_OK && (s.d[4]&65535)==0xff7f && s.pc==0x139a);++tick;
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && jw_machine_inspect(m,&s)==JW_OK && (s.d[5]&65535)==(k ? 0xffffu : 0xfffdu) && s.pc==0x13a0);++tick;
        CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.stop_reason==JW_STOP_OUTPUT && r.video.valid && !r.audio.valid);
        tick+=r.actual_steps;CHECK(tick==field && r.video.field_index==k+1 && !pixels(&r.video,k ? 0xffff00 : 0x00ffff));
        CHECK(jw_machine_read_ram(m,0x1200,state,sizeof(state),&copied)==JW_OK && copied==sizeof(state) && be32(state)==k+1 && state[4]==0xff && state[5]==0x7f && state[6]==0xff && state[7]==(k ? 0xff : 0xfd));
        for(j=0;j<32;++j){
            CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.stop_reason==JW_STOP_OUTPUT && !r.video.valid && r.audio.valid && r.audio.frames==1);
            tick+=r.actual_steps;CHECK(tick==enable+(uint64_t)(j+1)*2048);
            CHECK(r.audio.samples[0]==(j%2 ? -16384 : 16384) && r.audio.samples[1]==(j%2 ? 16384 : -16384));
            CHECK(r.audio.frame_periods[0]==2048 && r.audio.ticks_per_frame==2048 && r.audio.rate_numerator==48000 && r.audio.rate_denominator==32 && r.audio.sample_rate==1500 && !r.audio.cadence_varies);
        }
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && !r.audio.valid && !r.video.valid);++tick;
        CHECK(jw_machine_inspect(m,&s)==JW_OK && !s.audio_mode && s.audio_pairs==(uint64_t)(k+1)*32 && s.pc==0x172a);
        CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && !r.audio.valid && !r.video.valid);tick+=r.actual_steps;
        CHECK(tick==irq+RETURN_OFFSET && tick<TIMER_START+(uint64_t)(k+2)*PIT_PERIOD);
        CHECK(jw_machine_inspect(m,&s)==JW_OK && s.sp==0x200000 && s.pc==0x1382 && s.tom.period==PIT_PERIOD && !s.tom.pending && s.tom.enabled && s.tom.priority_restored && s.interrupt_entries==k+1 && (s.sr&0x700)==0);
        CHECK(s.retired_instructions==38497+(uint64_t)(k+1)*RETURN_OFFSET+2*k);
    }
    CHECK(jw_machine_advance(m,1000,&input,&r)==JW_OK && r.actual_steps==1000 && !r.audio.valid && !r.video.valid);
    jw_machine_destroy(m);CHECK(!partitions(image,size));return 0;
}
int main(int argc,char **argv)
{
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong"));
}
