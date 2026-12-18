#include "machine_internal.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
void *jw_test_allocate(size_t n) {return calloc(1,n);}
static void put16(uint8_t *p,uint32_t n) {p[0]=(uint8_t)(n>>8);p[1]=(uint8_t)n;}
static void put32(uint8_t *p,uint32_t n) {put16(p,n>>16);put16(p+2,n);}
static jw_status setup(jw_machine *m,uint32_t left,uint32_t right,uint32_t divider)
{
    uint8_t image[76]={0};size_t i;
    const uint32_t values[]={left,right,divider,5},addresses[]={0xf1a148,0xf1a14c,0xf1a150,0xf1a154};
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,m->profile_id);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);put32(image+24,44);
    for(i=0;i<4;++i){put16(image+32+10*i,0x23fc);put32(image+34+10*i,values[i]);put32(image+38+10*i,addresses[i]);}
    put16(image+72,0x4e72);put16(image+74,0x2700);
    return jw_machine_load(m,image,sizeof(image));
}
static int transport(jw_machine *m)
{
    jw_input input={{0,0}};jw_advance_result r;jw_state s;jw_profile profile;
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK);
    CHECK(jw_machine_advance(m,4,&input,&r)==JW_OK && !r.audio.valid && !r.audio.samples && !r.audio.frame_periods);
    CHECK(jw_machine_advance(m,63,&input,&r)==JW_OK && !r.audio.valid && !r.audio.frames);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.audio.valid && r.audio.frames==1 && r.idle_ticks==1);
    CHECK(r.audio.channels==2 && r.audio.format==JW_AUDIO_S16_INTERLEAVED && r.audio.sample_rate==48000);
    CHECK(r.audio.rate_numerator==48000 && r.audio.rate_denominator==1 && r.audio.ticks_per_frame==64 && !r.audio.cadence_varies && r.audio.frame_periods[0]==64);
    CHECK(r.audio.samples[0]==16384 && r.audio.samples[1]==-16384);
    CHECK(jw_machine_inspect(m,&s)==JW_OK && s.audio_pairs==1 && !s.audio_phase && s.audio_mode==5 && s.total_steps==68);
    CHECK(jw_profile_query(1,&profile)==JW_OK && profile.audio_available);
    CHECK(setup(m,0x2000,0xa000,1)==JW_OK && !m->state.audio_pairs && !m->state.audio_mode && !m->devices.samples[0] && !m->devices.periods[0] && !m->devices.tx[0]);
    return 0;
}
static int empty_audio(const jw_audio *a)
{
    return !a->samples && !a->frames && !a->sample_rate && !a->channels && !a->valid &&
        a->format==JW_AUDIO_NONE && !a->rate_numerator && !a->rate_denominator &&
        !a->ticks_per_frame && !a->cadence_varies && !a->frame_periods;
}
static jw_status guest_write(jw_machine *m,uint32_t address,uint32_t value,uint32_t width,jw_advance_result *r)
{
    jw_input input={{0,0}};
    put16(m->ram+0x1600,width==2 ? 0x33fc : 0x23fc);
    if(width==2){put16(m->ram+0x1602,value);put32(m->ram+0x1604,address);}
    else {put32(m->ram+0x1602,value);put32(m->ram+0x1606,address);}
    m->state.pc=0x1600;m->state.stopped=0;
    return jw_machine_advance(m,1,&input,r);
}
static int initial_boundaries(jw_machine *m)
{
    jw_config config={JW_API_VERSION,1};jw_machine *other=NULL,*before=malloc(sizeof(*before));
    jw_input input={{0,0}},different={{JW_PAD_B,JW_PAD_A}},bad={{UINT32_MAX,0}};
    jw_advance_result r;const int16_t *borrowed;int16_t saved[2];size_t i;
    CHECK(before && jw_machine_create(&config,&other)==JW_OK);
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,68,&input,&r)==JW_OK && r.audio.frames==1);
    borrowed=r.audio.samples;memcpy(saved,borrowed,sizeof(saved));memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,0,&different,&r)==JW_OK && empty_audio(&r.audio) && same_machine(m,before));
    CHECK(jw_machine_advance(m,1,&bad,&r)==JW_INVALID_ARGUMENT && empty_audio(&r.audio) && same_machine(m,before));
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS+1,&different,&r)==JW_LIMIT_EXCEEDED && empty_audio(&r.audio) && same_machine(m,before));
    CHECK(setup(other,0x2000,0xa000,1)==JW_OK && jw_machine_advance(other,132,&different,&r)==JW_OK && r.audio.samples[0]==8192 && r.audio.samples[1]==-24576 && same_machine(m,before));
    CHECK(guest_write(other,0xf00402,0x07c0,2,&r)==JW_OK && other->devices.palette[1]==0x07c0 && same_machine(m,before));
    CHECK(jw_machine_reset(other)==JW_OK && same_machine(m,before) && !memcmp(borrowed,saved,sizeof(saved)));
    jw_machine_destroy(other);other=NULL;
    m->state.stopped=0;m->state.pc=0x102c;memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,1,&different,&r)==JW_GUEST_FAULT && !r.actual_steps && empty_audio(&r.audio));
    before->state.fault=m->state.fault;before->state.fault_pc=m->state.fault_pc;before->state.fault_address=m->state.fault_address;
    before->state.fault_opcode=m->state.fault_opcode;before->state.fault_opcode_valid=m->state.fault_opcode_valid;
    CHECK(same_machine(m,before));
    CHECK(jw_machine_reset(m)==JW_OK && !m->state.audio_mode && !m->state.audio_pairs && !m->state.audio_phase);
    for(i=0;i<2*JW_MAX_AUDIO_FRAMES;++i)CHECK(!m->devices.samples[i]);
    for(i=0;i<JW_MAX_AUDIO_FRAMES;++i)CHECK(!m->devices.periods[i]);
    CHECK(!m->devices.tx[0] && !m->devices.tx[1] && !m->devices.shifter[0] && !m->devices.shifter[1] && !m->devices.unconsumed[0] && !m->devices.unconsumed[1] && !m->devices.audio_restart);
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,4,&input,&r)==JW_OK);
    CHECK(guest_write(m,0xf1a148,0x2000,4,&r)==JW_OK && r.actual_steps==1 && m->devices.tx[0]==0x2000 && m->devices.unconsumed[0]==1 && m->state.audio_phase==1);
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,36,&input,&r)==JW_OK && m->state.audio_phase==32 && !m->devices.unconsumed[1] && m->devices.shifter[1]==0xc000);
    CHECK(guest_write(m,0xf1a14c,0xe000,4,&r)==JW_OK && m->state.audio_phase==33);
    m->state.stopped=1;
    CHECK(jw_machine_advance(m,31,&input,&r)==JW_OK && r.audio.frames==1 && r.audio.samples[0]==16384 && r.audio.samples[1]==-16384);
    CHECK(guest_write(m,0xf1a148,0x2000,4,&r)==JW_OK);m->state.stopped=1;
    CHECK(jw_machine_advance(m,63,&input,&r)==JW_OK && r.audio.frames==1 && r.audio.samples[0]==8192 && r.audio.samples[1]==-8192);
    {static const struct {uint32_t address,value,width;} invalid[]={
       {0xf1a148,0x10000,4},{0xf1a14c,0,2},{0xf1a150,256,4},{0xf1a154,1,4},{0xf1a154,7,4},{0xf1a154,13,4}};
     for(i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        CHECK(setup(m,0x4000,0xc000,0)==JW_OK);
        CHECK(guest_write(m,invalid[i].address,invalid[i].value,invalid[i].width,&r)==JW_GUEST_FAULT && !r.actual_steps && !m->state.audio_mode && !m->state.audio_phase && !m->state.audio_pairs);
     }}
    CHECK(jw_machine_create(&config,&other)==JW_OK);memcpy(before,other,sizeof(*before));
    CHECK(jw_machine_advance(other,1,&input,&r)==JW_NOT_READY && empty_audio(&r.audio) && same_machine(other,before));
    jw_machine_destroy(other);free(before);return 0;
}
static jw_status scripted(jw_machine *m,int gaps)
{
    uint16_t words[300];uint8_t image[632]={0};size_t n=0,i;
    const uint32_t values[]={0x4000,0xc000,0,5},addresses[]={0xf1a148,0xf1a14c,0xf1a150,0xf1a154};
    for(i=0;i<4;++i){words[n++]=0x23fc;words[n++]=(uint16_t)(values[i]>>16);words[n++]=(uint16_t)values[i];words[n++]=(uint16_t)(addresses[i]>>16);words[n++]=(uint16_t)addresses[i];}
    for(i=0;i<64;++i)words[n++]=0x4e71;
    words[n++]=0x23fc;words[n++]=0;words[n++]=gaps ? 0 : 1;words[n++]=0x00f1;words[n++]=gaps ? 0xa154 : 0xa150;
    if(gaps) {
        for(i=0;i<10;++i)words[n++]=0x4e71;
        words[n++]=0x23fc;words[n++]=0;words[n++]=5;words[n++]=0x00f1;words[n++]=0xa154;
    }
    for(i=0;i<(gaps ? 64u : 128u);++i)words[n++]=0x4e71;
    words[n++]=0x4e72;words[n++]=0x2700;
    if(n>300)return JW_LIMIT_EXCEEDED;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,m->profile_id);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);put32(image+24,(uint32_t)n*2);
    for(i=0;i<n;++i)put16(image+32+2*i,words[i]);
    return jw_machine_load(m,image,32+2*n);
}
static int capacity_cadence(jw_machine *m)
{
    jw_input input={{0,0}};jw_advance_result r;size_t i;unsigned v;
    static const uint32_t dividers[]={0,1,6,255};
    static const uint16_t signs[][2]={{0x0000,0x7fff},{0x8000,0xffff},{0x2000,0xa000}};
    static const int16_t numeric[][2]={{0,32767},{-32768,-1},{8192,-24576}};
    for(v=0;v<4;++v) {
        uint32_t period=64*(dividers[v]+1);
        CHECK(setup(m,0x4000,0xc000,dividers[v])==JW_OK && jw_machine_advance(m,4,&input,&r)==JW_OK);
        CHECK(jw_machine_advance(m,period-1,&input,&r)==JW_OK && empty_audio(&r.audio));
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.audio.frames==1 && r.audio.samples[0]==16384 && r.audio.samples[1]==-16384);
        CHECK(r.audio.rate_numerator==48000 && r.audio.rate_denominator==dividers[v]+1 && r.audio.ticks_per_frame==period && r.audio.frame_periods[0]==period && !r.audio.cadence_varies);
        CHECK(r.audio.sample_rate==(48000%(dividers[v]+1) ? 0 : 48000/(dividers[v]+1)));
        CHECK(jw_machine_advance(m,period*2,&input,&r)==JW_OK && r.audio.frames==2 && r.audio.samples[2]==16384 && r.audio.samples[3]==-16384);
    }
    for(v=0;v<3;++v) {
        CHECK(setup(m,signs[v][0],signs[v][1],0)==JW_OK && jw_machine_advance(m,68,&input,&r)==JW_OK && r.audio.frames==1);
        CHECK(r.audio.samples[0]==numeric[v][0] && r.audio.samples[1]==numeric[v][1]);
    }
    for(v=0;v<2;++v) {
        CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,4,&input,&r)==JW_OK);
        if(v)CHECK(jw_machine_advance(m,63,&input,&r)==JW_OK && empty_audio(&r.audio));
        m->devices.samples[31250]=1234;m->devices.samples[31251]=5678;m->devices.periods[15625]=0xfeedbeef;
        memset(m->ram,0xa5,16);
        CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.actual_steps==JW_MAX_WORK_STEPS && r.audio.frames==15625);
        for(i=0;i<r.audio.frames;++i)CHECK(r.audio.samples[2*i]==16384 && r.audio.samples[2*i+1]==-16384 && r.audio.frame_periods[i]==64);
        CHECK(m->devices.samples[31250]==1234 && m->devices.samples[31251]==5678 && m->devices.periods[15625]==0xfeedbeef);
        for(i=0;i<16;++i)CHECK(m->ram[i]==0xa5);
        CHECK(m->state.audio_phase==(v ? 63u : 0u));
    }
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,67,&input,&r)==JW_OK);
    m->state.audio_pairs=UINT64_MAX-1;
    CHECK(jw_machine_advance(m,2,&input,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps && empty_audio(&r.audio) && m->state.audio_phase==63);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.audio.frames==1 && m->state.audio_pairs==UINT64_MAX);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps && empty_audio(&r.audio));
    CHECK(jw_machine_advance(m,0,&input,&r)==JW_OK && !r.actual_steps);
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,36,&input,&r)==JW_OK);
    CHECK(guest_write(m,0xf1a150,1,4,&r)==JW_OK && !m->state.audio_phase && !r.audio.frames);
    m->state.stopped=1;
    CHECK(jw_machine_advance(m,127,&input,&r)==JW_OK && empty_audio(&r.audio));
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.audio.frames==1 && r.audio.ticks_per_frame==128);
    CHECK(guest_write(m,0xf1a154,0,4,&r)==JW_OK);m->state.stopped=1;
    CHECK(jw_machine_advance(m,200,&input,&r)==JW_OK && !r.actual_steps && r.stop_reason==JW_STOP_WAITING && empty_audio(&r.audio));
    CHECK(guest_write(m,0xf1a154,5,4,&r)==JW_OK);m->state.stopped=1;
    CHECK(jw_machine_advance(m,128,&input,&r)==JW_OK && r.audio.frames==1 && r.audio.samples[0]==16384 && r.audio.samples[1]==-16384);
    for(v=0;v<4;++v) {
        CHECK(setup(m,0x4000,0xc000,0)==JW_OK);
        put16(m->ram+0x1600,0x2039);put32(m->ram+0x1602,0xf1a148+4*v);m->state.pc=0x1600;
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps && !m->state.audio_pairs && empty_audio(&r.audio));
    }
    return 0;
}
static int partitioned(jw_machine *m)
{
    jw_config c={JW_API_VERSION,1};jw_machine *other=NULL;jw_input input={{0,0}};jw_advance_result r;
    int16_t samples[4],collected[4];uint32_t periods[2],collected_periods[2];size_t count=0,i,j;
    static const uint32_t chunks[]={17,51,1,37,91};
    CHECK(jw_machine_create(&c,&other)==JW_OK && scripted(m,0)==JW_OK && scripted(other,0)==JW_OK);
    CHECK(jw_machine_advance(m,197,&input,&r)==JW_OK && r.audio.frames==2 && r.audio.cadence_varies && !r.audio.sample_rate && !r.audio.rate_numerator && !r.audio.rate_denominator && !r.audio.ticks_per_frame);
    memcpy(samples,r.audio.samples,sizeof(samples));memcpy(periods,r.audio.frame_periods,sizeof(periods));
    CHECK(samples[0]==16384 && samples[1]==-16384 && samples[2]==16384 && samples[3]==-16384 && periods[0]==64 && periods[1]==128);
    for(i=0;i<5;++i) {
        CHECK(jw_machine_advance(other,chunks[i],&input,&r)==JW_OK && !r.audio.cadence_varies);
        for(j=0;j<r.audio.frames;++j) {
            CHECK(count<2);collected[2*count]=r.audio.samples[2*j];collected[2*count+1]=r.audio.samples[2*j+1];collected_periods[count++]=r.audio.frame_periods[j];
        }
    }
    CHECK(count==2 && !memcmp(samples,collected,sizeof(samples)) && !memcmp(periods,collected_periods,sizeof(periods)));
    CHECK(m->state.pc==other->state.pc && m->state.total_steps==other->state.total_steps && m->state.retired_instructions==other->state.retired_instructions && m->state.audio_pairs==other->state.audio_pairs && m->state.audio_phase==other->state.audio_phase && m->state.audio_divider==other->state.audio_divider);
    CHECK(!memcmp(m->devices.tx,other->devices.tx,sizeof(m->devices.tx)) && !memcmp(m->devices.shifter,other->devices.shifter,sizeof(m->devices.shifter)) && !memcmp(m->devices.unconsumed,other->devices.unconsumed,sizeof(m->devices.unconsumed)));
    jw_machine_destroy(other);
    CHECK(scripted(m,1)==JW_OK && jw_machine_advance(m,144,&input,&r)==JW_OK && r.audio.frames==2 && !r.audio.cadence_varies && r.audio.ticks_per_frame==64);
    CHECK(r.audio.frame_periods[0]==64 && r.audio.frame_periods[1]==64);
    return 0;
}
static int event_order(jw_machine *m)
{
    jw_input input={{0,0}};jw_advance_result r;uint8_t saved[24];
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,4,&input,&r)==JW_OK);
    m->state.video_mode=7;m->state.video_olp=0x1100;
    put32(m->ram+0x1100,0x00112002);put32(m->ram+0x1104,0x22004000);
    put32(m->ram+0x1108,0);put32(m->ram+0x110c,0x1004b000);
    put32(m->ram+0x1110,0);put32(m->ram+0x1114,12);memset(m->ram+0x1120,1,8);m->devices.palette[1]=0xf800;
    CHECK(jw_machine_advance(m,64,&input,&r)==JW_OK && r.video.valid && r.video.field_index==0 && r.video.pixels[0]==0xff0000 && r.audio.valid && r.audio.frames==1 && r.audio.samples[0]==16384 && r.audio.samples[1]==-16384);
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK && jw_machine_advance(m,4,&input,&r)==JW_OK);
    m->state.video_mode=7;m->state.video_olp=0x1100;m->ram[0x1107]=1; /* unsupported type */
    m->state.audio_phase=63;m->devices.shifter[1]=0xc000;m->devices.unconsumed[1]=0;
    memcpy(saved,m->ram+0x1100,24);
    CHECK(jw_machine_advance(m,64,&input,&r)==JW_GUEST_FAULT && r.actual_steps==64 && m->state.fault==JW_FAULT_DEVICE);
    CHECK(r.audio.valid && r.audio.frames==1 && r.audio.samples[0]==16384 && r.audio.samples[1]==-16384 && !r.video.valid && !memcmp(saved,m->ram+0x1100,24));
    CHECK(m->state.audio_phase==62 && m->state.audio_pairs==1);
    return 0;
}
static int from_fixture(jw_machine *m,const char *path,int pressed,int variant)
{
    uint8_t image[4096];size_t size;int error,closed;FILE *f=fopen(path,"rb");
    uint32_t expected_pixels[32]={0,0,0xff0000,0xff00,0xff,0xffffff,0xffff00,0xff00ff,0xffff,0,0,0,0,0,0,0,
        0,0,0,0xffff,0xff00ff,0xffff00,0xffffff,0xff,0xff00,0xff0000,0,0,0,0,0,0};
    jw_input input={{pressed ? JW_PAD_A : 0,0}};jw_advance_result r;jw_state s;
    CHECK(f);size=fread(image,1,sizeof(image),f);error=ferror(f);closed=fclose(f);CHECK(!error && !closed && size<sizeof(image));
    if(pressed)expected_pixels[2]=expected_pixels[25]=0xff;
    if(variant)expected_pixels[3]=expected_pixels[24]=0xffff;
    CHECK(jw_machine_load(m,image,size)==JW_OK && jw_machine_advance(m,120,&input,&r)==JW_OK && r.stop_reason==JW_STOP_BUDGET);
    CHECK(r.actual_steps==120 && r.retired_instructions==30 && r.idle_ticks==90 && r.interrupt_entries==0);
    CHECK(r.video.valid && r.video.width==16 && r.video.height==2 && r.video.stride_pixels==16 && r.video.field_index==0 && !r.video.interlaced && r.video.format==JW_PIXELS_XRGB8888);
    CHECK(!memcmp(r.video.pixels,expected_pixels,sizeof(expected_pixels)));
    CHECK(r.audio.valid && r.audio.frames==1 && r.audio.channels==2 && r.audio.format==JW_AUDIO_S16_INTERLEAVED && r.audio.sample_rate==48000 && r.audio.rate_numerator==48000 && r.audio.rate_denominator==1 && r.audio.ticks_per_frame==64 && !r.audio.cadence_varies && r.audio.frame_periods[0]==64);
    CHECK(r.audio.samples[0]==(pressed ? (variant ? 4096 : 8192) : (variant ? 12288 : 16384)) && r.audio.samples[1]==(pressed ? -24576 : -16384));
    CHECK(jw_machine_inspect(m,&s)==JW_OK && s.video_fields==1 && s.audio_pairs==1 && s.pc==0x131a && s.sp==0x200000 && s.sr==0x2700 && s.pads[0]==input.pads[0]);
    return 0;
}
/* These guests program the actual MMIO path; no device state injection. */
static jw_status output_guest(jw_machine *m,int audio,int video,int invalid)
{
    uint8_t image[512]={0};size_t n=32,i;
    const uint32_t addresses[]={0x1800,0x1804,0x1808,0x180c,0x1810,0x1814,0x1900,0x1904,0xf00402,0xf00020};
    const uint32_t values[]={0x00600003,0x021e0000,0x00010001,0x4050b000,0,4,0x01010101,0x01010101,0xf800,0x18000000};
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,2);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);
    if(video)for(i=0;i<10;++i){
        uint32_t width=i==8 ? 2u : 4u;
        put16(image+n,width==2 ? 0x33fc : 0x23fc);n+=2;
        if(width==2)put16(image+n,values[i]);else put32(image+n,values[i]+(invalid && i==1 ? 1u : 0u));
        n+=width;put32(image+n,i==6 ? 0x6000 : i==7 ? 0x6004 : addresses[i]);n+=4;
    }
    if(audio){
        static const uint32_t a[]={0xf1a148,0xf1a14c,0xf1a150,0xf1a154},v[]={0x4000,0xc000,0,5};
        for(i=0;i<4;++i){put16(image+n,0x23fc);put32(image+n+2,v[i]);put32(image+n+6,a[i]);n+=10;}
    }
    if(video){put16(image+n,0x33fc);put16(image+n+2,7);put32(image+n+4,0xf00028);n+=8;}
    put16(image+n,0x4e72);put16(image+n+2,0x2700);n+=4;
    put32(image+24,(uint32_t)n-32);return jw_machine_load(m,image,n);
}
static int development_output(void)
{
    jw_config c={JW_API_VERSION,2};jw_machine *m=NULL,*other=NULL,*before=malloc(sizeof(*before));
    jw_input input={{0,0}},different={{JW_PAD_A,0}},bad={{UINT32_MAX,0}};jw_advance_result r;
    uint64_t ticks[2][2];int16_t samples[2][4];unsigned mode,k;uint32_t remaining;
    CHECK(before && jw_machine_create(&c,&m)==JW_OK && jw_machine_create(&c,&other)==JW_OK);
    CHECK(setup(m,0x4000,0xc000,0)==JW_OK);
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r)==JW_OK && r.actual_steps==68 && r.audio.frames==1 && r.stop_reason==JW_STOP_OUTPUT);
    CHECK(r.audio.samples[0]==16384 && r.audio.samples[1]==-16384 && !r.video.valid);
    memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,0,&different,&r)==JW_OK && !r.actual_steps && empty_audio(&r.audio) && same_machine(m,before));
    CHECK(jw_machine_advance(m,1,&bad,&r)==JW_INVALID_ARGUMENT && empty_audio(&r.audio) && same_machine(m,before));
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS+1,&input,&r)==JW_LIMIT_EXCEEDED && same_machine(m,before));
    CHECK(jw_machine_advance(m,64,&input,&r)==JW_OK && r.actual_steps==64 && r.audio.frames==1 && r.stop_reason==JW_STOP_OUTPUT);
    /* Large and awkwardly split requests retain the same emission ticks,
     * including a disabled interval and restart, not just nominal cadence. */
    for(mode=0;mode<2;++mode){
        uint64_t elapsed=0;CHECK(scripted(m,1)==JW_OK);
        for(k=0;k<2;++k){
            do{CHECK(jw_machine_advance(m,mode ? 17 : 1000,&input,&r)==JW_OK);elapsed+=r.actual_steps;CHECK(r.actual_steps);}
            while(!r.audio.valid);
            ticks[mode][k]=elapsed;memcpy(samples[mode]+2*k,r.audio.samples,2*sizeof(int16_t));
            CHECK(r.audio.frames==1 && r.stop_reason==JW_STOP_OUTPUT);
        }
    }
    CHECK(ticks[0][0]==68 && ticks[0][1]==144 && !memcmp(ticks[0],ticks[1],sizeof(ticks[0])) && !memcmp(samples[0],samples[1],sizeof(samples[0])));
    for(mode=0;mode<3;++mode){
        CHECK(output_guest(m,mode!=0,1,mode==2)==JW_OK);
        /* video-only event at tick74; coincident A/V at tick78. */
        remaining=mode ? 78 : 74;
        CHECK(jw_machine_advance(m,remaining-1,&input,&r)==JW_OK && r.actual_steps==remaining-1 && !r.video.valid && !r.audio.valid);
        CHECK(jw_machine_advance(m,1,&input,&r)==(mode==2 ? JW_GUEST_FAULT : JW_OK) && r.actual_steps==1);
        if(mode==2){CHECK(r.stop_reason==JW_STOP_GUEST_FAULT && !r.video.valid && !r.audio.valid && m->state.audio_pairs==0 && m->state.audio_phase==63);}
        else{
            const uint32_t *pixels=r.video.pixels;const int16_t *audio=r.audio.samples;uint32_t pixel=pixels[0];
            CHECK(r.stop_reason==JW_STOP_OUTPUT && r.video.valid && pixel==0xff0000 && r.audio.frames==(mode ? 1u : 0u));
            if(mode)CHECK(audio[0]==16384 && audio[1]==-16384);
            memcpy(before,m,sizeof(*before));
            CHECK(output_guest(other,1,1,0)==JW_OK && jw_machine_advance(other,1000,&input,&r)==JW_OK && same_machine(m,before));
            CHECK(pixels[0]==pixel && (!mode || (audio[0]==16384 && audio[1]==-16384)));
            CHECK(jw_machine_advance(m,0,&different,&r)==JW_OK && !r.video.valid && empty_audio(&r.audio) && same_machine(m,before));
        }
    }
    jw_machine_destroy(m);jw_machine_destroy(other);free(before);return 0;
}
int main(int argc,char **argv)
{
    jw_config c={JW_API_VERSION,1};jw_machine *m=NULL;int result;
    CHECK(jw_machine_create(&c,&m)==JW_OK);
    if(argc==5 && !strcmp(argv[1],"--fixture")) {
        CHECK((!strcmp(argv[3],"0") || !strcmp(argv[3],"1")) && (!strcmp(argv[4],"0") || !strcmp(argv[4],"1")));
        result=from_fixture(m,argv[2],argv[3][0]-'0',argv[4][0]-'0');jw_machine_destroy(m);return result;
    }
    CHECK(argc==1);
    result=transport(m) || initial_boundaries(m) || capacity_cadence(m) || partitioned(m) || event_order(m) || development_output();jw_machine_destroy(m);return result;
}
