#include "jaggywar/jaggywar.h"
#include "machine_internal.h"
#include "dsp_full.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); return 1; } } while(0)
void *jw_test_allocate(size_t n) { return calloc(1,n); }
static void put16(uint8_t *p,uint32_t n) { p[0]=(uint8_t)(n>>8); p[1]=(uint8_t)n; }
static void put32(uint8_t *p,uint32_t n) { put16(p,n>>16);put16(p+2,n); }
static void put64(uint8_t *p,uint64_t n) { put32(p,(uint32_t)(n>>32));put32(p+4,(uint32_t)n); }
static void install_stop_object(jw_machine *m)
{
    put64(m->ram+0x1100,4);m->state.video_olp=0x1100;
}
static void put_move_w(uint16_t *words,size_t *n,uint16_t value,uint16_t address);
static void put_move_l(uint16_t *words,size_t *n,uint32_t value,uint32_t address);
static int make_envelope(uint32_t profile,uint32_t payload_size,const uint8_t *payload,uint8_t **out,size_t *size)
{
    uint8_t *image=(uint8_t *)calloc(1,32+payload_size);
    if(!image)return 0;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,profile);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);put32(image+24,payload_size);
    memcpy(image+32,payload,payload_size);*out=image;*size=32+payload_size;return 1;
}
static int make_stop_guest(uint8_t **out,size_t *size,int bgen,int bg_while_enabled)
{
    uint8_t payload[0x300]={0};uint16_t words[64];size_t n=0;uint64_t header;
    put_move_l(words,&n,0x11000000,0xf00020);
    put_move_w(words,&n,0xe040,0x002a);put_move_w(words,&n,0x0080,0x002c);
    if(!bg_while_enabled)put_move_w(words,&n,0xf800,0x0058);
    put_move_w(words,&n,bgen?0x87:7,0x0028);
    if(bg_while_enabled)put_move_w(words,&n,0xf800,0x0058);
    words[n++]=0x4e72;words[n++]=0x2700;
    {size_t i;for(i=0;i<n;++i)put16(payload+2*i,words[i]);}
    header=4;
    put64(payload+0x100,header);
    return make_envelope(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM,sizeof(payload),payload,out,size);
}
static int make_bitmap_guest(uint8_t **out,size_t *size)
{
    enum { PAYLOAD_SIZE=0x9800, DATA_OFFSET=0x200, SOURCE_BYTES=160*120*2 };
    uint8_t *payload=(uint8_t *)calloc(1,PAYLOAD_SIZE);uint16_t words[32];size_t n=0;uint64_t header;unsigned i;
    if(!payload)return 0;
    put_move_l(words,&n,0x11000000,0xf00020);put_move_w(words,&n,7,0x0028);words[n++]=0x4e72;words[n++]=0x2700;
    for(i=0;i<n;++i)put16(payload+2*i,words[i]);
    header=((uint64_t)(0x1200/8)<<43)|((uint64_t)(0x1110/8)<<24)|((uint64_t)120<<14);
    put64(payload+0x100,header);put64(payload+0x108,UINT64_C(0x0000000280a0c000));put64(payload+0x110,4);
    for(i=0;i<160*120;++i)put16(payload+DATA_OFFSET+2*i,0x8410);
    /* Channel and corner witnesses are independent of the generator pattern. */
    put16(payload+DATA_OFFSET+2*(10*160+10),0xf800);
    put16(payload+DATA_OFFSET+2*(20*160+20),0x003f);
    put16(payload+DATA_OFFSET+2*(30*160+30),0x07c0);
    put16(payload+DATA_OFFSET+2*(40*160+40),0xffff);
    put16(payload+DATA_OFFSET+2*(50*160+50),0xabcd);
    put16(payload+DATA_OFFSET+2*0,0xf800);
    put16(payload+DATA_OFFSET+2*159,0x003f);
    put16(payload+DATA_OFFSET+2*(119*160),0x07c0);
    put16(payload+DATA_OFFSET+2*(119*160+159),0xffff);
    i=(unsigned)make_envelope(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM,PAYLOAD_SIZE,payload,out,size);
    free(payload);return (int)i;
}
static int make_tone_guest(uint8_t **out,size_t *size,uint32_t *start,uint32_t divider)
{
    enum { PAYLOAD_SIZE=0x2000, MAX_WORDS=0x1000 };
    static dsp_tone_write writes[DSP_TONE_MAX_WRITES];
    dsp_full_code code;
    uint8_t payload[PAYLOAD_SIZE]={0};
    uint16_t words[MAX_WORDS];
    size_t n=0,i,count;
    count=dsp_full_build(0,dsp_tone_left,dsp_tone_right,writes,&code,NULL);
    if(!count)return 0;
    for(i=0;i<count;++i) {
        if(n+5>MAX_WORDS)return 0;
        put_move_l(words,&n,writes[i].value,writes[i].address);
    }
    /* Five register writes and the two-word STOP still have to fit. */
    if(n+5*5+2>MAX_WORDS)return 0;
    put_move_l(words,&n,divider,0xf1a150);
    put_move_l(words,&n,0x00050005,0xf1a10c);
    /* The full-state program lives in its own local-RAM region (Plan 38-01),
     * not at the tone program's entry. */
    put_move_l(words,&n,DSP_FULL_MAIN,0xf1a110);
    put_move_l(words,&n,1,0xf1a114);
    put_move_l(words,&n,0x15,0xf1a154);
    words[n++]=0x4e72;words[n++]=0x2700; /* STOP #$2700 */
    if(n*2>PAYLOAD_SIZE)return 0;
    for(i=0;i<n;++i)put16(payload+2*i,words[i]);
    /* The start is the write count plus the five register writes. */
    *start=(uint32_t)count+5u;
    return make_envelope(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM,(uint32_t)(2*n),payload,out,size);
}
static int emit_tom_fixtures(const char *directory)
{
    uint8_t *stop=NULL,*bitmap=NULL,*tone=NULL,*tone_div0=NULL;size_t stop_size=0,bitmap_size=0,tone_size=0,tone_div0_size=0;char path[1024];FILE *f;uint32_t start=0,start_div0=0;
    if(!make_stop_guest(&stop,&stop_size,1,1)||!make_bitmap_guest(&bitmap,&bitmap_size)||!make_tone_guest(&tone,&tone_size,&start,DSP_TONE_DIVIDER)||!make_tone_guest(&tone_div0,&tone_div0_size,&start_div0,0))goto fail;
    /* The divider is only an immediate word, so the instruction count and the
     * derived start must not move between the two fixtures. */
    if(start_div0!=start)goto fail;
    if(snprintf(path,sizeof(path),"%s/tom-stop.jgd",directory)>=(int)sizeof(path))goto fail;
    f=fopen(path,"wb");if(!f)goto fail;if(fwrite(stop,1,stop_size,f)!=stop_size||fclose(f)!=0)goto fail;
    if(snprintf(path,sizeof(path),"%s/tom-bitmap.jgd",directory)>=(int)sizeof(path))goto fail;
    f=fopen(path,"wb");if(!f)goto fail;if(fwrite(bitmap,1,bitmap_size,f)!=bitmap_size||fclose(f)!=0)goto fail;
    if(snprintf(path,sizeof(path),"%s/tone.jgd",directory)>=(int)sizeof(path))goto fail;
    f=fopen(path,"wb");if(!f)goto fail;if(fwrite(tone,1,tone_size,f)!=tone_size||fclose(f)!=0)goto fail;
    if(snprintf(path,sizeof(path),"%s/tone-div0.jgd",directory)>=(int)sizeof(path))goto fail;
    f=fopen(path,"wb");if(!f)goto fail;if(fwrite(tone_div0,1,tone_div0_size,f)!=tone_div0_size||fclose(f)!=0)goto fail;
    if(snprintf(path,sizeof(path),"%s/tone-start.txt",directory)>=(int)sizeof(path))goto fail;
    f=fopen(path,"w");if(!f)goto fail;if(fprintf(f,"%u\n",start)<0||fclose(f)!=0)goto fail;
    free(stop);free(bitmap);free(tone);free(tone_div0);return 1;
fail:
    free(stop);free(bitmap);free(tone);free(tone_div0);return 0;
}
static jw_status load_profile(jw_machine *m,uint32_t profile,const uint16_t *words,size_t n)
{
    uint8_t image[512]={0};size_t i;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,profile);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);put32(image+24,(uint32_t)n*2);
    for(i=0;i<n;++i) put16(image+32+2*i,words[i]);
    {
        jw_status status=jw_machine_load(m,image,32+2*n);
        if(status==JW_OK && profile==JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM) {
            /* Every Phase 20 timing guest has a valid STOP object, so its
             * scheduled render cannot accidentally change a clock test. */
            install_stop_object(m);
        }
        return status;
    }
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
            else CHECK(s.tom.pending && s.idle_ticks==35 && r.stop_reason==JW_STOP_BUDGET && s.tom.enabled==(uint32_t)(variant==2));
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
static jw_status advance_work(jw_machine *m,uint32_t steps,const jw_input *input,jw_advance_result *last)
{
    while(steps) {
        jw_status status=jw_machine_advance(m,steps,input,last);
        if(status!=JW_OK)return status;
        if(!last->actual_steps)return JW_GUEST_FAULT;
        steps-=last->actual_steps;
    }
    return JW_OK;
}
static int fault_is_atomic(jw_machine *m)
{
    jw_machine *before=(jw_machine *)malloc(sizeof(*before));
    jw_input input={{JW_PAD_A,JW_PAD_B}};jw_advance_result r;
    CHECK(before);memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps);
    CHECK(m->state.fault);
    /* A refused write may update only the established sticky fault record. The
     * full snapshot includes private VI and TOM device/register state too. */
    before->state.fault=m->state.fault;before->state.fault_pc=m->state.fault_pc;
    before->state.fault_address=m->state.fault_address;before->state.fault_opcode=m->state.fault_opcode;
    before->state.fault_opcode_valid=m->state.fault_opcode_valid;
    CHECK(!memcmp(before,m,sizeof(*before)));
    free(before);return 0;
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

enum { VI_HANDLER=0x1080, VI_USER_SP=0x1800, VI_OBSERVED=0x1810, VI_COUNT=0x1812 };
typedef struct vi_witness {
    uint32_t loop_pc, enable_step;
} vi_witness;
static int make_vi_guest(uint16_t compare,int delivery,uint16_t user_sr,uint8_t **image,size_t *image_size,vi_witness *witness)
{
    uint8_t payload[0x300]={0};uint16_t words[128];size_t n=0;unsigned instructions=0,i;uint32_t loop_pc;
    /* The guest installs its own vector, starts the field and enters a stable user loop. */
    put_move_l(words,&n,VI_HANDLER,0x00000100);++instructions;
    put_move_w(words,&n,0xbeef,0x00e2);++instructions;
    put_move_w(words,&n,compare,0x004e);++instructions;
    put_move_w(words,&n,0xf800,0x0058);++instructions;
    put_move_l(words,&n,0x11000000,0x00f00020);++instructions;
    put_move_w(words,&n,delivery?1:0,0x00e0);++instructions;
    witness->enable_step=instructions+1;
    put_move_w(words,&n,0x0087,0x0028);++instructions;
    words[n++]=0x307c;words[n++]=(uint16_t)VI_USER_SP;++instructions; /* MOVEA.W #USP,A0 */
    words[n++]=0x4e60;++instructions; /* MOVE A0,USP */
    words[n++]=0x46fc;words[n++]=user_sr;++instructions; /* MOVE #user SR,SR */
    loop_pc=0x1000+(uint32_t)n*2;witness->loop_pc=loop_pc;
    words[n++]=0x3039;words[n++]=0x00f0;words[n++]=0x00e0; /* MOVE.W INT1,D0 */
    words[n++]=0x33c0;words[n++]=0x0000;words[n++]=(uint16_t)VI_OBSERVED; /* guest-visible pending witness */
    words[n++]=0x60f2; /* branch back over the 12-byte read/store pair */
    for(i=0;i<n;++i)put16(payload+2*i,words[i]);
    /* A one-word STOP object gives the time base a valid field at each rollover. */
    put64(payload+0x100,4);
    n=0;
    words[n++]=0x3039;words[n++]=0x00f0;words[n++]=0x00e0; /* MOVE.W INT1,D0 */
    words[n++]=0x33c0;words[n++]=0x0000;words[n++]=(uint16_t)VI_OBSERVED; /* MOVE.W D0,observed */
    words[n++]=0x3239;words[n++]=0x0000;words[n++]=(uint16_t)VI_COUNT; /* MOVE.W count,D1 */
    words[n++]=0x5241; /* ADDQ.W #1,D1 */
    words[n++]=0x33c1;words[n++]=0x0000;words[n++]=(uint16_t)VI_COUNT; /* MOVE.W D1,count */
    words[n++]=0x33fc;words[n++]=0x003f;words[n++]=0x00f0;words[n++]=0x0058; /* BG green */
    words[n++]=0x33fc;words[n++]=0x0101;words[n++]=0x00f0;words[n++]=0x00e0; /* ack VI, keep enabled */
    words[n++]=0x33fc;words[n++]=0x0000;words[n++]=0x00f0;words[n++]=0x00e2; /* INT2 write */
    words[n++]=0x4e73; /* RTE */
    for(i=0;i<n;++i)put16(payload+(VI_HANDLER-0x1000)+2*i,words[i]);
    return make_envelope(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM,sizeof(payload),payload,image,image_size);
}
static int read_word(jw_machine *m,uint32_t address,uint16_t *value)
{
    uint8_t bytes[2];size_t copied=0;
    if(jw_machine_read_ram(m,address,bytes,sizeof(bytes),&copied)!=JW_OK||copied!=sizeof(bytes))return 0;
    *value=(uint16_t)(((uint16_t)bytes[0]<<8)|bytes[1]);return 1;
}
typedef struct vi_capture {
    uint32_t admitted,completed,output_mask,compare_clock;
    uint32_t sample[2];
    uint64_t entries;
    uint16_t guest_count,guest_pending;
} vi_capture;
typedef enum vi_check_result { VI_CHECK_OK,VI_CHECK_EXECUTION,VI_CHECK_TIMING,VI_CHECK_PIXEL } vi_check_result;
static int load_vi_guest(jw_machine *m,uint16_t compare,int delivery,uint16_t user_sr,vi_witness *witness)
{
    uint8_t *image=NULL;size_t size=0;int result;
    result=make_vi_guest(compare,delivery,user_sr,&image,&size,witness);
    if(!result)return 0;
    result=jw_machine_load(m,image,size)==JW_OK;free(image);return result;
}
static int advance_vi_capture_to(jw_machine *m,uint64_t target,uint32_t chunk,vi_capture *capture)
{
    jw_input input={{0,0}};jw_advance_result r;
    while(m->state.total_steps<target) {
        uint64_t remaining=target-m->state.total_steps;
        uint32_t request=chunk && remaining>chunk ? chunk : (uint32_t)remaining;
        if(jw_machine_advance(m,request,&input,&r)!=JW_OK || !r.actual_steps || m->state.fault)return 0;
        /* Copy borrowed pixels before the next native call can replace them. */
        if(r.video.valid) {
            uint64_t field=r.video.field_index;
            if(field>1 || !r.video.pixels || r.video.width!=160 || r.video.height!=120 || r.video.stride_pixels!=160)return 0;
            capture->sample[field]=r.video.pixels[8*r.video.stride_pixels+64];
            capture->output_mask|=1u<<(uint32_t)field;
        }
    }
    return 1;
}
static int capture_vi_fields(jw_machine *m,const vi_witness *witness,uint16_t compare,uint32_t chunk,vi_capture *capture)
{
    jw_input input={{0,0}};jw_advance_result r;
    uint64_t expected_clock=(uint64_t)compare*80u;
    uint64_t before_compare=(uint64_t)witness->enable_step+expected_clock-2u;
    uint64_t compare_step=before_compare+1u,target=(uint64_t)witness->enable_step+38399u;
    if(!compare || m->state.total_steps || before_compare>=target)return 0;
    /* Bracket the transition in this exact guest run: pending must still be
     * clear on clock N-1, then become visible after clock N commits. */
    if(!advance_vi_capture_to(m,before_compare,chunk,capture) || m->state.total_steps!=before_compare ||
       m->devices.vi_pending || m->state.interrupt_entries || m->devices.tom_h!=79 || m->devices.tom_v!=(uint16_t)(compare-1))return 0;
    if(jw_machine_advance(m,1,&input,&r)!=JW_OK || r.actual_steps!=1 || m->state.total_steps!=compare_step ||
       !m->devices.vi_pending || m->devices.tom_h!=0 || m->devices.tom_v!=compare || m->state.interrupt_entries)return 0;
    /* Measure the enabled clock from the committed machine progress. Do not
     * copy this value from a separate timing run or from the expectation. */
    capture->compare_clock=(uint32_t)(m->state.total_steps-witness->enable_step+1u);
    if(!advance_vi_capture_to(m,target,chunk,capture))return 0;
    capture->entries=m->state.interrupt_entries;
    if(!read_word(m,VI_COUNT,&capture->guest_count)||!read_word(m,VI_OBSERVED,&capture->guest_pending))return 0;
    capture->completed=m->state.total_steps==target && m->state.video_fields==2 && capture->output_mask==3;
    return capture->completed!=0;
}
static vi_check_result check_vi_capture(const vi_capture *capture,uint32_t expected_clock,uint64_t expected_entries,
                                        uint16_t expected_count,uint32_t expected_pixel)
{
    if(!capture->admitted||!capture->completed||capture->output_mask!=3||capture->sample[0]!=0)return VI_CHECK_EXECUTION;
    if(capture->compare_clock!=expected_clock)return VI_CHECK_TIMING;
    if(capture->entries!=expected_entries||capture->guest_count!=expected_count)return VI_CHECK_EXECUTION;
    if(capture->sample[1]!=expected_pixel)return VI_CHECK_PIXEL;
    return VI_CHECK_OK;
}
static int measure_vi_boundary(jw_machine *m,uint16_t compare,int delivery,uint16_t user_sr,uint32_t *event_clock)
{
    jw_input input={{0,0}};jw_advance_result r;vi_witness witness;uint32_t enabled=1,expected=(uint32_t)compare*80u;
    uint64_t retired_before;
    CHECK(load_vi_guest(m,compare,delivery,user_sr,&witness));
    CHECK(jw_machine_advance(m,witness.enable_step-1,&input,&r)==JW_OK && m->state.total_steps==witness.enable_step-1);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.total_steps==witness.enable_step && m->state.video_mode==0x87);
    while(!m->devices.vi_pending && enabled<expected+1u) {
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1);
        ++enabled;
        if(enabled<expected)CHECK(!m->devices.vi_pending && !m->state.interrupt_entries);
    }
    CHECK(enabled==expected && m->devices.vi_pending && !m->state.interrupt_entries && m->devices.tom_h==0 && m->devices.tom_v==compare);
    *event_clock=enabled;
    retired_before=m->state.retired_instructions;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && m->state.total_steps==witness.enable_step+expected);
    if(delivery && ((user_sr>>8)&7)<2) {
        CHECK(r.interrupt_entries==1 && !r.retired_instructions && m->state.interrupt_entries==1 && m->state.pc==VI_HANDLER);
    } else {
        CHECK(!r.interrupt_entries && !m->state.interrupt_entries && m->devices.vi_pending);
        /* The guest's next loop iteration reads INT1 and records pending itself. */
        CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && r.actual_steps==2 && !m->state.interrupt_entries);
        { uint16_t observed=0;CHECK(read_word(m,VI_OBSERVED,&observed) && observed==1); }
    }
    CHECK(retired_before<=m->state.retired_instructions);
    return 0;
}
static int test_vi_rollover(jw_machine *m)
{
    jw_input input={{0,0}};jw_advance_result r;vi_witness witness;uint32_t enabled=1;
    CHECK(load_vi_guest(m,17,0,0,&witness));
    CHECK(jw_machine_advance(m,witness.enable_step,&input,&r)==JW_OK && m->state.total_steps==witness.enable_step);
    CHECK(jw_machine_advance(m,19198,&input,&r)==JW_OK && m->devices.tom_fields==0 && m->devices.tom_h==79 && m->devices.tom_v==239);
    enabled+=19198;
    CHECK(enabled==19199 && !m->devices.tom_fields && m->devices.vi_pending);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid && r.video.field_index==0 && m->devices.tom_fields==1 && m->devices.tom_h==0 && m->devices.tom_v==0);
    ++enabled;CHECK(enabled==19200);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && !r.video.valid && m->devices.tom_h==1 && m->devices.tom_v==0 && m->devices.tom_fields==1);
    ++enabled;CHECK(enabled==19201);
    return 0;
}
static int run_vi_fields_case(jw_machine *m,uint16_t compare,int delivery,uint32_t chunk,vi_capture *capture,vi_witness *witness)
{
    CHECK(load_vi_guest(m,compare,delivery,0,witness));
    capture->admitted=1;
    CHECK(capture_vi_fields(m,witness,compare,chunk,capture));
    return 0;
}
static int make_pit_vi_ack_guest(int vi_first,uint8_t **image,size_t *image_size)
{
    uint8_t payload[0x300]={0};uint16_t words[64];size_t n=0;unsigned i;
    put_move_w(words,&n,17,0x004e);
    put_move_w(words,&n,9,0x00e0);
    words[n++]=0x46fc;words[n++]=0x2200; /* supervisor IPL 2 masks both sources */
    put_move_w(words,&n,1359,0x0050); /* period 1360; this is one instruction before VMODE */
    put_move_w(words,&n,0x0087,0x0028);
    { size_t poll=n;
      words[n++]=0x3039;words[n++]=0x00f0;words[n++]=0x00e0; /* MOVE.W INT1,D0 */
      words[n++]=0x67f8; /* BEQ.S poll until a source is pending */
      words[n++]=0x33c0;words[n++]=0x0000;words[n++]=(uint16_t)VI_OBSERVED;
      put_move_w(words,&n,vi_first?0x0109:0x0809,0x00e0);
      words[n++]=0x3039;words[n++]=0x00f0;words[n++]=0x00e0;
      words[n++]=0x33c0;words[n++]=0x0000;words[n++]=(uint16_t)(VI_OBSERVED+2);
      put_move_w(words,&n,vi_first?0x0809:0x0109,0x00e0);
      words[n++]=0x3039;words[n++]=0x00f0;words[n++]=0x00e0;
      words[n++]=0x33c0;words[n++]=0x0000;words[n++]=(uint16_t)(VI_OBSERVED+4);
      words[n++]=0x33fc;words[n++]=0xcafe;words[n++]=0x0000;words[n++]=0x1816;
      if(n-poll>64)return 0;
    }
    for(i=0;i<n;++i)put16(payload+2*i,words[i]);
    put64(payload+0x100,4);
    return make_envelope(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM,sizeof(payload),payload,image,image_size);
}
static int test_vi_pit_ack(jw_machine *m,int vi_first)
{
    uint8_t *image=NULL;size_t size=0;jw_input input={{0,0}};jw_advance_result r;
    uint16_t first=0,after_first=0,after_both=0,marker=0;
    CHECK(make_pit_vi_ack_guest(vi_first,&image,&size) && jw_machine_load(m,image,size)==JW_OK);free(image);
    /* Four setup instructions precede VMODE; its enabled clock is one. */
    CHECK(jw_machine_advance(m,4,&input,&r)==JW_OK && m->state.total_steps==4 && !m->state.video_mode && m->state.tom.countdown==1360);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.total_steps==5 && m->devices.tom_h==1 && m->state.tom.countdown==1359);
    CHECK(jw_machine_advance(m,1358,&input,&r)==JW_OK && m->state.total_steps==1363 && m->devices.tom_h==79 && m->devices.tom_v==16 &&
          m->state.tom.countdown==1 && !m->state.tom.pending && !m->devices.vi_pending);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.total_steps==1364 && m->devices.tom_h==0 && m->devices.tom_v==17 &&
          m->state.tom.pending && m->devices.vi_pending && !m->state.interrupt_entries);
    CHECK(advance_work(m,3,&input,&r)==JW_OK && !m->state.interrupt_entries && m->state.d[0]==9);
    { jw_status status=advance_work(m,20,&input,&r);
      CHECK(status==JW_OK && read_word(m,VI_OBSERVED,&first) &&
          read_word(m,VI_OBSERVED+2,&after_first) && read_word(m,VI_OBSERVED+4,&after_both) && read_word(m,0x1816,&marker));
    }
    CHECK(first==9 && after_first==(vi_first?8:1) && after_both==0 && marker==0xcafe);
    CHECK(!m->state.tom.pending && !m->devices.vi_pending && m->state.tom.enabled && m->devices.vi_enabled && !m->state.interrupt_entries);
    return 0;
}
static int test_vi_ack_preserves_object(jw_machine *m)
{
    uint8_t *image=NULL;size_t size=0;jw_input input={{0,0}};jw_advance_result r;
    vi_witness witness;uint16_t observed=0;
    CHECK(make_vi_guest(17,0,0,&image,&size,&witness));
    CHECK(jw_machine_load(m,image,size)==JW_OK);free(image);
    /* Compose an already-pending object flag with the independently clocked VI
     * source to check that acknowledging VI leaves the existing object bit. */
    m->state.tom.object_pending=1;
    CHECK(jw_machine_advance(m,witness.enable_step+19199,&input,&r)==JW_OK && r.video.valid && r.video.field_index==0 &&
          m->devices.vi_pending && m->state.tom.object_pending && !m->state.interrupt_entries);
    /* Field rollover was a read instruction before the object flag committed;
     * complete the guest store, branch and next read/store pair. */
    CHECK(advance_work(m,4,&input,&r)==JW_OK && read_word(m,VI_OBSERVED,&observed) && observed==5);
    /* Execute the guest's selective VI acknowledgment. Object pending must stay. */
    m->state.pc=VI_HANDLER+34;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && !m->devices.vi_pending && m->state.tom.object_pending);
    m->state.pc=witness.loop_pc;
    CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && read_word(m,VI_OBSERVED,&observed) && observed==4 && m->state.tom.object_pending);
    return 0;
}
static int test_interrupt_register_refusals(void)
{
    jw_config tom_config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_config exception_config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    jw_machine *tom=NULL,*exceptions=NULL;size_t i;
    const uint16_t reserved_vi[]={0x33fc,0x0002,0x00f0,0x00e0};
    const uint16_t reserved_ack[]={0x33fc,0x0200,0x00f0,0x00e0};
    const uint16_t long_write[]={0x23fc,0x0000,0x0001,0x00f0,0x00e0};
    const uint16_t byte_write[]={0x13fc,0x0001,0x00f0,0x00e0};
    const uint16_t long_read[]={0x2039,0x00f0,0x00e0};
    const uint16_t int2_read[]={0x3039,0x00f0,0x00e2};
    const struct {const uint16_t *words;size_t count;} invalid[]={
        {reserved_vi,4},{reserved_ack,4},{long_write,5},{byte_write,4},{long_read,3},{int2_read,3}};
    const uint16_t old_vi[]={0x33fc,0x0001,0x00f0,0x00e0};
    const uint16_t old_ack[]={0x33fc,0x0100,0x00f0,0x00e0};
    const uint16_t *legacy[]={old_vi,old_ack};
    CHECK(jw_machine_create(&tom_config,&tom)==JW_OK && jw_machine_create(&exception_config,&exceptions)==JW_OK);
    for(i=0;i<sizeof(invalid)/sizeof(invalid[0]);++i) {
        CHECK(load_profile(tom,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM,invalid[i].words,invalid[i].count)==JW_OK);
        CHECK(!fault_is_atomic(tom));
    }
    for(i=0;i<sizeof(legacy)/sizeof(legacy[0]);++i) {
        CHECK(load_profile(exceptions,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS,legacy[i],4)==JW_OK);
        CHECK(!fault_is_atomic(exceptions));
    }
    jw_machine_destroy(tom);jw_machine_destroy(exceptions);return 0;
}
static int tom_vi_replays(void)
{
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *timing=NULL,*on17=NULL,*off17=NULL,*on37=NULL,*off37=NULL;
    uint32_t clock17=0,clock37=0;vi_witness on_witness,off_witness;
    vi_capture on={0},replay={0},off={0},on_late={0},off_late={0};
    uint8_t *on_image=NULL,*off_image=NULL;size_t on_size=0,off_size=0;unsigned i;
    CHECK(jw_machine_create(&config,&timing)==JW_OK && jw_machine_create(&config,&on17)==JW_OK &&
          jw_machine_create(&config,&off17)==JW_OK && jw_machine_create(&config,&on37)==JW_OK &&
          jw_machine_create(&config,&off37)==JW_OK);
    /* The arithmetic oracle is 80 enabled clocks per half-line. Sample both
     * sides of each compare and the next-step CPU boundary. */
    CHECK(!measure_vi_boundary(timing,17,1,0,&clock17) && clock17==1360);
    CHECK(!measure_vi_boundary(timing,17,0,0,&i) && i==1360);
    CHECK(!measure_vi_boundary(timing,17,1,0x0200,&i) && i==1360);
    CHECK(!measure_vi_boundary(timing,37,1,0,&clock37) && clock37==2960);
    CHECK(!test_vi_pit_ack(timing,1) && !test_vi_pit_ack(timing,0));
    CHECK(!test_vi_ack_preserves_object(timing) && !test_interrupt_register_refusals());
    CHECK(!test_vi_rollover(timing));

    /* Matched guests differ only in the one INT1 delivery-enable immediate. */
    CHECK(make_vi_guest(17,1,0,&on_image,&on_size,&on_witness));
    CHECK(make_vi_guest(17,0,0,&off_image,&off_size,&off_witness) && on_size==off_size);
    for(i=0;i<on_size;++i)if(i!=32+46 && i!=32+47)CHECK(on_image[i]==off_image[i]);
    CHECK(on_image[32+46]==0 && on_image[32+47]==1 && off_image[32+46]==0 && off_image[32+47]==0);
    free(on_image);free(off_image);

    CHECK(!run_vi_fields_case(on17,17,1,0,&on,&on_witness));
    CHECK(check_vi_capture(&on,1360,2,2,0x00fc00)==VI_CHECK_OK);
    /* Reset a used instance. The original guest in the preserved payload must
     * reinstall vector 64 and reproduce both fields using a different partition. */
    CHECK(jw_machine_reset(on17)==JW_OK && on17->state.total_steps==0 && !on17->devices.vi_enabled && !on17->devices.vi_pending);
    replay.admitted=1;
    CHECK(capture_vi_fields(on17,&on_witness,17,137,&replay));
    CHECK(check_vi_capture(&replay,1360,2,2,0x00fc00)==VI_CHECK_OK && replay.sample[0]==on.sample[0] && replay.sample[1]==on.sample[1]);
    CHECK(!run_vi_fields_case(off17,17,0,251,&off,&off_witness));
    CHECK(check_vi_capture(&off,1360,0,0,0xf80000)==VI_CHECK_OK && off.guest_pending==1);
    CHECK(!run_vi_fields_case(on37,37,1,4096,&on_late,&on_witness));
    CHECK(check_vi_capture(&on_late,2960,2,2,0x00fc00)==VI_CHECK_OK);
    CHECK(!run_vi_fields_case(off37,37,0,16384,&off_late,&off_witness));
    CHECK(check_vi_capture(&off_late,2960,0,0,0xf80000)==VI_CHECK_OK && off_late.guest_pending==1);
    /* The same passing capture must reject independently perturbed timing and
     * pixel expectations while admission, execution and output stay successful. */
    { vi_capture wrong=on;CHECK(wrong.admitted && wrong.completed && wrong.output_mask==3);
      CHECK(check_vi_capture(&wrong,1361,2,2,0x00fc00)==VI_CHECK_TIMING);
      CHECK(check_vi_capture(&wrong,1360,2,2,0x00fc01)==VI_CHECK_PIXEL); }
    jw_machine_destroy(timing);jw_machine_destroy(on17);jw_machine_destroy(off17);jw_machine_destroy(on37);jw_machine_destroy(off37);
    return 0;
}
static int tom_vi_entry(void)
{
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};jw_machine *m=NULL;
    uint8_t *image=NULL,frame[6],expected[6];size_t image_size=0,copied=0;vi_witness witness;
    jw_input input={{0,0}};jw_advance_result r;jw_state before;uint16_t value;unsigned i;
    CHECK(jw_machine_create(&config,&m)==JW_OK);
    CHECK(make_vi_guest(17,1,0,&image,&image_size,&witness));
    CHECK(jw_machine_load(m,image,image_size)==JW_OK);free(image);
    CHECK(witness.enable_step==7 && witness.loop_pc==0x1046);
    CHECK(jw_machine_advance(m,witness.enable_step-1,&input,&r)==JW_OK && m->state.total_steps==6 && !m->state.video_mode && !m->devices.tom_h);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.total_steps==7 && m->devices.tom_h==1 && m->devices.tom_v==0);
    CHECK(jw_machine_advance(m,1358,&input,&r)==JW_OK && m->state.total_steps==1365 && m->devices.tom_h==79 && m->devices.tom_v==16 && !m->devices.vi_pending && !m->state.interrupt_entries);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.total_steps==1366 && m->devices.tom_h==0 && m->devices.tom_v==17 && m->devices.vi_pending && !m->state.interrupt_entries);
    before=m->state;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && !r.retired_instructions && r.interrupt_entries==1 && m->state.total_steps==1367);
    CHECK(m->state.interrupt_entries==1 && m->state.pc==VI_HANDLER && m->state.sr==0x2204 && m->state.sp==0x1ffffa && m->state.inactive_sp==VI_USER_SP && !m->state.tom.priority_restored);
    CHECK(m->state.retired_instructions==before.retired_instructions && m->devices.vi_pending);
    put16(expected,4);put32(expected+2,witness.loop_pc);
    CHECK(jw_machine_read_ram(m,0x1ffffa,frame,sizeof(frame),&copied)==JW_OK && copied==sizeof(frame) && !memcmp(frame,expected,sizeof(frame)));
    /* Read the guest's pending value, record it, increment its marker and change BG. */
    for(i=0;i<6;++i)CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1);
    CHECK(m->state.pc==VI_HANDLER+34 && m->devices.vi_pending && !m->state.tom.priority_restored);
    CHECK(m->state.interrupt_entries==1 && (m->state.sr&0x2700)==0x2200);
    CHECK(read_word(m,VI_OBSERVED,&value) && value==1);
    CHECK(read_word(m,VI_COUNT,&value) && value==1);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && !m->devices.vi_pending && !m->state.tom.priority_restored);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.tom.priority_restored);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.sr==4 && m->state.pc==witness.loop_pc &&
          m->state.sp==VI_USER_SP && m->state.inactive_sp==0x200000 && m->state.interrupt_entries==1);
    CHECK(jw_machine_advance(m,19200-(uint32_t)(m->state.total_steps-witness.enable_step+1),&input,&r)==JW_OK &&
          r.video.valid && r.video.field_index==0 && r.video.pixels[8*r.video.stride_pixels+64]==0);
    CHECK(jw_machine_advance(m,19200,&input,&r)==JW_OK && r.video.valid && r.video.field_index==1 &&
          r.video.pixels[8*r.video.stride_pixels+64]==0x00fc00);
    CHECK(m->state.video_fields==2 && m->state.interrupt_entries==2 && read_word(m,VI_COUNT,&value) && value==2);
    jw_machine_destroy(m);
    return 0;
}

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
    CHECK(advance_work(m,19199,&input,&r)==JW_OK && m->devices.tom_h==0 && m->devices.tom_v==0 && m->devices.tom_fields==2);
    CHECK(m->state.video_fields==2 && r.video.valid && r.video.field_index==1);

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

    n=0;put_move_w(compare,&n,0x87,0x0028);compare[n++]=0x4e71;
    put_move_w(compare,&n,0x87,0x0028);compare[n++]=0x60fe;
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
    CHECK(advance_work(single,38400,&input,&r)==JW_OK);
    CHECK(jw_machine_advance(chunked,1,&input,&r)==JW_OK);
    { static const uint32_t parts[]={0,78,1,80,191,1,16384,21664};
      for(i=0;i<sizeof(parts)/sizeof(parts[0]);++i) CHECK(advance_work(chunked,parts[i],&input,&r)==JW_OK); }
    CHECK(single->devices.tom_h==chunked->devices.tom_h && single->devices.tom_v==chunked->devices.tom_v &&
          single->devices.tom_fields==chunked->devices.tom_fields && single->state.total_steps==chunked->state.total_steps);
    CHECK(single->devices.tom_fields==2 && single->devices.tom_h==0 && single->devices.tom_v==0);
    CHECK(jw_machine_reset(single)==JW_OK && !single->devices.vi_compare && !single->devices.tom_fields);
    install_stop_object(single);
    CHECK(advance_work(single,38400,&input,&r)==JW_OK && single->devices.tom_fields==2 && single->devices.tom_h==0 && single->devices.tom_v==0);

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
      CHECK(r.actual_steps==13 && m->devices.tom_h==13 && m->state.total_steps==13);
      CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && r.stop_reason==JW_STOP_BUDGET &&
            !r.audio.frames && m->devices.tom_h==14 && m->state.total_steps==14); }

    /* A refused staged MMIO write faults before committing its instruction or clock. */
    { jw_machine *before=malloc(sizeof(*before));jw_input fault_input={{JW_PAD_A,JW_PAD_B}};CHECK(before);
    for(i=0;i<13;++i) {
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
        if(i==10) { put_move_w(bad,&count,7,0x0028);addr=0x0028;val=0x87; }
        if(i==11) { put_move_w(bad,&count,7,0x0028);addr=0x002a;val=0xe040; }
        if(i==12) { addr=0x002c;val=0x0100; }
        if(i==7) { bad[count++]=0x23fc;bad[count++]=0;bad[count++]=1;bad[count++]=0x00f0;bad[count++]=0x0058; }
        else if(i!=9) put_move_w(bad,&count,val,addr);
        CHECK(load_profile(m,5,bad,count)==JW_OK);
        if(i==0 || i==8 || i==10 || i==11) CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->devices.tom_h==1);
        memcpy(before,m,sizeof(*before));
        CHECK(jw_machine_advance(m,1,&fault_input,&r)==JW_GUEST_FAULT && !r.actual_steps);
        before->state.fault=m->state.fault;before->state.fault_pc=m->state.fault_pc;
        before->state.fault_address=m->state.fault_address;before->state.fault_opcode=m->state.fault_opcode;
        before->state.fault_opcode_valid=m->state.fault_opcode_valid;
        CHECK(m->state.fault==JW_FAULT_ADDRESS && !memcmp(m,before,sizeof(*m)));
        memcpy(before,m,sizeof(*before));
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps && !memcmp(m,before,sizeof(*m)));
    }
    { static const uint16_t reads[][3]={{0x3039,0x00f0,0x004e},{0x3039,0x00f0,0x002a},
          {0x3039,0x00f0,0x002c},{0x3039,0x00f0,0x0058}};
      for(i=0;i<sizeof(reads)/sizeof(reads[0]);++i) {
          CHECK(load_profile(m,5,reads[i],3)==JW_OK);
          CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps &&
                m->state.fault==JW_FAULT_ADDRESS && !m->devices.tom_h && !m->devices.tom_v);
      }
    }
    free(before); }
    /* Enabled TOM work keeps a stopped guest progressing, with the existing hard request bound. */
    { uint16_t stopped[]={0x33fc,7,0x00f0,0x0028,0x4e72,0x2700};
      CHECK(load_profile(m,5,stopped,6)==JW_OK);
      CHECK(jw_machine_advance(m,2,&input,&r)==JW_OK && m->state.stopped && m->devices.tom_h==2);
      CHECK(advance_work(m,1000000,&input,&r)==JW_OK && m->state.total_steps==1000002);
      { jw_machine *before=malloc(sizeof(*before));jw_input rejected_input={{JW_PAD_A,JW_PAD_HASH}};CHECK(before);memcpy(before,m,sizeof(*before));
        CHECK(jw_machine_advance(m,1000001,&rejected_input,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps && !memcmp(m,before,sizeof(*m)));free(before); } }
    jw_machine_destroy(m);jw_machine_destroy(single);jw_machine_destroy(chunked);return 0;
}
static int tom_stop_fields(void)
{
    jw_config c={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *m=NULL;uint8_t *image=NULL,*clear_image=NULL;size_t size=0,clear_size=0;
    jw_input input={{0,0}};jw_advance_result r;
    CHECK(jw_machine_create(&c,&m)==JW_OK);
    CHECK(make_stop_guest(&image,&size,1,1));
    CHECK(jw_machine_load(m,image,size)==JW_OK);
    CHECK(jw_machine_advance(m,19202,&input,&r)==JW_OK && !r.video.valid &&
          r.actual_steps==19202 && m->devices.tom_fields==0 && m->devices.tom_h==79 && m->devices.tom_v==239);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && r.stop_reason==JW_STOP_OUTPUT);
    CHECK(r.video.valid && r.video.width==160 && r.video.height==120 && r.video.stride_pixels==160 &&
          r.video.format==JW_PIXELS_XRGB8888 && !r.video.interlaced && r.video.field_index==0);
    CHECK(r.video.pixels[8*160+64]==0 && r.video.pixels[0*160+64]==0 && r.video.pixels[8*160+0]==0);
    CHECK(r.video.pixels[8*160+16]==0x40e080 && r.video.pixels[8*160+31]==0x40e080 &&
          r.video.pixels[8*160+128]==0x40e080 && r.video.pixels[8*160+143]==0x40e080);
    CHECK(r.video.pixels[8*160+32]==0 && r.video.pixels[8*160+127]==0);
    CHECK(r.video.pixels[8*160+144]==0 && r.video.pixels[8*160+159]==0);
    CHECK(r.video.pixels[5*160+64]==0x40e080 && r.video.pixels[7*160+64]==0x40e080 &&
          r.video.pixels[112*160+64]==0x40e080 && r.video.pixels[114*160+64]==0x40e080);
    CHECK(r.video.pixels[4*160+64]==0 && r.video.pixels[115*160+64]==0 &&
          r.video.pixels[119*160+64]==0 && m->devices.tom_fill==0xf800);
    CHECK(advance_work(m,19200,&input,&r)==JW_OK && r.stop_reason==JW_STOP_OUTPUT &&
          r.actual_steps==19200 && r.video.valid && r.video.field_index==1 && m->state.video_fields==2);
    CHECK(r.video.pixels[8*160+64]==0xf80000 && r.video.pixels[8*160+16]==0x40e080 &&
          r.video.pixels[0*160+64]==0 && r.video.pixels[8*160+0]==0);

    /* Disable, select BGEN-clear mode and restart: the prior fill is retained. */
    put16(m->ram+0x1600,0x33fc);put16(m->ram+0x1602,0);put32(m->ram+0x1604,0xf00028);
    put16(m->ram+0x1608,0x33fc);put16(m->ram+0x160a,7);put32(m->ram+0x160c,0xf00028);
    put16(m->ram+0x1610,0x60fe);m->state.pc=0x1600;m->state.stopped=0;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.video_mode==0 && m->devices.tom_h==0);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && m->state.video_mode==7 && m->devices.tom_h==1);
    CHECK(advance_work(m,19199,&input,&r)==JW_OK && r.video.valid && r.video.field_index==2 &&
          r.video.pixels[8*160+64]==0xf80000 && m->devices.tom_fill==0xf800);
    CHECK(jw_machine_reset(m)==JW_OK && m->devices.tom_fill==0 && !m->devices.tom_bord1 && !m->devices.tom_bord2);

    CHECK(make_stop_guest(&clear_image,&clear_size,0,0));
    CHECK(jw_machine_load(m,clear_image,clear_size)==JW_OK && m->devices.tom_fill==0);
    CHECK(jw_machine_advance(m,19203,&input,&r)==JW_OK && !r.video.valid && m->devices.tom_fields==0);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid && r.video.field_index==0 &&
          r.video.pixels[8*160+64]==0 && m->devices.tom_fill==0);
    CHECK(advance_work(m,19200,&input,&r)==JW_OK && r.video.valid && r.video.field_index==1 &&
          r.video.pixels[8*160+64]==0 && m->devices.tom_fill==0);

    /* The repeated enabled mode retains its clock position. */
    free(image);free(clear_image);jw_machine_destroy(m);return 0;
}
static int tom_bitmap_capture(void)
{
    jw_config c={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};jw_machine *m=NULL;
    uint8_t *image=NULL;size_t size=0;jw_input input={{0,0}};jw_advance_result r;uint64_t header;
    CHECK(jw_machine_create(&c,&m)==JW_OK && make_bitmap_guest(&image,&size));
    CHECK(jw_machine_load(m,image,size)==JW_OK);
    CHECK(jw_machine_advance(m,19200,&input,&r)==JW_OK && !r.video.valid && m->devices.tom_fields==0);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && r.stop_reason==JW_STOP_OUTPUT &&
          r.video.valid && r.video.width==160 && r.video.height==120 && r.video.stride_pixels==160 &&
          r.video.format==JW_PIXELS_XRGB8888 && !r.video.interlaced && r.video.field_index==0);
    CHECK(r.video.pixels[0]==0xf80000 && r.video.pixels[159]==0x00fc00 &&
          r.video.pixels[119*160]==0x0000f8 && r.video.pixels[119*160+159]==0xf8fcf8);
    CHECK(r.video.pixels[10*160+10]==0xf80000 && r.video.pixels[20*160+20]==0x00fc00 &&
          r.video.pixels[30*160+30]==0x0000f8 && r.video.pixels[40*160+40]==0xf8fcf8 &&
          r.video.pixels[50*160+50]==0xa83478);
    header=(((uint64_t)m->ram[0x1100]<<56)|((uint64_t)m->ram[0x1101]<<48)|
            ((uint64_t)m->ram[0x1102]<<40)|((uint64_t)m->ram[0x1103]<<32)|
            ((uint64_t)m->ram[0x1104]<<24)|((uint64_t)m->ram[0x1105]<<16)|
            ((uint64_t)m->ram[0x1106]<<8)|m->ram[0x1107]);
    CHECK(((header>>43)*8)==0xa800 && ((header>>14)&0x3ff)==0);
    free(image);jw_machine_destroy(m);return 0;
}
static int tom_fault_case(jw_machine *m,const uint8_t *image,size_t size,uint32_t before_steps,int kind)
{
    jw_input input={{0,0}};jw_advance_result r;uint8_t descriptor[24];uint32_t *pixels;
    uint64_t header;uint32_t data;uint64_t steps_before;
    pixels=(uint32_t *)malloc(JW_MAX_FIELD_PIXELS*sizeof(*pixels));CHECK(pixels);
    CHECK(jw_machine_load(m,image,size)==JW_OK);
    CHECK(jw_machine_advance(m,before_steps,&input,&r)==JW_OK && !r.video.valid && m->devices.tom_fields==0);
    if(kind==0)put64(m->ram+0x1100,5);                /* invalid STOP type */
    if(kind==1)put64(m->ram+0x1100,UINT64_C(0x8000000000000004)); /* invalid STOP flags */
    if(kind==2)put64(m->ram+0x1108,UINT64_C(0x0000000280a0c001)); /* bad bitmap attributes */
    if(kind==3) {
        header=0;{unsigned i;for(i=0;i<8;++i)header=(header<<8)|m->ram[0x1100+i];}
        data=JW_ARENA_BYTES-160*120*2+8;
        header=(header&~(UINT64_C(0x1fffff)<<43))|((uint64_t)(data/8)<<43);
        put64(m->ram+0x1100,header);
    }
    memcpy(descriptor,m->ram+0x1100,sizeof(descriptor));
    memset(m->devices.pixels,0xa5,JW_MAX_FIELD_PIXELS*sizeof(*pixels));
    memcpy(pixels,m->devices.pixels,JW_MAX_FIELD_PIXELS*sizeof(*pixels));
    m->state.audio_mode=5;m->state.audio_divider=0;m->state.audio_phase=63;m->devices.audio_restart=0;
    steps_before=m->state.total_steps;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && r.actual_steps==1 && !r.video.valid &&
          !r.audio.valid && !r.audio.frames && m->state.fault==JW_FAULT_DEVICE);
    CHECK(m->state.total_steps==steps_before+1 && m->devices.tom_fields==1 && m->state.video_fields==0 &&
          m->devices.tom_h==0 && m->devices.tom_v==0 && m->state.audio_phase==63 && !m->state.audio_pairs);
    CHECK(!memcmp(descriptor,m->ram+0x1100,sizeof(descriptor)) &&
          !memcmp(pixels,m->devices.pixels,JW_MAX_FIELD_PIXELS*sizeof(*pixels)));
    steps_before=m->state.total_steps;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps &&
          m->state.total_steps==steps_before && !r.video.valid);
    free(pixels);return 0;
}
static int tom_render_boundaries(void)
{
    jw_config c={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};jw_machine *m=NULL;
    uint8_t *stop=NULL,*bitmap=NULL;size_t stop_size=0,bitmap_size=0;
    CHECK(jw_machine_create(&c,&m)==JW_OK && make_stop_guest(&stop,&stop_size,1,1) &&
          make_bitmap_guest(&bitmap,&bitmap_size));
    CHECK(!tom_fault_case(m,stop,stop_size,19202,0));
    CHECK(!tom_fault_case(m,stop,stop_size,19202,1));
    CHECK(!tom_fault_case(m,bitmap,bitmap_size,19200,2));
    CHECK(!tom_fault_case(m,bitmap,bitmap_size,19200,3));
    free(stop);free(bitmap);jw_machine_destroy(m);return 0;
}
int main(int argc,char **argv)
{
    jw_config c={JW_API_VERSION,1};jw_machine *m=NULL;int result;
    const uint16_t words[]={0x33fc,3,0x00f0,0x0050,0x33fc,1,0x00f0,0x0052,0x4e72,0x2700};
    jw_input input={{0,0}};jw_advance_result r;
    CHECK(jw_machine_create(&c,&m)==JW_OK);
    if(argc==3 && !strcmp(argv[1],"--emit-fixtures")) result=emit_tom_fixtures(argv[2]) ? 0 : 1;
    else if(argc==2 && !strcmp(argv[1],"--boundaries"))
        result=boundaries(m) || tom_contract() || tom_vi_entry() || tom_vi_replays() || tom_stop_fields() || tom_bitmap_capture() || tom_render_boundaries();
    else if(argc==2) result=generated(m,argv[1]);
    else { CHECK(load(m,words,10)==JW_OK); CHECK(jw_machine_advance(m,10,&input,&r)==JW_OK); result=0; }
    jw_machine_destroy(m);return result;
}
