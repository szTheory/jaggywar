#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if(!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); return 1; } } while(0)
static int read_image(const char *path,uint8_t *bytes,size_t *size)
{
    FILE *f=fopen(path,"rb");CHECK(f);*size=fread(bytes,1,512,f);
    CHECK(!ferror(f) && fclose(f)==0 && *size<512);return 0;
}
static int equal(const jw_state *a,const jw_state *b)
{
    return a->content==b->content && a->load_address==b->load_address && a->payload_bytes==b->payload_bytes &&
      a->entry_address==b->entry_address && a->initial_stack==b->initial_stack && a->pc==b->pc && a->sp==b->sp && a->sr==b->sr &&
      a->total_steps==b->total_steps && a->retired_instructions==b->retired_instructions &&
      a->interrupt_entries==b->interrupt_entries && a->idle_ticks==b->idle_ticks && a->virtual_ticks==b->virtual_ticks &&
      a->stopped==b->stopped && !memcmp(a->d,b->d,sizeof(a->d)) && !memcmp(a->pads,b->pads,sizeof(a->pads)) &&
      a->tom.pit0==b->tom.pit0 && a->tom.pit1==b->tom.pit1 && a->tom.period==b->tom.period &&
      a->tom.countdown==b->tom.countdown && a->tom.pending==b->tom.pending &&
      a->tom.enabled==b->tom.enabled && a->tom.priority_restored==b->tom.priority_restored &&
      a->fault==b->fault && a->fault_pc==b->fault_pc && a->fault_address==b->fault_address &&
      a->fault_opcode==b->fault_opcode && a->fault_opcode_valid==b->fault_opcode_valid &&
      a->fault_processor==b->fault_processor;
}
static int outcome(jw_machine *m,uint32_t marker,uint32_t idle,const jw_input *input,jw_state *state)
{
    uint8_t ram[8];size_t copied;
    CHECK(jw_machine_inspect(m,state)==JW_OK);
    CHECK(state->pc==0x1034 && state->sp==0x200000 && state->sr==0x2700 && state->stopped && !state->fault);
    CHECK(state->retired_instructions==12 && state->interrupt_entries==1 && state->idle_ticks==idle && state->total_steps==13+idle && state->virtual_ticks==13+idle);
    CHECK(state->tom.pit0==0 && !state->tom.pending && !state->tom.enabled && state->tom.priority_restored);
    CHECK(state->pads[0]==input->pads[0] && state->pads[1]==input->pads[1]);
    CHECK(jw_machine_read_ram(m,0x1800,ram,8,&copied)==JW_OK && copied==8);
    CHECK(ram[0]==0x12 && ram[1]==0x34 && ram[2]==0x56 && ram[3]==marker && !memcmp(ram+4,"\xc0\xde\0\x01",4));
    return 0;
}
int main(int argc,char **argv)
{
    jw_machine *a=NULL,*b=NULL; jw_config config={JW_API_VERSION,1};
    jw_input ia={{JW_PAD_A,JW_PAD_0}},ib={{JW_PAD_HASH,JW_PAD_LEFT}},bad={{UINT32_MAX,0}};
    jw_advance_result r; jw_state before,after,reference,final;
    uint8_t image[512],variant[512];size_t size,variant_size;unsigned i;
    if(argc==2 && !strcmp(argv[1],"--abort")) abort();
    if(argc==2 && !strcmp(argv[1],"--wait")) { volatile unsigned n=0;for(;;) ++n; }
    if(argc==5 && !strcmp(argv[1],"--variant")) {
        FILE *f;
        CHECK(!read_image(argv[2],image,&size) && size>70);
        if(!strcmp(argv[4],"masked")) {image[68]=0x27;image[69]=0;}
        else if(!strcmp(argv[4],"source")) {image[52]=image[53]=0;}
        else return 2;
        f=fopen(argv[3],"wb");CHECK(f && fwrite(image,1,size,f)==size && fclose(f)==0);return 0;
    }
    CHECK(argc==3);
    CHECK(!read_image(argv[1],image,&size) && !read_image(argv[2],variant,&variant_size));
    CHECK(jw_machine_create(&config,&a)==JW_OK && jw_machine_create(&config,&b)==JW_OK);
    CHECK(jw_machine_load(a,image,size)==JW_OK && jw_machine_load(b,variant,variant_size)==JW_OK);
    CHECK(jw_machine_advance(a,200,&ia,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING);
    CHECK(!outcome(a,0x78,7,&ia,&reference));
    CHECK(jw_machine_reset(a)==JW_OK);
    CHECK(jw_machine_inspect(a,&after)==JW_OK && after.pc==0x1000 && after.sr==0x2700 && !after.total_steps && !after.tom.pit0 && !after.tom.pending && !after.pads[0]);
    CHECK(jw_machine_advance(a,2,&ia,&r)==JW_OK && r.actual_steps==2);
    CHECK(jw_machine_advance(b,3,&ib,&r)==JW_OK && r.actual_steps==3);
    CHECK(jw_machine_advance(a,10,&ia,&r)==JW_OK && r.actual_steps==10);
    CHECK(jw_machine_inspect(a,&before)==JW_OK && before.tom.pending && !before.interrupt_entries && before.total_steps==12);
    CHECK(jw_machine_advance(b,7,&ib,&r)==JW_OK && r.actual_steps==7);
    CHECK(jw_machine_inspect(a,&after)==JW_OK && equal(&before,&after));
    CHECK(jw_machine_advance(a,1,&bad,&r)==JW_INVALID_ARGUMENT && !r.actual_steps);
    CHECK(jw_machine_advance(a,JW_MAX_WORK_STEPS+1,&ia,&r)==JW_LIMIT_EXCEEDED && !r.actual_steps);
    CHECK(jw_machine_advance(a,0,&ib,&r)==JW_OK && !r.actual_steps);
    CHECK(jw_machine_load(a,image,size-1)==JW_MALFORMED_CONTENT);
    CHECK(jw_machine_inspect(a,&after)==JW_OK && equal(&before,&after));
    CHECK(jw_machine_advance(b,200,&ib,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING);
    CHECK(!outcome(b,0x7a,11,&ib,&final));
    CHECK(jw_machine_reset(b)==JW_OK);
    for(i=0;i<24;++i) CHECK(jw_machine_advance(b,1,&ib,&r)==JW_OK && r.actual_steps==1);
    CHECK(jw_machine_advance(b,1,&ib,&r)==JW_OK && !r.actual_steps && r.stop_reason==JW_STOP_WAITING);
    CHECK(!outcome(b,0x7a,11,&ib,&after) && equal(&after,&final));
    variant[32]=variant[33]=0;
    CHECK(jw_machine_load(b,variant,variant_size)==JW_OK);
    CHECK(jw_machine_advance(b,1,&ib,&r)==JW_GUEST_FAULT && !r.actual_steps);
    CHECK(jw_machine_inspect(a,&after)==JW_OK && equal(&before,&after));
    CHECK(jw_machine_reset(b)==JW_OK);
    jw_machine_destroy(b);
    CHECK(jw_machine_advance(a,200,&ia,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING);
    CHECK(!outcome(a,0x78,7,&ia,&after) && equal(&reference,&after));
    jw_machine_destroy(a);return 0;
}
