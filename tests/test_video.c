#include "machine_internal.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) {fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;} } while(0)
void *jw_test_allocate(size_t n) {return calloc(1,n);}
static void put16(uint8_t *p,uint32_t n) {p[0]=(uint8_t)(n>>8);p[1]=(uint8_t)n;}
static void put32(uint8_t *p,uint32_t n) {put16(p,n>>16);put16(p+2,n);}
static uint64_t get64(const uint8_t *p) {uint64_t n=0;unsigned i;for(i=0;i<8;++i)n=(n<<8)|p[i];return n;}
static void set64(uint8_t *p,uint64_t n) {put32(p,(uint32_t)(n>>32));put32(p+4,(uint32_t)n);}
typedef struct code {uint8_t image[1024];size_t n;int failed;} code;
static void word(code *c,uint32_t n) {if(c->n>1022 || n>65535){c->failed=1;return;}put16(c->image+c->n,n);c->n+=2;}
static void longword(code *c,uint32_t n) {word(c,n>>16);word(c,n&65535);}
static void mw(code *c,uint32_t n,uint32_t addr) {word(c,0x33fc);word(c,n);longword(c,addr);}
static void ml(code *c,uint32_t n,uint32_t addr) {word(c,0x23fc);longword(c,n);longword(c,addr);}
static void wait_object(code *c)
{
    size_t loop=c->n;
    word(c,0x3039);longword(c,0xf000e0);word(c,0x0c40);word(c,4);
    word(c,0x6600);word(c,(uint32_t)(0x10000-(c->n-loop))&65535);
}
static void restore_header(code *c)
{ml(c,0x00112002,0x1100);ml(c,0x22008000,0x1104);}
static jw_status fixture_mode(jw_machine *m,int sequential)
{
    static const uint16_t palette[]={0xf800,0x003f,0x07c0,0xffff,0xf83f,0xffc0,0x07ff,0};
    code c={{0},32+0x200,0};unsigned i;
    memcpy(c.image,"JGD1",4);put16(c.image+4,1);put16(c.image+6,32);put32(c.image+8,1);
    put32(c.image+12,0x1000);put32(c.image+16,0x1200);put32(c.image+20,0x200000);
    for(i=0;i<8;++i)mw(&c,palette[i],0xf00402+2*i);
    ml(&c,0x00112002,0x1100);ml(&c,0x22008000,0x1104);ml(&c,0,0x1108);ml(&c,0x1004b002,0x110c);
    ml(&c,0,0x1110);ml(&c,12,0x1114);
    ml(&c,0x01020304,0x1120);ml(&c,0x05060708,0x1124);ml(&c,0x08070605,0x1128);ml(&c,0x04030201,0x112c);
    ml(&c,0x11000000,0xf00020);mw(&c,7,0xf00028);
    if(sequential==1) {
        wait_object(&c);mw(&c,0,0xf00028);restore_header(&c);mw(&c,0x07c0,0xf00402);mw(&c,0x400,0xf000e0);mw(&c,7,0xf00028);
        wait_object(&c);mw(&c,0,0xf00028);restore_header(&c);mw(&c,0x0201,0x1120);ml(&c,0x1004b004,0x110c);mw(&c,0x400,0xf000e0);mw(&c,7,0xf00028);
    }
    if(sequential==2) {
        wait_object(&c);mw(&c,0,0xf00028);restore_header(&c);ml(&c,0x1004b009,0x110c);mw(&c,0x400,0xf000e0);mw(&c,7,0xf00028);
    }
    word(&c,0x4e72);word(&c,0x2700);
    if(c.failed)return JW_LIMIT_EXCEEDED;
    put32(c.image+24,(uint32_t)c.n-32);
    return jw_machine_load(m,c.image,c.n);
}
static jw_status fixture(jw_machine *m) {return fixture_mode(m,0);}
static int next_field(jw_machine *m,jw_video *video,uint32_t *copy)
{
    unsigned i;jw_input input={{0,0}};jw_advance_result r;
    for(i=0;i<500;++i) {
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK);
        if(r.video.valid) {*video=r.video;memcpy(copy,r.video.pixels,32*sizeof(*copy));return 0;}
    }
    CHECK(0);return 1;
}
static int changed_fields(jw_machine *m)
{
    static const uint32_t moved[32]={0,0,0,0,0xff00,0xff,0xff,0xffffff,0xffff00,0xff00ff,0xffff,0,0,0,0,0,
        0,0,0,0,0,0xffff,0xff00ff,0xffff00,0xffffff,0xff,0xff00,0xff,0,0,0,0};
    uint32_t first[32],second[32],third[32];jw_video v;unsigned i;
    CHECK(fixture_mode(m,1)==JW_OK);
    CHECK(!next_field(m,&v,first) && v.field_index==0);
    CHECK(!next_field(m,&v,second) && v.field_index==1);
    for(i=0;i<32;++i) CHECK(second[i]==(i==2 || i==25 ? 0xff : first[i]));
    CHECK(!next_field(m,&v,third) && v.field_index==2 && !memcmp(third,moved,sizeof(moved)));
    CHECK(memcmp(third,first,sizeof(first)) && memcmp(second,first,sizeof(first)));
    return 0;
}
static int fields(jw_machine *m)
{
    static const uint32_t expected[32]={0,0,0xff0000,0x00ff00,0x0000ff,0xffffff,0xffff00,0xff00ff,0x00ffff,0,0,0,0,0,0,0,
        0,0,0,0x00ffff,0xff00ff,0xffff00,0xffffff,0x0000ff,0x00ff00,0xff0000,0,0,0,0,0,0};
    jw_input input={{0,0}};jw_advance_result r;jw_state s;
    CHECK(fixture(m)==JW_OK);
    CHECK(jw_machine_advance(m,20,&input,&r)==JW_OK && !r.video.valid);
    CHECK(jw_machine_inspect(m,&s)==JW_OK && s.video_phase==1 && s.video_olp==0x1100);
    CHECK(jw_machine_advance(m,62,&input,&r)==JW_OK && !r.video.valid);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && r.idle_ticks==1 && r.stop_reason==JW_STOP_BUDGET);
    CHECK(r.video.valid && r.video.width==16 && r.video.height==2 && r.video.stride_pixels==16 && r.video.format==JW_PIXELS_XRGB8888 && !r.video.interlaced && r.video.field_index==0);
    CHECK(r.video.pixels && !memcmp(r.video.pixels,expected,sizeof(expected)));
    CHECK(get64(m->ram+0x1100)==UINT64_C(0x0011300222000000));
    CHECK(jw_machine_inspect(m,&s)==JW_OK && s.video_fields==1 && s.tom.object_pending && !s.tom.object_enabled);
    CHECK(jw_machine_advance(m,64,&input,&r)==JW_OK && r.video.valid && r.video.field_index==1);
    {unsigned i;for(i=0;i<32;++i)CHECK(r.video.pixels[i]==0);}
    CHECK(!changed_fields(m));
    return 0;
}
static int boundaries(jw_machine *m)
{
    jw_input input={{0,0}};jw_advance_result r;uint8_t header[24];uint32_t pixels[32];
    CHECK(fixture(m)==JW_OK);
    CHECK(jw_machine_advance(m,82,&input,&r)==JW_OK && !r.video.valid);
    m->state.stopped=0;m->state.pc=0x1600;put16(m->ram+0x1600,0x4e71);
    set64(m->ram+0x1100,(UINT64_C(0x1ffff8)>>3)<<43|UINT64_C(0x222008000));
    memcpy(header,m->ram+0x1100,24);memcpy(pixels,m->devices.pixels,sizeof(pixels));
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && r.actual_steps==1 && !r.video.valid);
    CHECK(m->state.fault==JW_FAULT_DEVICE && m->state.virtual_ticks==83 && m->state.retired_instructions==22 && m->state.idle_ticks==61 && m->state.pc==0x1602);
    CHECK(!memcmp(header,m->ram+0x1100,24) && !memcmp(pixels,m->devices.pixels,sizeof(pixels)) && !m->state.video_fields);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps && !r.video.valid);
    CHECK(jw_machine_reset(m)==JW_OK && !m->state.fault && !m->state.video_mode && !m->state.video_fields && !m->state.tom.object_pending);
    return 0;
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
static int adversarial(jw_machine *m)
{
    jw_input input={{0,0}},bad={{UINT32_MAX,0}};jw_advance_result r;
    jw_config config={JW_API_VERSION,1};jw_machine *other=NULL;uint32_t saved[32],pixels[32];uint8_t header[24];unsigned v,i;
    const uint32_t *borrowed;
    for(v=0;v<18;++v) {
        uint64_t h=UINT64_C(0x0011200222008000),a=UINT64_C(0x1004b002);
        CHECK(fixture(m)==JW_OK && jw_machine_advance(m,83,&input,&r)==JW_OK && r.video.valid);
        CHECK(jw_machine_advance(m,63,&input,&r)==JW_OK);
        if(v==0)h|=1;
        if(v==1)h|=8;
        if(v==2)h=(h&~(UINT64_C(1023)<<14))|(UINT64_C(3)<<14);
        if(v==3)h^=UINT64_C(1)<<24;
        if(v==4)h=(h&~(UINT64_C(0x1fffff)<<43))|((UINT64_C(0x1ffff8)>>3)<<43);
        if(v==5)a^=UINT64_C(7)<<12;
        if(v==6)a^=UINT64_C(3)<<15;
        if(v==7)a&=~(UINT64_C(1023)<<18);
        if(v==8)a&=~(UINT64_C(1023)<<28);
        if(v==9)a|=UINT64_C(1)<<45;
        if(v==10)a|=UINT64_C(1)<<38;
        if(v==11)a|=UINT64_C(1)<<63;
        if(v==12)a=(a&~UINT64_C(4095))|9;
        set64(m->ram+0x1100,h);set64(m->ram+0x1108,a);
        if(v==13)set64(m->ram+0x1110,5);
        if(v==14)set64(m->ram+0x1110,28);
        if(v==15)m->state.video_olp=0x1108;
        if(v==16)m->state.video_olp=0x1ffff0;
        if(v==17)m->state.video_olp=0xfffffff0;
        memcpy(header,m->ram+0x1100,24);memcpy(pixels,m->devices.pixels,sizeof(pixels));
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && r.actual_steps==1 && !r.video.valid);
        CHECK(m->state.video_fields==1 && !memcmp(header,m->ram+0x1100,24) && !memcmp(pixels,m->devices.pixels,sizeof(pixels)));
    }
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,82,&input,&r)==JW_OK);
    set64(m->ram+0x1110,4);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid && !m->state.tom.object_pending);
    /* Last complete source phrase, one line, then consumed one-past pointer. */
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,82,&input,&r)==JW_OK);
    set64(m->ram+0x1100,((UINT64_C(0x1ffff8)>>3)<<43)|UINT64_C(0x222004000));
    memset(m->ram+0x1ffff8,1,8);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid);
    for(i=0;i<32;++i)CHECK(r.video.pixels[i]==(i>=2 && i<10 ? 0xff0000u : 0));
    CHECK((get64(m->ram+0x1100)>>43)*8==JW_ARENA_BYTES);
    CHECK(jw_machine_advance(m,64,&input,&r)==JW_OK && r.video.valid);
    for(i=0;i<32;++i)CHECK(!r.video.pixels[i]);
    /* MMIO widths/modes/timing and word-swapped OLP are checked precommit. */
    CHECK(fixture(m)==JW_OK);
    CHECK(guest_write(m,0xf00020,0x11000000,2,&r)==JW_GUEST_FAULT && !r.actual_steps && !m->state.video_olp);
    CHECK(fixture(m)==JW_OK && guest_write(m,0xf00020,0x1100,4,&r)==JW_GUEST_FAULT && !r.actual_steps);
    CHECK(fixture(m)==JW_OK && guest_write(m,0xf00020,0x11080000,4,&r)==JW_GUEST_FAULT && !r.actual_steps);
    {static const uint32_t addresses[]={0xf00028,0xf00038,0xf00002,0xf00401,0xf00800};
     for(i=0;i<5;++i) {CHECK(fixture(m)==JW_OK);CHECK(guest_write(m,addresses[i],8,2,&r)==JW_GUEST_FAULT && !r.actual_steps);}}
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,83,&input,&r)==JW_OK);
    CHECK(guest_write(m,0xf00020,0x11000000,4,&r)==JW_GUEST_FAULT && !r.actual_steps && m->state.video_fields==1);
    /* Mirrored CLUT and intermediate 5/6-bit replication through guest write. */
    CHECK(fixture(m)==JW_OK);
    CHECK(guest_write(m,0xf00602,0x8220,2,&r)==JW_OK && m->devices.palette[1]==0x8220);
    m->state.pc=0x1200+8; /* skip original index1 store, run remaining setup */
    CHECK(jw_machine_advance(m,82,&input,&r)==JW_OK && r.video.valid && r.video.pixels[2]==0x848242 && r.video.pixels[25]==0x848242);
    /* Fresh palette variant differs from the sequential blue-palette case. */
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,18,&input,&r)==JW_OK);
    CHECK(guest_write(m,0x1120,0x0201,2,&r)==JW_OK && guest_write(m,0x110c,0x1004b004,4,&r)==JW_OK);
    m->state.pc=0x12a4;m->state.stopped=0;
    CHECK(jw_machine_advance(m,65,&input,&r)==JW_OK && r.video.valid && r.video.pixels[4]==0xff00 && r.video.pixels[5]==0xff0000 && r.video.pixels[27]==0xff0000);
    for(v=0;v<=8;v+=8) {
        CHECK(fixture(m)==JW_OK && jw_machine_advance(m,82,&input,&r)==JW_OK);
        set64(m->ram+0x1108,UINT64_C(0x1004b000)|v);
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid && r.video.pixels[v]==0xff0000 && r.video.pixels[16+v+7]==0xff0000);
    }
    /* Independent pending sources and actual guest INT1 transactions. */
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,83,&input,&r)==JW_OK);
    m->state.tom.pending=1;
    CHECK(guest_write(m,0xf000e0,0x408,2,&r)==JW_OK && !m->state.tom.object_pending && m->state.tom.pending && m->state.tom.enabled && !m->state.tom.object_enabled);
    m->state.tom.object_pending=1;
    CHECK(guest_write(m,0xf000e0,0x804,2,&r)==JW_OK && m->state.tom.object_pending && !m->state.tom.pending && !m->state.tom.enabled && m->state.tom.object_enabled);
    put16(m->ram+0x1600,0x3039);put32(m->ram+0x1602,0xf000e0);m->state.pc=0x1600;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && (m->state.d[0]&12)==4);
    m->state.sr=0x2000;put32(m->ram+0x100,0x1200);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.interrupt_entries==1 && m->state.pc==0x1200);
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,83,&input,&r)==JW_OK);
    memcpy(saved,r.video.pixels,sizeof(saved));
    CHECK(guest_write(m,0xf00028,0,2,&r)==JW_OK && !r.video.valid);
    m->state.stopped=1;
    CHECK(jw_machine_advance(m,100,&input,&r)==JW_OK && !r.actual_steps && r.stop_reason==JW_STOP_WAITING && !r.video.valid && !memcmp(saved,m->devices.pixels,sizeof(saved)));
    /* Borrowed pixels survive other-instance work and this instance's no-ops. */
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,83,&input,&r)==JW_OK);
    borrowed=r.video.pixels;memcpy(saved,borrowed,sizeof(saved));
    CHECK(jw_machine_create(&config,&other)==JW_OK && fixture(other)==JW_OK);
    CHECK(jw_machine_advance(other,200,&input,&r)==JW_OK && !memcmp(borrowed,saved,sizeof(saved)));
    CHECK(jw_machine_reset(other)==JW_OK && !memcmp(borrowed,saved,sizeof(saved)));
    jw_machine_destroy(other);other=NULL;
    CHECK(jw_machine_advance(m,0,&input,&r)==JW_OK && !r.video.valid && !memcmp(borrowed,saved,sizeof(saved)));
    CHECK(jw_machine_advance(m,1,&bad,&r)==JW_INVALID_ARGUMENT && !r.video.valid && !memcmp(borrowed,saved,sizeof(saved)));
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS+1,&input,&r)==JW_LIMIT_EXCEEDED && !r.video.valid && !memcmp(borrowed,saved,sizeof(saved)));
    CHECK(jw_machine_load(m,NULL,0)==JW_INVALID_ARGUMENT && !memcmp(borrowed,saved,sizeof(saved)));
    /* Work partition changes no machine/field outcome. */
    CHECK(fixture(m)==JW_OK && jw_machine_create(&config,&other)==JW_OK && fixture(other)==JW_OK);
    CHECK(jw_machine_advance(m,147,&input,&r)==JW_OK && r.video.valid && r.video.field_index==1);
    for(i=0;i<147;++i)CHECK(jw_machine_advance(other,1,&input,&r)==JW_OK);
    CHECK(r.video.valid && r.video.field_index==1 && m->state.video_phase==other->state.video_phase && m->state.video_fields==other->state.video_fields && m->state.total_steps==other->state.total_steps && !memcmp(m->devices.pixels,other->devices.pixels,sizeof(saved)));
    jw_machine_destroy(other);
    /* Field-counter overflow reserves the entire request before work. */
    CHECK(fixture(m)==JW_OK && jw_machine_advance(m,82,&input,&r)==JW_OK);
    m->state.video_fields=UINT64_MAX-1;
    CHECK(jw_machine_advance(m,2,&input,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps && m->state.video_phase==63);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid && m->state.video_fields==UINT64_MAX);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps && !r.video.valid);
    CHECK(jw_machine_advance(m,0,&input,&r)==JW_OK && !r.actual_steps);
    /* Earlier complete output remains inspectable after a later event fault. */
    CHECK(fixture_mode(m,2)==JW_OK && jw_machine_advance(m,300,&input,&r)==JW_GUEST_FAULT);
    CHECK(m->state.fault==JW_FAULT_DEVICE && r.video.valid && r.video.field_index==0 && m->state.video_fields==1 && r.actual_steps>83);
    CHECK(jw_machine_reset(m)==JW_OK && !m->state.video_fields && !m->state.video_mode && !m->state.tom.object_pending);
    for(i=0;i<32;++i)CHECK(!m->devices.pixels[i]);
    for(i=0;i<256;++i)CHECK(!m->devices.palette[i]);
    return 0;
}
static const uint16_t direct_colors[]={0,0xf800,0x003f,0x07c0,0xffff,0x8220,0x0001};

static jw_status useful_fixture(jw_machine *m,int direct)
{
    static const uint16_t palette[]={0,0xf800,0x003f,0x07c0,0xf83f,0x07ff,0xffff,0x8220};
    uint32_t payload=0x5000+(direct ? 38400 : 19200);
    uint8_t *image=calloc(1,32+payload);code c={{0},32,0};unsigned x,y;
    if(!image)return JW_OUT_OF_MEMORY;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,2);
    put32(image+12,0x1000);put32(image+16,0x1200);put32(image+20,0x200000);put32(image+24,payload);
    set64(image+32+0x100,UINT64_C(0x00600002221e0000));
    set64(image+32+0x110,4);
    if(direct) {
        set64(image+32+0x108,UINT64_C(0x0000000280a0c000));
        for(y=0;y<120;++y)for(x=0;x<160;++x)
            put16(image+32+0x5000+2*(y*160+x),direct_colors[(x+3*y)%7]);
    } else {
        set64(image+32+0x108,UINT64_C(0x000100014050b000));
        for(y=0;y<120;++y)for(x=0;x<160;++x)image[32+0x5000+y*160+x]=(uint8_t)((x+y)%8);
        for(x=0;x<8;++x)mw(&c,palette[x],0xf00400+2*x);
    }
    ml(&c,0x11000000,0xf00020);mw(&c,7,0xf00028);word(&c,0x4e72);word(&c,0x2700);
    memcpy(image+32+0x200,c.image+32,c.n-32);
    {jw_status status=jw_machine_load(m,image,32+payload);free(image);return status;}
}
static int useful_video(int faults)
{
    static const uint32_t colors[]={0,0xff0000,0x00ff00,0x0000ff,0xffff00,0x00ffff,0xffffff,0x848242};
    jw_config c={JW_API_VERSION,2};jw_machine *m=NULL;jw_profile p;jw_input input={{0,0}};jw_advance_result r;
    uint32_t *pixels=malloc(19200*sizeof(*pixels));uint8_t list[24];unsigned x,y,v;
    CHECK(pixels && jw_machine_create(&c,&m)==JW_OK && useful_fixture(m,0)==JW_OK);
    CHECK(jw_machine_advance(m,1000,&input,&r)==JW_OK && r.stop_reason==JW_STOP_OUTPUT && r.actual_steps==73);
    CHECK(r.video.valid && r.video.width==160 && r.video.height==120 && r.video.stride_pixels==160 && !r.video.interlaced && r.video.field_index==0 && r.video.format==JW_PIXELS_XRGB8888);
    for(y=0;y<120;++y)for(x=0;x<160;++x)CHECK(r.video.pixels[y*160+x]==colors[(x+y)%8]);
    CHECK(get64(m->ram+0x1100)==UINT64_C(0x00ab000222000000));
    CHECK(jw_profile_query(2,&p)==JW_OK && p.max_video_width==160 && p.max_video_height==120 && p.allocation_bytes==sizeof(*m));
    CHECK(jw_profile_query(1,&p)==JW_OK && p.max_video_width==16 && p.max_video_height==2 && p.allocation_bytes==sizeof(*m));
    if(faults)for(v=0;v<174;++v){
        uint64_t h=UINT64_C(0x00600002221e0000),a=UINT64_C(0x000100014050b000),stop=4;
        uint64_t before_ticks=m->state.total_steps;uint32_t before_pc=m->state.pc;
        m->state.fault=JW_FAULT_NONE;m->state.video_phase=63;m->state.video_olp=0x1100;
        if(v<43)h^=UINT64_C(1)<<v;
        else if(v<107)a^=UINT64_C(1)<<(v-43);
        else if(v<171)stop^=UINT64_C(1)<<(v-107);
        else if(v==171)m->state.video_olp=0x1108;
        else if(v==172)m->state.video_olp=0x1ffff0;
        else h=(UINT64_C(0x1fb508)<<40)|UINT64_C(0x2221e0000);
        set64(m->ram+0x1100,h);set64(m->ram+0x1108,a);set64(m->ram+0x1110,stop);
        memcpy(pixels,m->devices.pixels,19200*sizeof(*pixels));memcpy(list,m->ram+0x1100,24);
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && r.actual_steps==1 && !r.video.valid && m->state.fault==JW_FAULT_DEVICE);
        CHECK(m->state.total_steps==before_ticks+1 && m->state.pc==before_pc && m->state.video_fields==1);
        CHECK(!memcmp(pixels,m->devices.pixels,19200*sizeof(*pixels)) && !memcmp(list,m->ram+0x1100,24));
    }
    /* The last full 19200-byte source extent is accepted, one phrase later is
     * refused above. A consumed HEIGHT0 is not a second profile-2 field. */
    CHECK(useful_fixture(m,0)==JW_OK && jw_machine_advance(m,72,&input,&r)==JW_OK);
    set64(m->ram+0x1100,(UINT64_C(0x1fb500)<<40)|UINT64_C(0x2221e0000));memset(m->ram+0x1fb500,1,19200);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid);
    for(x=0;x<19200;++x)CHECK(r.video.pixels[x]==0xff0000);
    CHECK((get64(m->ram+0x1100)>>43)*8==JW_ARENA_BYTES);
    jw_machine_destroy(m);free(pixels);return 0;
}

/* The 153600-byte source exceeds the payload limit, so the envelope holds
 * only the descriptor and code and the source is written to RAM after load. */
static jw_status direct320_fixture(jw_machine *m)
{
    uint8_t image[32+0x300]={0};code c={{0},32,0};unsigned x,y;jw_status status;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);
    put32(image+8,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240);
    put32(image+12,0x1000);put32(image+16,0x1200);put32(image+20,0x200000);put32(image+24,0x300);
    set64(image+32+0x100,UINT64_C(0x02000002223c0000));
    set64(image+32+0x108,UINT64_C(0x000000050140c000));
    set64(image+32+0x110,4);
    ml(&c,0x11000000,0xf00020);mw(&c,7,0xf00028);word(&c,0x4e72);word(&c,0x2700);
    memcpy(image+32+0x200,c.image+32,c.n-32);
    status=jw_machine_load(m,image,sizeof(image));
    if(status!=JW_OK)return status;
    for(y=0;y<240;++y)for(x=0;x<320;++x)
        put16(m->ram+0x20000+2*(y*320+x),direct_colors[(x+3*y)%7]);
    return JW_OK;
}

static int direct_video(int faults)
{
    static const uint32_t colors[]={0,0xf80000,0x00fc00,0x0000f8,0xf8fcf8,0x808040,0x000400};
    static const uint64_t bad_attrs[]={
        UINT64_C(0x0000000280a04000), /* Repeat the source phrase */
        UINT64_C(0x00000002809cc000), /* Short row stride */
        UINT64_C(0x0000800280a0c000), /* Transparency */
    };
    const uint64_t header=UINT64_C(0x00600002221e0000);
    const uint64_t attrs=UINT64_C(0x0000000280a0c000);
    const uint32_t last_source=0x1f6a00;
    jw_config c={JW_API_VERSION,2};jw_machine *m=NULL;
    jw_input input={{0,0}};jw_advance_result r;
    unsigned x,y,i;
    CHECK(jw_machine_create(&c,&m)==JW_OK && useful_fixture(m,1)==JW_OK);
    CHECK(jw_machine_advance(m,65,&input,&r)==JW_OK &&
          r.actual_steps==65 && r.stop_reason==JW_STOP_OUTPUT);
    CHECK(r.video.valid && r.video.width==160 && r.video.height==120 &&
          r.video.stride_pixels==160 && !r.video.interlaced &&
          r.video.field_index==0 && r.video.format==JW_PIXELS_XRGB8888);
    for(y=0;y<120;++y)for(x=0;x<160;++x)CHECK(r.video.pixels[y*160+x]==colors[(x+3*y)%7]);
    CHECK(get64(m->ram+0x1100)==UINT64_C(0x00f6000222000000));

    if(faults) {
        for(i=0;i<=sizeof(bad_attrs)/sizeof(bad_attrs[0]);++i) {
            const int out_of_bounds=i==sizeof(bad_attrs)/sizeof(bad_attrs[0]);
            const uint64_t attempted_header=out_of_bounds ?
                ((uint64_t)(last_source+8)<<40)|(header&UINT64_C(0x7ffffffffff)) : header;
            const uint64_t attempted_attrs=out_of_bounds ? attrs : bad_attrs[i];
            m->state.fault=JW_FAULT_NONE;
            m->state.video_phase=63;
            set64(m->ram+0x1100,attempted_header);
            set64(m->ram+0x1108,attempted_attrs);
            CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.video.valid &&
                  m->state.fault==JW_FAULT_DEVICE && m->state.video_fields==1);
            CHECK(get64(m->ram+0x1100)==attempted_header && get64(m->ram+0x1108)==attempted_attrs &&
                  get64(m->ram+0x1110)==4);
            for(y=0;y<120;++y)for(x=0;x<160;++x)
                CHECK(m->devices.pixels[y*160+x]==colors[(x+3*y)%7]);
        }
        CHECK(useful_fixture(m,1)==JW_OK && jw_machine_advance(m,64,&input,&r)==JW_OK);
        set64(m->ram+0x1100,((uint64_t)last_source<<40)|(header&UINT64_C(0x7ffffffffff)));
        put16(m->ram+last_source,0x003f);
        put16(m->ram+JW_ARENA_BYTES-2,0x07c0);
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid);
        CHECK(r.video.pixels[0]==0x00fc00 && r.video.pixels[19199]==0x0000f8);
        CHECK((get64(m->ram+0x1100)>>43)*8==JW_ARENA_BYTES);
    }
    jw_machine_destroy(m);
    return 0;
}

static int direct320_video(int faults)
{
    static const uint32_t colors[]={0,0xf80000,0x00fc00,0x0000f8,0xf8fcf8,0x808040,0x000400};
    jw_config c={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240};jw_machine *m=NULL;
    jw_input input={{0,0}};jw_advance_result r;
    unsigned x,y;
    CHECK(jw_machine_create(&c,&m)==JW_OK && direct320_fixture(m)==JW_OK);
    CHECK(jw_machine_advance(m,65,&input,&r)==JW_OK &&
          r.actual_steps==65 && r.stop_reason==JW_STOP_OUTPUT);
    CHECK(r.video.valid && r.video.width==320 && r.video.height==240 &&
          r.video.stride_pixels==320 && !r.video.interlaced &&
          r.video.field_index==0 && r.video.format==JW_PIXELS_XRGB8888);
    for(y=0;y<240;++y)for(x=0;x<320;++x)CHECK(r.video.pixels[y*320+x]==colors[(x+3*y)%7]);
    CHECK(get64(m->ram+0x1100)==UINT64_C(0x0458000222000000));

    if(faults) {
        const uint64_t header=UINT64_C(0x02000002223c0000);
        const uint64_t attrs=UINT64_C(0x000000050140c000);
        const uint64_t height_bits=UINT64_C(1023)<<14;
        const uint32_t last_source=0x1da800;
        /* Indices 0..170 flip one header, attribute or stop bit. */
        enum { flips=43+64+64, attempts=flips+10 };
        const size_t field_bytes=76800*sizeof(uint32_t);
        uint32_t *untouched=malloc(field_bytes);uint8_t list[32],tail[16];
        unsigned v;
        CHECK(untouched);
        /* No XRGB8888 output has a nonzero top byte, so any write shows. */
        memset(untouched,0xa5,field_bytes);
        for(v=0;v<attempts;++v) {
            uint64_t h=header,a=attrs,stop=4;
            uint32_t olp=0x1100;
            if(v<43)h^=UINT64_C(1)<<v;
            else if(v<107)a^=UINT64_C(1)<<(v-43);
            else if(v<flips)stop^=UINT64_C(1)<<(v-107);
            else switch(v-flips) {
            case 0: a=0;break;
            case 1: a=UINT64_C(0x000100014050b000);break; /* 160x120 indexed */
            case 2: a=UINT64_C(0x0000000280a0c000);break; /* 160x120 RGB16 */
            case 3: a=UINT64_C(0x00000005013cc000);break; /* Short row stride */
            case 4: a|=UINT64_C(1)<<47;break;             /* Transparency */
            case 5: h=(h&~height_bits)|(UINT64_C(120)<<14);break;
            case 6: h=(h&~height_bits)|(UINT64_C(241)<<14);break;
            case 7: olp=0x1108;break;
            case 8: olp=0x1ffff0;break;
            default: h=((uint64_t)(last_source+8)<<40)|(header&UINT64_C(0x7ffffffffff));break;
            }
            m->state.fault=JW_FAULT_NONE;m->state.video_phase=63;m->state.video_olp=olp;
            set64(m->ram+0x1100,h);set64(m->ram+0x1108,a);set64(m->ram+0x1110,stop);
            if(olp!=0x1100) {
                /* An otherwise valid list at the illegal address, so only
                 * the alignment and list extent checks can refuse it. The
                 * last phrase of the top case lies past RAM, in payload. */
                set64(m->ram+olp,(header&~(UINT64_C(0x7ffff)<<24))|((uint64_t)((olp+16)/8)<<24));
                set64(m->ram+olp+8,attrs);
                set64(olp+16<JW_ARENA_BYTES ? m->ram+olp+16 : m->payload,4);
            }
            memcpy(list,m->ram+0x1100,sizeof(list));
            memcpy(tail,m->ram+JW_ARENA_BYTES-sizeof(tail),sizeof(tail));
            memset(m->devices.pixels,0xa5,field_bytes);
            CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && r.actual_steps==1 &&
                  !r.video.valid && m->state.fault==JW_FAULT_DEVICE && m->state.video_fields==1);
            if(olp!=0x1100) CHECK(m->state.fault_address==olp);
            CHECK(!memcmp(untouched,m->devices.pixels,field_bytes));
            CHECK(!memcmp(list,m->ram+0x1100,sizeof(list)) &&
                  !memcmp(tail,m->ram+JW_ARENA_BYTES-sizeof(tail),sizeof(tail)));
        }
        free(untouched);

        /* The last full 153600-byte source extent is accepted. */
        CHECK(direct320_fixture(m)==JW_OK && jw_machine_advance(m,64,&input,&r)==JW_OK && !r.video.valid);
        set64(m->ram+0x1100,((uint64_t)last_source<<40)|(header&UINT64_C(0x7ffffffffff)));
        put16(m->ram+last_source,0x003f);
        put16(m->ram+JW_ARENA_BYTES-2,0x07c0);
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.video.valid);
        CHECK(r.video.pixels[0]==0x00fc00 && r.video.pixels[76799]==0x0000f8);
        CHECK((get64(m->ram+0x1100)>>43)*8==JW_ARENA_BYTES);
    }
    jw_machine_destroy(m);

    if(faults) {
        /* The 160x120 profile refuses the 320x240 shape. */
        jw_config smaller={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD};
        CHECK(jw_machine_create(&smaller,&m)==JW_OK && useful_fixture(m,1)==JW_OK);
        CHECK(jw_machine_advance(m,64,&input,&r)==JW_OK && !r.video.valid);
        set64(m->ram+0x1100,(UINT64_C(0x00600002221e0000)&~(UINT64_C(1023)<<14))|(UINT64_C(240)<<14));
        set64(m->ram+0x1108,UINT64_C(0x000000050140c000));
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.video.valid &&
              m->state.fault==JW_FAULT_DEVICE);
        /* With its own HEIGHT the header passes, so the 320x240 attribute
         * phrase alone is refused, at the attribute address. */
        CHECK(useful_fixture(m,1)==JW_OK && jw_machine_advance(m,64,&input,&r)==JW_OK && !r.video.valid);
        set64(m->ram+0x1108,UINT64_C(0x000000050140c000));
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.video.valid &&
              m->state.fault==JW_FAULT_DEVICE && m->state.fault_address==0x1108);
        jw_machine_destroy(m);
    }
    return 0;
}

/* Profile 6 offers no direct RGB16 phrase (rgb16_attrs is zero). A zero guest
 * attribute phrase must therefore be refused, not treated as the direct shape;
 * before the guard it rendered a valid 160x120 field. A nonzero phrase is
 * refused too, because profile 6 offers no phrase at all. */
static int raw_cartridge_video(void)
{
    const uint64_t header=(UINT64_C(0x5000)<<40)|UINT64_C(0x2221E0000);
    jw_config c={JW_API_VERSION,JW_PROFILE_RAW_CARTRIDGE};
    jw_machine *m=NULL;jw_advance_result r;uint32_t before[16];unsigned i;
    CHECK(jw_machine_create(&c,&m)==JW_OK && m!=NULL);
    for(i=0;i<16;++i)m->devices.pixels[i]=0x12345678u+i;
    memcpy(before,m->devices.pixels,sizeof(before));
    m->state.video_mode=7;m->state.video_phase=63;m->state.video_olp=0x1100;
    set64(m->ram+0x1100,header);
    set64(m->ram+0x1108,0);
    set64(m->ram+0x1110,4);
    memset(&r,0,sizeof(r));
    CHECK(jw_devices_tick(m,&r)==0);
    CHECK(m->state.fault==JW_FAULT_DEVICE && m->state.video_fields==0 && !r.video.valid);
    CHECK(!memcmp(before,m->devices.pixels,sizeof(before)));
    /* A nonzero phrase is refused too: no phrase is offered on profile 6. */
    m->state.fault=JW_FAULT_NONE;m->state.video_phase=63;
    set64(m->ram+0x1108,UINT64_C(0x0000000280a0c000));
    memset(&r,0,sizeof(r));
    CHECK(jw_devices_tick(m,&r)==0);
    CHECK(m->state.fault==JW_FAULT_DEVICE && m->state.video_fields==0 && !r.video.valid);
    jw_machine_destroy(m);
    return 0;
}

int main(int argc,char **argv)
{
    jw_config c={JW_API_VERSION,1};jw_machine *m=NULL;int result;
    CHECK(jw_machine_create(&c,&m)==JW_OK);
    if(argc==2 && !strcmp(argv[1],"--expect-wrong")) {
        uint32_t wrong_pixels[32]={0};jw_input input={{0,0}};jw_advance_result r;
        CHECK(fixture(m)==JW_OK && jw_machine_advance(m,83,&input,&r)==JW_OK && r.video.valid);
        CHECK(!memcmp(r.video.pixels,wrong_pixels,sizeof(wrong_pixels)));
    }
    result=argc==2 && !strcmp(argv[1],"boundaries") ?
        (boundaries(m) || adversarial(m) || useful_video(1) || direct_video(1) || direct320_video(1) || raw_cartridge_video()) :
        (fields(m) || useful_video(0) || direct_video(0) || direct320_video(0) || raw_cartridge_video());
    jw_machine_destroy(m);return result;
}
