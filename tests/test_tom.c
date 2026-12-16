#include "jaggywar/jaggywar.h"
#include "machine_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); return 1; } } while(0)
void *jw_test_allocate(size_t n) { return calloc(1,n); }
static void put16(uint8_t *p,uint32_t n) { p[0]=(uint8_t)(n>>8); p[1]=(uint8_t)n; }
static void put32(uint8_t *p,uint32_t n) { put16(p,n>>16);put16(p+2,n); }
static jw_status load_profile(jw_machine *m,uint32_t profile,const uint16_t *words,size_t n)
{
    uint8_t image[512]={0};size_t i;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,profile);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);put32(image+24,(uint32_t)n*2);
    for(i=0;i<n;++i) put16(image+32+2*i,words[i]);
    return jw_machine_load(m,image,32+2*n);
}
static jw_status load(jw_machine *m,const uint16_t *words,size_t n)
{ return load_profile(m,1,words,n); }
static int generated(jw_machine *m,const char *path)
{
    uint8_t image[512],ram[4],frame[6];size_t size,copied; jw_state s;
    jw_input input={{0,0}};jw_advance_result r;FILE *f=fopen(path,"rb");
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f)&&fclose(f)==0);
    CHECK(jw_machine_load(m,image,size)==JW_OK);
    CHECK(jw_machine_advance(m,200,&input,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING);
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    CHECK(s.interrupt_entries==1 && s.retired_instructions==12 && s.idle_ticks==7 && s.total_steps==20);
    CHECK(s.pc==0x1034 && s.sp==0x200000 && s.sr==0x2700);
    CHECK(jw_machine_read_ram(m,0x1800,ram,4,&copied)==JW_OK && !memcmp(ram,"\x12\x34\x56\x78",4));
    CHECK(jw_machine_read_ram(m,0x1804,ram,4,&copied)==JW_OK && !memcmp(ram,"\xc0\xde\0\x01",4));
    CHECK(jw_machine_read_ram(m,0x1ffffa,frame,6,&copied)==JW_OK && !memcmp(frame,"\x20\0\0\0\x10\x26",6));
    {
        unsigned variant;
        for(variant=0;variant<3;++variant) {
            uint8_t changed[512];memcpy(changed,image,size);
            if(variant==0) put16(changed+32+0x1c,0);
            if(variant==1) put16(changed+32+0x14,0);
            if(variant==2) put16(changed+32+0x24,0x2700);
            CHECK(jw_machine_load(m,changed,size)==JW_OK);
            CHECK(jw_machine_advance(m,40,&input,&r)==JW_OK);
            CHECK(jw_machine_inspect(m,&s)==JW_OK && !s.interrupt_entries && s.retired_instructions==5);
            CHECK(jw_machine_read_ram(m,0x1800,ram,4,&copied)==JW_OK && !ram[0] && !ram[1] && !ram[2] && !ram[3]);
            if(!variant) CHECK(!s.tom.pending && !s.tom.pit0 && s.idle_ticks==0 && r.stop_reason==JW_STOP_WAITING);
            else CHECK(s.tom.pending && s.idle_ticks==35 && r.stop_reason==JW_STOP_BUDGET && s.tom.enabled==(variant==2));
        }
    }
    return 0;
}
static int same_state(const jw_state *a,const jw_state *b)
{
    return a->content==b->content && a->pc==b->pc && a->sp==b->sp && a->sr==b->sr &&
      a->total_steps==b->total_steps && a->retired_instructions==b->retired_instructions &&
      a->interrupt_entries==b->interrupt_entries && a->idle_ticks==b->idle_ticks && a->virtual_ticks==b->virtual_ticks &&
      a->stopped==b->stopped && !memcmp(a->d,b->d,sizeof(a->d)) && !memcmp(a->pads,b->pads,sizeof(a->pads)) &&
      a->tom.pit0==b->tom.pit0 && a->tom.pit1==b->tom.pit1 && a->tom.period==b->tom.period &&
      a->tom.countdown==b->tom.countdown && a->tom.pending==b->tom.pending &&
      a->tom.enabled==b->tom.enabled && a->tom.priority_restored==b->tom.priority_restored;
}
static int fault_is_atomic(jw_machine *m)
{
    jw_state before=m->state; uint8_t *ram=malloc(JW_ARENA_BYTES);
    jw_input input={{JW_PAD_A,JW_PAD_B}};jw_advance_result r;
    CHECK(ram); memcpy(ram,m->ram,JW_ARENA_BYTES);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps);
    CHECK(m->state.fault && same_state(&before,&m->state) && !memcmp(ram,m->ram,JW_ARENA_BYTES));
    free(ram); return 0;
}
static void pending(jw_machine *m,uint32_t sp,uint32_t target)
{
    m->state.sr=0x2000;m->state.sp=sp;m->state.stopped=1;
    m->state.tom.enabled=m->state.tom.pending=1;
    put32(m->ram+0x100,target);
}
static int boundaries(jw_machine *m)
{
    jw_input input={{0,0}};jw_advance_result r;size_t i;unsigned variant;
    const uint16_t timer[]={0x33fc,3,0x00f0,0x0050,0x33fc,1,0x00f0,0x0052,0x4e72,0x2700};
    const uint16_t maximum[]={0x33fc,0xffff,0x00f0,0x0050,0x33fc,0xffff,0x00f0,0x0052,0x4e72,0x2700};
    const uint16_t clear[]={0x33fc,0x808,0x00f0,0x00e0};
    const uint16_t priority[]={0x33fc,0xabcd,0x00f0,0x00e2};
    const uint16_t read_pending[]={0x3039,0x00f0,0x00e0};
    const uint16_t invalid[][5]={{0x23fc,0,1,0x00f0,0x0050},{0x33fc,1,0x00f0,0x00e0},
       {0x3039,0x00f0,0x0050},{0x3039,0x00f0,0x0052},{0x3039,0x00f0,0x00e2},
       {0x2039,0x00f0,0x00e0},{0x33fc,1,0x00f0,0x0051}};
    const uint32_t invalid_sp[]={0,4,5,7,0x200002,0x1fffff};
    const uint32_t invalid_pc[]={0x1041,0x200000,0x1000000,UINT32_MAX};
    const uint16_t nop[]={0x4e71}, rte[]={0x4e73};
    CHECK(load(m,timer,10)==JW_OK);
    CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && m->state.tom.period==8 && m->state.tom.countdown==8);
    CHECK(jw_machine_advance(m,7,&input,&r)==JW_OK && !m->state.tom.pending && m->state.tom.countdown==1);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.tom.pending && m->state.tom.countdown==8);
    CHECK(!m->state.tom.enabled && !m->state.interrupt_entries && m->state.idle_ticks==7);
    /* Enable alone does not override SR mask; subsequent divisor write restarts. */
    m->state.tom.enabled=1;
    CHECK(jw_machine_advance(m,8,&input,&r)==JW_OK && !m->state.interrupt_entries && m->state.tom.countdown==8);
    m->state.stopped=0;m->state.pc=0x1000;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.tom.countdown==8);
    CHECK(load(m,maximum,10)==JW_OK);
    CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && m->state.tom.period==UINT64_C(4294967296) && m->state.tom.countdown==UINT64_C(4294967296));
    CHECK(jw_machine_advance(m,3,&input,&r)==JW_OK && m->state.tom.countdown==UINT64_C(4294967293) && !m->state.tom.pending);
    CHECK(load(m,clear,4)==JW_OK);m->state.tom.pending=1;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.tom.enabled && !m->state.tom.pending && !m->state.tom.priority_restored);
    CHECK(load(m,priority,4)==JW_OK);m->state.tom.pending=1;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.tom.priority_restored && m->state.tom.pending && !m->state.tom.enabled);
    CHECK(load(m,read_pending,3)==JW_OK);m->state.tom.pending=1;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.d[0]==8 && m->state.tom.pending);
    for(i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        CHECK(load(m,invalid[i],5)==JW_OK);
        m->state.tom.pit0=3;m->state.tom.pit1=1;m->state.tom.period=m->state.tom.countdown=8;
        CHECK(!fault_is_atomic(m));
    }
    for(i=0;i<sizeof(invalid_sp)/sizeof(invalid_sp[0]);++i) {
        CHECK(load(m,nop,1)==JW_OK);pending(m,invalid_sp[i],0x1000);CHECK(!fault_is_atomic(m));
    }
    for(i=0;i<sizeof(invalid_pc)/sizeof(invalid_pc[0]);++i) {
        CHECK(load(m,nop,1)==JW_OK);pending(m,0x200000,invalid_pc[i]);CHECK(!fault_is_atomic(m));
    }
    CHECK(load(m,nop,1)==JW_OK);pending(m,6,0x1000);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.interrupt_entries==1 && m->state.sp==0 && m->state.sr==0x2200 && !m->state.stopped);
    CHECK(!memcmp(m->ram,"\x20\0\0\0\x10\0",6));
    for(variant=0;variant<6;++variant) {
        CHECK(load(m,rte,1)==JW_OK);m->state.sp=0x1800;
        put16(m->ram+0x1800,0x2000);put32(m->ram+0x1802,0x1000);
        if(variant==0) m->state.sp=0x1ffffc;
        if(variant==1) m->state.sp=0x1801;
        if(variant==2) put16(m->ram+0x1800,0);
        if(variant==3) put16(m->ram+0x1800,0xa000);
        if(variant==4) put32(m->ram+0x1802,0x1001);
        if(variant==5) put32(m->ram+0x1802,0x200000);
        CHECK(!fault_is_atomic(m));
    }
    CHECK(load(m,rte,1)==JW_OK);m->state.sp=0x1800;
    put16(m->ram+0x1800,0x2315);put32(m->ram+0x1802,0x1000);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.sr==0x2315 && m->state.sp==0x1806 && m->state.pc==0x1000);
    for(variant=0;variant<3;++variant) {
        jw_state before;
        CHECK(load(m,nop,1)==JW_OK);pending(m,0x200000,0x1000);
        m->state.tom.pit0=3;m->state.tom.period=m->state.tom.countdown=4;
        if(variant==0) m->state.interrupt_entries=UINT64_MAX;
        if(variant==1) {m->state.idle_ticks=UINT64_MAX;m->state.tom.enabled=0;}
        if(variant==2) m->state.virtual_ticks=UINT64_MAX;
        before=m->state;
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps && same_state(&before,&m->state));
    }
    CHECK(jw_machine_reset(m)==JW_OK && !m->state.fault && !m->state.tom.pending && !m->state.tom.pit0 && !m->state.tom.period);
    return 0;
}

static void put_move_w(uint16_t *words,size_t *n,uint16_t value,uint16_t address)
{ words[(*n)++]=0x33fc;words[(*n)++]=value;words[(*n)++]=0x00f0;words[(*n)++]=address; }
static void put_move_l(uint16_t *words,size_t *n,uint32_t value,uint32_t address)
{ words[(*n)++]=0x23fc;words[(*n)++]=(uint16_t)(value>>16);words[(*n)++]=(uint16_t)value;
  words[(*n)++]=(uint16_t)(address>>16);words[(*n)++]=(uint16_t)address; }

static int tom_contract(void)
{
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *m=NULL,*single=NULL,*chunked=NULL; jw_input input={{0,0}}; jw_advance_result r;
    uint16_t loop[]={0x33fc,7,0x00f0,0x0028,0x60fe};
    uint16_t compare[16]; size_t n=0; unsigned i;
    CHECK(jw_machine_create(&config,&m)==JW_OK);
    CHECK(load_profile(m,5,loop,5)==JW_OK);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && m->devices.tom_h==1);
    { jw_state before=m->state; uint16_t h=m->devices.tom_h,v=m->devices.tom_v;
      CHECK(jw_machine_advance(m,0,&input,&r)==JW_OK && !r.actual_steps);
      CHECK(m->devices.tom_h==h && m->devices.tom_v==v && !memcmp(&before,&m->state,sizeof(before))); }
    CHECK(jw_machine_advance(m,78,&input,&r)==JW_OK && m->devices.tom_h==79 && m->devices.tom_v==0);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==1);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==1 && m->devices.tom_v==1);
    CHECK(jw_machine_advance(m,19118,&input,&r)==JW_OK && m->devices.tom_h==79 && m->devices.tom_v==239 && m->devices.tom_fields==0);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==0 && m->devices.tom_fields==1);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==1 && m->devices.tom_v==0);
    CHECK(jw_machine_advance(m,19199,&input,&r)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==0 && m->devices.tom_fields==2);
    CHECK(m->state.video_fields==0 && !r.video.valid);

    n=0;put_move_w(compare,&n,17,0x004e);put_move_w(compare,&n,7,0x0028);compare[n++]=0x60fe;
    CHECK(load_profile(m,5,compare,n)==JW_OK);
    CHECK(jw_machine_advance(m,1360,&input,&r)==JW_OK && m->devices.tom_h==79 && m->devices.tom_v==16 && !m->devices.vi_pending);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==17 && m->devices.vi_pending);
    CHECK(!m->state.interrupt_entries);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && !m->state.interrupt_entries && m->devices.vi_pending);

    /* Both legal compares are guest-programmable while disabled; the last wins. */
    n=0;put_move_w(compare,&n,17,0x004e);put_move_w(compare,&n,37,0x004e);
    put_move_w(compare,&n,7,0x0028);compare[n++]=0x60fe;
    CHECK(load_profile(m,5,compare,n)==JW_OK);
    CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && m->devices.vi_compare==37 && m->devices.tom_h==0 && m->devices.tom_v==0);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==1);

    n=0;put_move_w(compare,&n,7,0x0028);compare[n++]=0x4e71;
    put_move_w(compare,&n,7,0x0028);compare[n++]=0x60fe;
    CHECK(load_profile(m,5,compare,n)==JW_OK);
    CHECK(jw_machine_advance(m,3,&input,&r)==JW_OK && m->devices.tom_h==3 && m->devices.tom_v==0);

    /* Disable freezes the beam and clears VI pending; re-enable restarts at zero. */
    { uint16_t transitions[128];size_t count=0;
      put_move_w(transitions,&count,1,0x004e);put_move_w(transitions,&count,7,0x0028);
      for(i=0;i<79;++i)transitions[count++]=0x4e71;
      put_move_w(transitions,&count,0,0x0028);put_move_w(transitions,&count,7,0x0028);transitions[count++]=0x60fe;
      CHECK(load_profile(m,5,transitions,count)==JW_OK);
      CHECK(jw_machine_advance(m,81,&input,&r)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==1 && m->devices.vi_pending);
      CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==1 && !m->devices.vi_pending && m->devices.vi_compare==1);
      CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==1 && m->devices.tom_v==0 && !m->devices.vi_pending && m->devices.tom_fields==0); }
    CHECK(jw_machine_reset(m)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==0 &&
          !m->devices.vi_compare && !m->devices.vi_pending && !m->devices.tom_fields);
    CHECK(load_profile(m,5,loop,5)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==0 &&
          !m->devices.vi_compare && !m->devices.vi_pending && !m->devices.tom_fields);

    /* Equivalent cumulative work has an independent arithmetic endpoint. */
    CHECK(jw_machine_create(&config,&single)==JW_OK && jw_machine_create(&config,&chunked)==JW_OK);
    CHECK(load_profile(single,5,loop,5)==JW_OK && load_profile(chunked,5,loop,5)==JW_OK);
    CHECK(jw_machine_advance(single,38400,&input,&r)==JW_OK);
    CHECK(jw_machine_advance(chunked,1,&input,&r)==JW_OK);
    { static const uint32_t parts[]={0,78,1,80,191,1,16384,21664};
      for(i=0;i<sizeof(parts)/sizeof(parts[0]);++i) CHECK(jw_machine_advance(chunked,parts[i],&input,&r)==JW_OK); }
    CHECK(single->devices.tom_h==chunked->devices.tom_h && single->devices.tom_v==chunked->devices.tom_v &&
          single->devices.tom_fields==chunked->devices.tom_fields && single->state.total_steps==chunked->state.total_steps);
    CHECK(single->devices.tom_fields==2 && single->devices.tom_h==0 && single->devices.tom_v==0);
    CHECK(jw_machine_reset(single)==JW_OK && !single->devices.vi_compare && !single->devices.tom_fields);
    CHECK(jw_machine_advance(single,38400,&input,&r)==JW_OK && single->devices.tom_fields==2 && single->devices.tom_h==0 && single->devices.tom_v==0);

    /* A guest-configured PIT interrupt entry is one committed TOM step. */
    { uint16_t pit_guest[32];size_t count=0;
      put_move_w(pit_guest,&count,7,0x0028);put_move_w(pit_guest,&count,3,0x0050);
      put_move_w(pit_guest,&count,1,0x0052);put_move_w(pit_guest,&count,8,0x00e0);
      pit_guest[count++]=0x46fc;pit_guest[count++]=0x2000;
      pit_guest[count++]=0x4e72;pit_guest[count++]=0x2000;pit_guest[count++]=0x60fe;
      CHECK(load_profile(m,5,pit_guest,count)==JW_OK);
      put32(m->ram+0x100,0x1040);put16(m->ram+0x1040,0x4e71);
      CHECK(jw_machine_advance(m,12,&input,&r)==JW_OK && r.actual_steps==12 && r.interrupt_entries==1 && m->state.pc==0x1040);
      CHECK(m->devices.tom_h==12 && m->state.total_steps==12); }

    /* Serial output is yielded only after the same step's TOM clock advances. */
    { uint16_t serial[32];size_t count=0;
      put_move_w(serial,&count,7,0x0028);put_move_l(serial,&count,0x4000,0xf1a148);
      put_move_l(serial,&count,0xc000,0xf1a14c);put_move_l(serial,&count,0,0xf1a150);
      put_move_l(serial,&count,5,0xf1a154);serial[count++]=0x60fe;
      CHECK(load_profile(m,5,serial,count)==JW_OK);
      CHECK(jw_machine_advance(m,100,&input,&r)==JW_OK && r.stop_reason==JW_STOP_OUTPUT && r.audio.valid && r.audio.frames==1);
      CHECK(r.actual_steps==69 && m->devices.tom_h==69 && m->state.total_steps==69);
      CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && r.stop_reason==JW_STOP_BUDGET &&
            !r.audio.frames && m->devices.tom_h==70 && m->state.total_steps==70); }

    /* A refused staged MMIO write faults before committing its instruction or clock. */
    { jw_machine *before=malloc(sizeof(*before));jw_input fault_input={{JW_PAD_A,JW_PAD_B}};CHECK(before);
    for(i=0;i<10;++i) {
        uint16_t bad[12];size_t count=0;uint16_t addr=0x0028,val=6;
        if(i==0) { put_move_w(bad,&count,7,0x0028);addr=0x0028;val=6; }
        if(i==1) { addr=0x004e;val=0; }
        if(i==2) { addr=0x004e;val=2; }
        if(i==3) { addr=0x004e;val=240; }
        if(i==4) { addr=0x002e;val=79; }
        if(i==5) { addr=0x003e;val=239; }
        if(i==6) { addr=0x0030;val=1; }
        if(i==7) { addr=0x0058;val=1; }
        if(i==8) { put_move_w(bad,&count,7,0x0028);addr=0x004e;val=17; }
        if(i==9) { bad[count++]=0x23fc;bad[count++]=0;bad[count++]=7;bad[count++]=0x00f0;bad[count++]=0x0028; }
        if(i!=9) put_move_w(bad,&count,val,addr);
        CHECK(load_profile(m,5,bad,count)==JW_OK);
        if(i==0 || i==8) CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==1);
        memcpy(before,m,sizeof(*before));
        CHECK(jw_machine_advance(m,1,&fault_input,&r)==JW_GUEST_FAULT && !r.actual_steps);
        before->state.fault=m->state.fault;before->state.fault_pc=m->state.fault_pc;
        before->state.fault_address=m->state.fault_address;before->state.fault_opcode=m->state.fault_opcode;
        before->state.fault_opcode_valid=m->state.fault_opcode_valid;
        CHECK(m->state.fault==JW_FAULT_ADDRESS && !memcmp(m,before,sizeof(*m)));
        memcpy(before,m,sizeof(*before));
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps && !memcmp(m,before,sizeof(*m)));
    }
    { const uint16_t read_vi[]={0x3039,0x00f0,0x004e};
      CHECK(load_profile(m,5,read_vi,3)==JW_OK);
      CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps &&
            m->state.fault==JW_FAULT_ADDRESS && !m->devices.tom_h && !m->devices.tom_v); }
    free(before); }
    /* Enabled TOM work keeps a stopped guest progressing, with the existing hard request bound. */
    { uint16_t stopped[]={0x33fc,7,0x00f0,0x0028,0x4e72,0x2700};
      CHECK(load_profile(m,5,stopped,6)==JW_OK);
      CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && m->state.stopped && m->devices.tom_h==2);
      CHECK(jw_machine_advance(m,1000000,&input,&r)==JW_OK && r.actual_steps==1000000);
      { jw_machine *before=malloc(sizeof(*before));jw_input rejected_input={{JW_PAD_A,JW_PAD_HASH}};CHECK(before);memcpy(before,m,sizeof(*before));
        CHECK(jw_machine_advance(m,1000001,&rejected_input,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps && !memcmp(m,before,sizeof(*m)));free(before); } }
    jw_machine_destroy(m);jw_machine_destroy(single);jw_machine_destroy(chunked);return 0;
}
int main(int argc,char **argv)
{
    jw_config c={JW_API_VERSION,1};jw_machine *m=NULL;int result;
    const uint16_t words[]={0x33fc,3,0x00f0,0x0050,0x33fc,1,0x00f0,0x0052,0x4e72,0x2700};
    jw_input input={{0,0}};jw_advance_result r;
    CHECK(jw_machine_create(&c,&m)==JW_OK);
    if(argc==2 && !strcmp(argv[1],"--boundaries")) result=boundaries(m) || tom_contract();
    else if(argc==2) result=generated(m,argv[1]);
    else { CHECK(load(m,words,10)==JW_OK); CHECK(jw_machine_advance(m,10,&input,&r)==JW_OK); result=0; }
    jw_machine_destroy(m);return result;
}
