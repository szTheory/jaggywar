#include "guest_capture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"replay:%d: %s\n",__LINE__,#x);return 1;}}while(0)
int jw_game_oracle_run(guest_capture *,const uint8_t *,size_t,uint32_t,int,const uint32_t *,size_t,int(*)(guest_capture *,void *),void *);
int jw_chart_oracle_run(guest_capture *,const char *,uint32_t,int,int(*)(guest_capture *,void *),void *);
enum{MAX_POINTS=48};
typedef struct point{jw_state state;uint8_t *ram;size_t events,fields,pairs;} point;
typedef struct recording{guest_capture *capture;point points[MAX_POINTS];size_t count,pos;const struct recording *reference;} recording;
static int mismatch(const char *kind){fprintf(stderr,"JW_REPLAY_MISMATCH: %s\n",kind);return 1;}
static int stream(const guest_capture *a,const guest_capture *b,size_t events,size_t fields,size_t pairs)
{
 size_t i,j;
 if(a->event_count!=events||a->field_count!=fields||a->pair_count!=pairs)return mismatch("count");
 for(i=0;i<events;i++){
  if(a->events[i].tick!=b->events[i].tick)return mismatch("tick");
  if(a->events[i].kind!=b->events[i].kind||a->events[i].payload!=b->events[i].payload)return mismatch("order");
  if(i&&a->events[i].tick<a->events[i-1].tick)return mismatch("order");
  if(i&&a->events[i].tick==a->events[i-1].tick&&a->events[i-1].kind>a->events[i].kind)return mismatch("order");
 }
 for(i=0;i<fields;i++){
  const gc_field *x=&a->fields[i],*y=&b->fields[i];
  if(x->index!=y->index||x->width!=y->width||x->height!=y->height||x->stride!=y->stride||
     x->valid!=y->valid||x->interlaced!=y->interlaced||x->format!=y->format)return mismatch("video-descriptor");
  for(j=0;j<GC_MAX_PIXELS;j++)if(x->pixels[j]!=y->pixels[j])return mismatch("pixel");
 }
 for(i=0;i<pairs;i++){
  const gc_pair *x=&a->pairs[i],*y=&b->pairs[i];
  if(x->frames!=y->frames||x->channels!=y->channels||x->valid!=y->valid||x->format!=y->format||
     x->period!=y->period||x->rate_numerator!=y->rate_numerator||x->rate_denominator!=y->rate_denominator||
     x->sample_rate!=y->sample_rate||x->ticks_per_frame!=y->ticks_per_frame||x->cadence_varies!=y->cadence_varies)return mismatch("audio-descriptor");
  if(x->samples[0]!=y->samples[0]||x->samples[1]!=y->samples[1])return mismatch("sample");
 }
 return 0;
}
static int ram_copy(jw_machine *machine,uint8_t *bytes,int compare)
{
 uint32_t address;uint8_t block[256];size_t count;
 for(address=0;address<JW_ARENA_BYTES;address+=256){
  if(jw_machine_read_ram(machine,address,block,sizeof(block),&count)!=JW_OK||count!=sizeof(block))return mismatch("RAM-read");
  if(compare){if(memcmp(bytes+address,block,sizeof(block)))return mismatch("RAM");}
  else memcpy(bytes+address,block,sizeof(block));
 }
 return 0;
}
static int checkpoint(guest_capture *c,void *opaque)
{
 recording *r=opaque;jw_state state;point *p;CHECK(jw_machine_inspect(c->machine,&state)==JW_OK);
 if(r->reference){
  CHECK(r->pos<r->reference->count);p=(point *)&r->reference->points[r->pos++];
  if(!gc_same_state(&state,&p->state))return mismatch("state");
  CHECK(!ram_copy(c->machine,p->ram,1));
  return stream(c,r->reference->capture,p->events,p->fields,p->pairs);
 }
 CHECK(r->count<MAX_POINTS);p=&r->points[r->count++];p->state=state;p->ram=malloc(JW_ARENA_BYTES);CHECK(p->ram);
 CHECK(!ram_copy(c->machine,p->ram,0));p->events=c->event_count;p->fields=c->field_count;p->pairs=c->pair_count;return 0;
}
static void dispose(recording *r)
{size_t i;for(i=0;i<r->count;i++)free(r->points[i].ram);if(r->capture){gc_close(r->capture);free(r->capture);}memset(r,0,sizeof(*r));}
static int image_read(const char *path,uint8_t *bytes,size_t *size)
{FILE *f=fopen(path,"rb");CHECK(f);*size=fread(bytes,1,JW_MAX_CONTENT_BYTES,f);CHECK(!ferror(f)&&!fclose(f)&&*size==39712);return 0;}
static int play(recording *r,const char *path,int chart,uint32_t chunk,int reset,unsigned scenario)
{
 uint8_t image[JW_MAX_CONTENT_BYTES];size_t size,i,count=scenario==1?41:scenario>=2?3:42;uint32_t masks[42];
 if(chart)return jw_chart_oracle_run(r->capture,path,chunk,reset,checkpoint,r);
 CHECK(!image_read(path,image,&size));
 for(i=0;i<count;i++)masks[i]=scenario==1?0:scenario==2?(i?JW_PAD_RIGHT:JW_PAD_A):scenario==3?(i?JW_PAD_LEFT:JW_PAD_A):
  i==0||i==41?JW_PAD_A:i>=9&&i<=14?JW_PAD_LEFT:0;
 CHECK(!jw_game_oracle_run(r->capture,image,size,chunk,reset,masks,count,checkpoint,r));
 {uint8_t b[40];CHECK(gc_read(r->capture,0x1200,b,sizeof(b))==GC_OK);
  if(scenario==1)CHECK(b[7]==0&&r->capture->pair_count==0);
  if(scenario>=2)CHECK(b[11]==(scenario==2?88:56)&&b[15]==80&&b[19]==40&&b[23]==0&&b[27]==0);}
 return 0;
}
static int reference(recording *r,const char *path,int chart,unsigned scenario)
{r->capture=calloc(1,sizeof(*r->capture));CHECK(r->capture);return play(r,path,chart,JW_MAX_WORK_STEPS,0,scenario);}
static int partitions(const recording *ref,const char *path,int chart)
{
 static const uint32_t chunks[]={1,17,257,JW_MAX_WORK_STEPS};size_t i;recording actual={0};
 actual.capture=calloc(1,sizeof(*actual.capture));CHECK(actual.capture);actual.reference=ref;
 for(i=0;i<4;i++){
  actual.pos=0;CHECK(!play(&actual,path,chart,chunks[i],0,0)&&actual.pos==ref->count);
  actual.pos=0;CHECK(!play(&actual,path,chart,chunks[i],1,0)&&actual.pos==ref->count);
  gc_close(actual.capture);
 }
 dispose(&actual);return 0;
}
static int interleave(const recording *a,const recording *b,const char *path_a,const char *path_b)
{
 recording x={0},y={0};uint8_t bytes[JW_MAX_CONTENT_BYTES];size_t size;
 x.capture=calloc(1,sizeof(*x.capture));y.capture=calloc(1,sizeof(*y.capture));CHECK(x.capture&&y.capture);
 x.reference=a;y.reference=b;
 CHECK(!image_read(path_a,bytes,&size)&&gc_load(x.capture,bytes,size,GC_MAX_WORK)==GC_OK);
 CHECK(!image_read(path_b,bytes,&size)&&gc_load(y.capture,bytes,size,GC_MAX_WORK)==GC_OK);
 while(x.pos<a->count||y.pos<b->count){
  recording *r[2]={&x,&y};unsigned i;
  for(i=0;i<2;i++)if(r[i]->pos<r[i]->reference->count){
   point *p=(point *)&r[i]->reference->points[r[i]->pos];jw_input input={{p->state.pads[0],p->state.pads[1]}};
   uint64_t left=p->state.total_steps-r[i]->capture->tick;
   CHECK(left&&gc_step(r[i]->capture,(uint32_t)(left<257?left:257),&input)==GC_OK);
   if(r[i]->capture->tick==p->state.total_steps)CHECK(!checkpoint(r[i]->capture,r[i]));
  }
 }
 dispose(&x);dispose(&y);return 0;
}
static int no_change(jw_machine *m,const jw_state *before,uint8_t *ram)
{jw_state after;CHECK(jw_machine_inspect(m,&after)==JW_OK&&gc_same_state(before,&after));return ram_copy(m,ram,1);}
static int borrowed(const uint8_t *chart,size_t chart_size,const uint8_t *game,size_t game_size,int audio)
{
 jw_config config={JW_API_VERSION,2};jw_machine *a=NULL,*b=NULL;jw_advance_result out,borrow;jw_state before,after;
 jw_input zero={{0,0}},different={{JW_PAD_A,0}},invalid={{UINT32_C(0x80000000),0}};
 uint8_t *ram=malloc(JW_ARENA_BYTES);uint32_t pixels[GC_MAX_PIXELS];int16_t samples[2];uint32_t period=0;
 CHECK(ram&&jw_machine_create(&config,&a)==JW_OK&&jw_machine_create(&config,&b)==JW_OK);
 CHECK(jw_machine_load(a,chart,chart_size)==JW_OK&&jw_machine_load(b,game,game_size)==JW_OK);
 CHECK(jw_machine_advance(a,JW_MAX_WORK_STEPS,&zero,&borrow)==JW_OK&&borrow.video.valid);
 if(audio){do{CHECK(jw_machine_advance(a,JW_MAX_WORK_STEPS,&different,&borrow)==JW_OK);}while(!borrow.audio.valid);
  CHECK(borrow.audio.frames==1);memcpy(samples,borrow.audio.samples,sizeof(samples));period=borrow.audio.frame_periods[0];}
 else memcpy(pixels,borrow.video.pixels,sizeof(pixels));
 CHECK(jw_machine_inspect(a,&before)==JW_OK&&!ram_copy(a,ram,0));
 CHECK(jw_machine_advance(a,0,&different,&out)==JW_OK&&out.stop_reason==JW_STOP_NO_WORK&&!out.actual_steps&&!out.video.valid&&!out.audio.valid&&!no_change(a,&before,ram));
 CHECK(jw_machine_advance(a,JW_MAX_WORK_STEPS+1,&different,&out)==JW_LIMIT_EXCEEDED&&!out.actual_steps&&!no_change(a,&before,ram));
 CHECK(jw_machine_advance(a,1,&invalid,&out)==JW_INVALID_ARGUMENT&&!out.actual_steps&&!no_change(a,&before,ram));
 CHECK(jw_machine_advance(b,JW_MAX_WORK_STEPS,&different,&out)==JW_OK&&jw_machine_reset(b)==JW_OK&&jw_machine_load(b,chart,chart_size)==JW_OK&&jw_machine_advance(b,JW_MAX_WORK_STEPS,&zero,&out)==JW_OK);
 CHECK(!no_change(a,&before,ram));
 if(audio)CHECK(!memcmp(samples,borrow.audio.samples,sizeof(samples))&&period==borrow.audio.frame_periods[0]);
 else CHECK(!memcmp(pixels,borrow.video.pixels,sizeof(pixels)));
 if(!audio){
  uint8_t altered[JW_MAX_CONTENT_BYTES];size_t offset;
  CHECK(jw_machine_reset(a)==JW_OK&&jw_machine_load(a,chart,chart_size)==JW_OK&&jw_machine_advance(a,JW_MAX_WORK_STEPS,&zero,&borrow)==JW_OK);
  CHECK(jw_machine_inspect(a,&before)==JW_OK);offset=32+before.pc-0x1000;memcpy(altered,chart,chart_size);CHECK(offset+1<chart_size);altered[offset]=altered[offset+1]=0xff;
  CHECK(jw_machine_load(a,altered,chart_size)==JW_OK&&jw_machine_advance(a,JW_MAX_WORK_STEPS,&zero,&borrow)==JW_OK);
  memcpy(pixels,borrow.video.pixels,sizeof(pixels));CHECK(jw_machine_inspect(a,&before)==JW_OK&&!ram_copy(a,ram,0));
  CHECK(jw_machine_advance(a,1,&different,&out)==JW_GUEST_FAULT&&!out.actual_steps&&jw_machine_inspect(a,&after)==JW_OK);
  CHECK(after.fault==JW_FAULT_UNSUPPORTED_OPCODE);after.fault=before.fault;after.fault_pc=before.fault_pc;after.fault_address=before.fault_address;after.fault_opcode=before.fault_opcode;after.fault_opcode_valid=before.fault_opcode_valid;
  CHECK(gc_same_state(&before,&after)&&!ram_copy(a,ram,1)&&!memcmp(pixels,borrow.video.pixels,sizeof(pixels)));
 }
 free(ram);jw_machine_destroy(a);jw_machine_destroy(b);return 0;
}
static int guards(const uint8_t *image,size_t size)
{
 static const uint8_t stopped[]={'J','G','D','1',0,1,0,32,0,0,0,2,0,0,0x10,0,0,0,0x10,0,0,0x20,0,0,0,0,0,8,0,0,0,0,0x70,0x2a,0x4e,0x72,0x27,0,0,0};
 guest_capture *c=calloc(1,sizeof(*c));jw_input input={{0,0}};jw_state before,after;CHECK(c&&gc_load(c,image,size,GC_MAX_WORK)==GC_OK);
 CHECK(gc_step(c,39858,&input)==GC_OK&&c->tick==39858&&c->field_count==1);
 CHECK(jw_machine_inspect(c->machine,&before)==JW_OK);c->event_count=GC_MAX_EVENTS;
 CHECK(gc_step(c,1,&input)==GC_EVENT_LIMIT);c->event_count=1;c->work_limit=c->tick;
 CHECK(gc_step(c,1,&input)==GC_WORK_LIMIT&&gc_step(c,0,&input)==GC_ARGUMENT);
 CHECK(jw_machine_inspect(c->machine,&after)==JW_OK&&gc_same_state(&before,&after));gc_close(c);
 CHECK(gc_load(c,stopped,sizeof(stopped),10)==GC_OK&&gc_run(c,10,10,&input)==GC_NO_PROGRESS&&c->tick==2);
 gc_close(c);free(c);return 0;
}
/* Every mutation starts from a completed real guest and reaches the same
 * state/RAM or full-stream comparison used by normal replay. */
static size_t emit16(uint8_t *p,size_t n,unsigned v){p[n++]=(uint8_t)(v>>8);p[n++]=(uint8_t)v;return n;}
static size_t emit32(uint8_t *p,size_t n,uint32_t v){n=emit16(p,n,v>>16);return emit16(p,n,v);}
static size_t immediate(uint8_t *p,size_t n,uint32_t value,uint32_t address)
{n=emit16(p,n,0x23fc);n=emit32(p,n,value);return emit32(p,n,address);}
static int coincidence(const char *path,int reorder)
{
 uint8_t bytes[JW_MAX_CONTENT_BYTES];size_t size,n=32,i;guest_capture *c=calloc(1,sizeof(*c)),*copy=malloc(sizeof(*copy));jw_input input={{0,0}};int result;
 CHECK(c&&copy&&!image_read(path,bytes,&size));
 /* An original tiny generic MMIO probe uses the chart's admitted object/zero
  * bitmap transport only. Audio N0 starts65 ticks before video; pair2 and
  * field1 therefore occur together. No game state/assets/oracle is used. */
 n=immediate(bytes,n,0x16000000,0xf00020);
 n=immediate(bytes,n,4096,0xf1a148);n=immediate(bytes,n,0xf000,0xf1a14c);
 n=immediate(bytes,n,0,0xf1a150);n=immediate(bytes,n,5,0xf1a154);
 for(i=0;i<64;i++)n=emit16(bytes,n,0x4e71);
 n=emit16(bytes,n,0x33fc);n=emit16(bytes,n,7);n=emit32(bytes,n,0xf00028);
 for(i=0;i<63;i++)n=emit16(bytes,n,0x4e71);
 n=emit16(bytes,n,0x4e72);n=emit16(bytes,n,0x2700);CHECK(n<32+0x600);
 CHECK(gc_load(c,bytes,size,1000)==GC_OK&&gc_until_field(c,JW_MAX_WORK_STEPS,&input)==GC_OK);
 CHECK(c->event_count==3&&c->field_count==1&&c->pair_count==2&&c->events[0].tick==69&&c->events[1].tick==133&&c->events[2].tick==133&&c->events[1].kind==GC_VIDEO&&c->events[2].kind==GC_AUDIO);
 for(i=0;i<GC_MAX_PIXELS;i++)CHECK(c->fields[0].pixels[i]==0);
 CHECK(c->pairs[0].samples[0]==4096&&c->pairs[0].samples[1]==-4096);
 *copy=*c;if(reorder){gc_event event=copy->events[1];copy->events[1]=copy->events[2];copy->events[2]=event;}
 result=stream(copy,c,c->event_count,c->field_count,c->pair_count);gc_close(c);free(c);free(copy);return result;
}
static int control(const char *game_path,const char *chart_path,const char *name)
{
 recording ref={0};guest_capture *copy;int result=0;
 if(!strcmp(name,"coincident-order"))return coincidence(chart_path,1);
 if(!strcmp(name,"coincident-positive"))return coincidence(chart_path,0);
 if(!strcmp(name,"no-input")||!strcmp(name,"right")||!strcmp(name,"left")){
  unsigned scenario=!strcmp(name,"no-input")?1:!strcmp(name,"right")?2:3;
  CHECK(!reference(&ref,game_path,0,scenario));dispose(&ref);return 0;
 }
 CHECK(!reference(&ref,game_path,0,0));copy=malloc(sizeof(*copy));CHECK(copy);*copy=*ref.capture;
 if(!strcmp(name,"wrong-state")){
  point *p=&ref.points[ref.count-1];p->ram[0x1217]^=1;
  result=ram_copy(ref.capture->machine,p->ram,1);goto done;
 }
 if(!strcmp(name,"wrong-pixel"))copy->fields[1].pixels[24*160+80]^=1;
 else if(!strcmp(name,"wrong-sample"))copy->pairs[0].samples[0]=(int16_t)-copy->pairs[0].samples[0];
 else if(!strcmp(name,"wrong-tick"))copy->events[1].tick++;
 else if(!strcmp(name,"missing-field"))copy->field_count--;
 else if(!strcmp(name,"missing-pair"))copy->pair_count--;
 else if(!strcmp(name,"duplicate-event"))copy->events[copy->event_count++]=copy->events[0];
 else if(!strcmp(name,"duplicate-field"))copy->field_count++;
 else if(!strcmp(name,"bad-width"))copy->fields[0].width=0;
 else if(!strcmp(name,"bad-stride"))copy->fields[0].stride=159;
 else if(!strcmp(name,"bad-video-format"))copy->fields[0].format=JW_PIXELS_NONE;
 else if(!strcmp(name,"bad-video-valid"))copy->fields[0].valid=0;
 else if(!strcmp(name,"bad-audio-count"))copy->pairs[0].frames=0;
 else if(!strcmp(name,"bad-audio-channels"))copy->pairs[0].channels=1;
 else if(!strcmp(name,"bad-audio-format"))copy->pairs[0].format=JW_AUDIO_NONE;
 else if(!strcmp(name,"bad-audio-period"))copy->pairs[0].period=0;
 else if(strcmp(name,"positive")){fprintf(stderr,"unknown control %s\n",name);result=2;goto done;}
 result=stream(copy,ref.capture,ref.capture->event_count,ref.capture->field_count,ref.capture->pair_count);
done:free(copy);dispose(&ref);return result;
}
int main(int argc,char **argv)
{
 recording game={0},chart={0},right={0},left={0};uint8_t a[JW_MAX_CONTENT_BYTES],b[JW_MAX_CONTENT_BYTES];size_t na,nb;
 if(argc==5&&!strcmp(argv[3],"--control"))return control(argv[1],argv[2],argv[4]);
 CHECK(argc==3);CHECK(!reference(&game,argv[1],0,0)&&!reference(&chart,argv[2],1,0));
 CHECK(!partitions(&game,argv[1],0)&&!partitions(&chart,argv[2],1)&&!interleave(&game,&chart,argv[1],argv[2]));
 CHECK(!reference(&right,argv[1],0,2)&&!reference(&left,argv[1],0,3)&&!interleave(&right,&left,argv[1],argv[1]));
 CHECK(!image_read(argv[1],a,&na)&&!image_read(argv[2],b,&nb)&&!borrowed(b,nb,a,na,0)&&!borrowed(b,nb,a,na,1)&&!guards(a,na));
 dispose(&game);dispose(&chart);dispose(&right);dispose(&left);return 0;
}
