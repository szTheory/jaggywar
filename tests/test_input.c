#include "jaggywar/jaggywar.h"
#include "machine_internal.h"
#include "machine_compare.h"
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1; } } while(0)
void *jw_test_allocate(size_t n) {return calloc(1,n);}
static void put16(uint8_t *p,uint32_t n) {p[0]=(uint8_t)(n>>8);p[1]=(uint8_t)n;}
static void put32(uint8_t *p,uint32_t n) {put16(p,n>>16);put16(p+2,n);}
static jw_status program(jw_machine *m)
{
    const uint16_t words[]={0x33fc,0x807e,0x00f1,0x4000,0x3039,0x00f1,0x4002,0x23c0,0,0x1800,0x4e72,0x2700};
    uint8_t image[56]={0};size_t i;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,1);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);put32(image+24,24);
    for(i=0;i<12;++i) put16(image+32+2*i,words[i]);
    return jw_machine_load(m,image,sizeof(image));
}
static jw_status scan_program(jw_machine *m,uint32_t control)
{
    uint16_t words[]={0x33fc,0,0x00f1,0x4000,0x3039,0x00f1,0x4000,0x3239,0x00f1,0x4002,
        0x23c0,0,0x1800,0x23c1,0,0x1804,0x4e72,0x2700};
    uint8_t image[68]={0};size_t i;
    words[1]=(uint16_t)control;
    memcpy(image,"JGD1",4);put16(image+4,1);put16(image+6,32);put32(image+8,1);
    put32(image+12,0x1000);put32(image+16,0x1000);put32(image+20,0x200000);put32(image+24,36);
    for(i=0;i<18;++i) put16(image+32+2*i,words[i]);
    return jw_machine_load(m,image,sizeof(image));
}
static int scans(jw_machine *m)
{
    static const struct {uint32_t key,row,joy,buttons;} oracle[]={
        {JW_PAD_UP,0,0x100,0},{JW_PAD_DOWN,0,0x200,0},{JW_PAD_LEFT,0,0x400,0},{JW_PAD_RIGHT,0,0x800,0},
        {JW_PAD_A,0,0,2},{JW_PAD_B,1,0,2},{JW_PAD_C,2,0,2},{JW_PAD_OPTION,3,0,2},{JW_PAD_PAUSE,0,0,1},
        {JW_PAD_0,2,0x100,0},{JW_PAD_1,1,0x800,0},{JW_PAD_2,2,0x800,0},{JW_PAD_3,3,0x800,0},
        {JW_PAD_4,1,0x400,0},{JW_PAD_5,2,0x400,0},{JW_PAD_6,3,0x400,0},{JW_PAD_7,1,0x200,0},
        {JW_PAD_8,2,0x200,0},{JW_PAD_9,3,0x200,0},{JW_PAD_STAR,1,0x100,0},{JW_PAD_HASH,3,0x100,0}};
    static const uint32_t control[]={0x807e,0x80bd,0x80db,0x80e7};
    jw_input input={{0,0}};jw_advance_result r;jw_state s;
    unsigned port,row;size_t key;
    for(port=0;port<2;++port) for(key=0;key<21;++key) for(row=0;row<4;++row) {
        uint32_t joy=0xff00,buttons=15; input.pads[0]=input.pads[1]=0;input.pads[port]=oracle[key].key;
        if(row==oracle[key].row) {joy&=~(oracle[key].joy<<(port*4));buttons&=~(oracle[key].buttons<<(port*2));}
        CHECK(scan_program(m,control[row])==JW_OK);
        CHECK(jw_machine_advance(m,20,&input,&r)==JW_OK && r.actual_steps==6 && r.stop_reason==JW_STOP_WAITING);
        CHECK(jw_machine_inspect(m,&s)==JW_OK && (s.d[0]&0xff00)==joy && (s.d[1]&15)==buttons && (s.d[1]&16));
    }
    input.pads[0]=input.pads[1]=JW_PAD_MASK;
    CHECK(scan_program(m,0x007e)==JW_OK && jw_machine_advance(m,20,&input,&r)==JW_OK);
    CHECK((m->state.d[0]&0xff00)==0xff00 && (m->state.d[1]&15)==15);
    CHECK(scan_program(m,0x80ff)==JW_OK && jw_machine_advance(m,20,&input,&r)==JW_OK);
    CHECK((m->state.d[0]&0xff00)==0xff00 && (m->state.d[1]&15)==15);
    CHECK(scan_program(m,0x8000)==JW_OK && jw_machine_advance(m,20,&input,&r)==JW_OK);
    CHECK((m->state.d[0]&0xff00)==0 && (m->state.d[1]&15)==0);
    input.pads[0]=JW_PAD_UP|JW_PAD_DOWN|JW_PAD_LEFT|JW_PAD_RIGHT;input.pads[1]=0;
    CHECK(scan_program(m,0x807e)==JW_OK && jw_machine_advance(m,20,&input,&r)==JW_OK);
    CHECK((m->state.d[0]&0xff00)==0xf000 && (m->state.d[1]&15)==15);
    return 0;
}
static int boundaries(jw_machine *m)
{
    jw_config c={JW_API_VERSION,1};jw_machine *other=NULL,*before=malloc(sizeof(*before));
    jw_input a={{JW_PAD_A,0}},b={{JW_PAD_B,JW_PAD_HASH}},bad={{UINT32_MAX,0}};
    jw_advance_result r;uint32_t stored_pc;size_t i;
    const uint32_t invalid_control[]={0x827e,0x407e,0xffff};
    CHECK(before && jw_machine_create(&c,&other)==JW_OK);
    CHECK(scan_program(m,0x807e)==JW_OK && jw_machine_advance(m,1,&a,&r)==JW_OK);
    memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,0,&b,&r)==JW_OK && !r.actual_steps && same_machine(m,before));
    CHECK(jw_machine_advance(m,JW_MAX_WORK_STEPS+1,&b,&r)==JW_LIMIT_EXCEEDED && same_machine(m,before));
    CHECK(jw_machine_advance(m,1,&bad,&r)==JW_INVALID_ARGUMENT && same_machine(m,before));
    stored_pc=m->state.pc;
    put16(m->ram+stored_pc,0); /* unsupported opcode after successful row write */
    memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,1,&b,&r)==JW_GUEST_FAULT && !r.actual_steps);
    before->state.fault=m->state.fault;before->state.fault_pc=m->state.fault_pc;
    before->state.fault_address=m->state.fault_address;before->state.fault_opcode=m->state.fault_opcode;
    before->state.fault_opcode_valid=m->state.fault_opcode_valid;
    CHECK(same_machine(m,before));
    /* Unsupported write-only read faults without committing candidate input. */
    CHECK(scan_program(m,0x807e)==JW_OK && jw_machine_advance(m,1,&a,&r)==JW_OK);
    put32(m->ram+m->state.pc+2,0xf00050);memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,1,&b,&r)==JW_GUEST_FAULT && !r.actual_steps);
    CHECK(m->state.pc==before->state.pc && m->state.pads[0]==JW_PAD_A && m->devices.joystick==0x807e && !memcmp(m->ram,before->ram,JW_ARENA_BYTES));
    for(i=0;i<3;++i) {
        CHECK(scan_program(m,invalid_control[i])==JW_OK);
        CHECK(jw_machine_advance(m,1,&a,&r)==JW_GUEST_FAULT && !r.actual_steps && !m->devices.joystick && !m->state.pads[0]);
    }
    CHECK(scan_program(m,0x807e)==JW_OK);
    put16(m->ram+0x1000,0x23fc); /* long MMIO: invalid complete transaction */
    put32(m->ram+0x1002,0x807e);put32(m->ram+0x1006,0xf14000);
    CHECK(jw_machine_advance(m,1,&a,&r)==JW_GUEST_FAULT && !r.actual_steps && !m->devices.joystick);
    CHECK(scan_program(m,0x807e)==JW_OK);put32(m->ram+0x1004,0xf14002);
    CHECK(jw_machine_advance(m,1,&a,&r)==JW_GUEST_FAULT && !r.actual_steps && !m->devices.joystick);
    CHECK(jw_machine_reset(m)==JW_OK && !m->devices.joystick && !m->state.pads[0] && !m->state.fault);
    /* A real accepted IRQ and a stopped timer idle tick both commit input. */
    m->state.sr=0x2000;m->state.tom.pending=m->state.tom.enabled=1;put32(m->ram+0x100,0x1000);
    CHECK(jw_machine_advance(m,1,&a,&r)==JW_OK && r.interrupt_entries==1 && m->state.pads[0]==JW_PAD_A);
    m->state.tom.enabled=0;m->state.tom.pit0=3;m->state.tom.period=m->state.tom.countdown=4;m->state.stopped=1;
    CHECK(jw_machine_advance(m,1,&b,&r)==JW_OK && r.idle_ticks==1 && m->state.pads[0]==JW_PAD_B && m->state.pads[1]==JW_PAD_HASH);
    CHECK(scan_program(m,0x807e)==JW_OK && scan_program(other,0x80bd)==JW_OK);
    CHECK(jw_machine_advance(other,1,&b,&r)==JW_OK);memcpy(before,other,sizeof(*before));
    CHECK(jw_machine_advance(m,2,&a,&r)==JW_OK && same_machine(other,before));
    CHECK(jw_machine_reset(m)==JW_OK && same_machine(other,before));
    CHECK(jw_machine_load(m,NULL,0)==JW_INVALID_ARGUMENT && same_machine(other,before));
    CHECK(jw_machine_advance(other,2,&b,&r)==JW_OK && (other->state.d[1]&2)==0 && other->devices.joystick==0x80bd);
    jw_machine_destroy(other);
    CHECK(jw_machine_create(&c,&other)==JW_OK);memcpy(before,other,sizeof(*before));
    CHECK(jw_machine_advance(other,1,&a,&r)==JW_NOT_READY && same_machine(other,before));
    jw_machine_destroy(other);free(before);return 0;
}
int main(void)
{
    jw_config c={JW_API_VERSION,1};jw_machine *m=NULL;jw_input input={{0,0}};jw_advance_result r;jw_state state;
    uint8_t ram[4];size_t copied;jw_profile profile;
    CHECK(jw_machine_create(&c,&m)==JW_OK && program(m)==JW_OK);
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK);
    input.pads[0]=JW_PAD_A;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK);
    CHECK(jw_machine_inspect(m,&state)==JW_OK && (state.d[0]&15)==13 && state.pads[0]==JW_PAD_A);
    input.pads[0]=JW_PAD_B;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK);
    CHECK(jw_machine_read_ram(m,0x1800,ram,4,&copied)==JW_OK && copied==4 && (ram[3]&15)==13);
    CHECK(jw_machine_inspect(m,&state)==JW_OK && state.pads[0]==JW_PAD_B);
    CHECK(jw_profile_query(1,&profile)==JW_OK && profile.input_available);
    CHECK(!scans(m) && !boundaries(m));
    jw_machine_destroy(m);return 0;
}
