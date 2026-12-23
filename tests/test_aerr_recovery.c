/* Public-API check of the authored profile-5 address-error recovery guest.
 * Every expected byte and word is an authored literal worked from the guest
 * source listing and MC68000UM Fig. 6-7, never from a run of the machine.
 *
 * The guest installs vector 3 only at 0x0C, seeds D2/D3 with sentinels, stores
 * 0xDEADBEEF at 0x1800, and performs the three-word MOVEM.L 1(A3),D2-D3 with
 * A3 = 0x1800, so the odd long read at 0x1801 is delivered as a 14-byte group-0
 * frame at initial_stack - 14. The handler logs the seven frame words, validates
 * them, logs a validation word, discards eight bytes and RTEs at the stacked PC.
 * The resume path logs a marker, a sentinel check and a memory check, never
 * touches SP, and stops.
 *
 * Guest listing (the .s file assembles to exactly these addresses):
 *   1000 vector-3 install   100a d2 sentinel   1010 d3 sentinel
 *   1016 store 0xdeadbeef   1020 a5=0x3000     1026 a3=0x1800
 *   102c move.w #0x2700,%sr 1030 MOVEM.L 1(A3),D2-D3 (IR address)
 *   1036 after_access, the stacked PC = IR + 6
 *   1072 stop #0x2700 (four bytes)   1076 h_aerr
 * The frame is 00 15 | 00 00 18 01 | 4c eb | 27 00 | 00 00 10 36: status 0x0015
 * (R/W bit 4 = 1, I/N bit 3 = 0, FC = 5, upper bits zero), access 0x1801,
 * IR 0x4CEB, SR 0x2700, stacked PC 0x1036. The twelve log words at 0x3000 are
 * the handler marker, the seven frame words, the validation word, the resume
 * marker, the sentinel check and the memory check.
 *
 * The v0.8 exceptions guest installs vectors 4-8, 10, 11 and 32-33 and never
 * vector 3, so the vector-slot map asserted here proves this row is distinct. */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
#define MISMATCH(...) do {fputs("JW_GUEST_SEMANTIC_MISMATCH: ",stderr);fprintf(stderr,__VA_ARGS__);fputc('\n',stderr);return 1;}while(0)

enum {LOG_ADDRESS=0x3000,LOG_WORDS=12,ENVELOPE_BYTES=300,STEPS=73,
      IR_ADDRESS=0x1030,AFTER_ACCESS=0x1036,HANDLER_ADDRESS=0x1076,FINAL_PC=0x1076};

/* The delivered 14-byte group-0 frame, in Fig. 6-7 memory order. */
static const uint8_t expected_frame[14]={
    0x00,0x15,             /* status word: R/W = 1, I/N = 0, FC = 5 */
    0x00,0x00,0x18,0x01,   /* access address 0x00001801 = base 0x1800 + 1 */
    0x4c,0xeb,             /* instruction register: the MOVEM opcode */
    0x27,0x00,             /* stacked SR 0x2700 */
    0x00,0x00,0x10,0x36    /* stacked PC: the after_access listing address */
};

/* The twelve logged 32-bit words, in the order the handler writes them. */
static const uint32_t expected_log[LOG_WORDS]={
    0x0000a001u, /* handler marker */
    0x00000015u, /* status word */
    0x00000000u, /* access address high */
    0x00001801u, /* access address low */
    0x00004cebu, /* instruction register */
    0x00002700u, /* stacked SR */
    0x00000000u, /* stacked PC high */
    0x00001036u, /* stacked PC low */
    0x00000001u, /* validation word: every frame field matched */
    0x00000002u, /* resume marker */
    0x00000003u, /* sentinel check: D2 and D3 unchanged */
    0x00000004u  /* memory check: the long at 0x1800 unchanged */
};

static uint32_t be32(const uint8_t *p)
{return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}

/* Runs to the stop in requests of at most chunk steps. */
static int run(jw_machine *m,uint32_t chunk,uint64_t *steps_out)
{
    jw_advance_result r;jw_input input={{0,0}};uint64_t steps=0;unsigned guard=0;
    do{
        CHECK(jw_machine_advance(m,chunk,&input,&r)==JW_OK);
        CHECK(r.stop_reason==JW_STOP_BUDGET || r.stop_reason==JW_STOP_WAITING);
        steps+=r.actual_steps;
        CHECK(++guard<10000000u);
    }while(r.stop_reason!=JW_STOP_WAITING);
    *steps_out=steps;
    return 0;
}

static int verify(jw_machine *m,int wrong)
{
    uint8_t frame[14],log[4*LOG_WORDS],slot[4],empty[0x78];
    size_t copied=0;jw_state s;unsigned i;
    uint32_t status,access,ir,pc,expected;
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    CHECK(s.fault==JW_FAULT_NONE && s.stopped && s.sp==s.initial_stack && s.sr==0x2700u);
    CHECK(s.pc==FINAL_PC && s.total_steps==STEPS && s.retired_instructions==STEPS);
    /* The 14-byte frame is ordinary RAM at initial_stack - 14 and survives the
     * handler's ADDQ.L #8,SP; RTE. Read exactly those bytes. */
    CHECK(jw_machine_read_ram(m,s.initial_stack-14u,frame,sizeof(frame),&copied)==JW_OK && copied==sizeof(frame));
    if(memcmp(frame,expected_frame,sizeof(frame)))MISMATCH("delivered frame bytes differ");
    /* PRM-fixed fields: status bits, access address, instruction register. */
    status=((uint32_t)frame[0]<<8)|frame[1];
    if(!(status&0x10u) || (status&0x08u) || (status&0x07u)!=5u || (status&0xffe0u))
        MISMATCH("status word %04x is not R/W=1 I/N=0 FC=5 upper-zero",(unsigned)status);
    access=be32(frame+2);
    if(access!=0x1801u)MISMATCH("access address %08x is not base 0x1800 + 1",(unsigned)access);
    ir=((uint32_t)frame[6]<<8)|frame[7];
    if(ir!=0x4cebu)MISMATCH("instruction register %04x is not 0x4ceb",(unsigned)ir);
    /* Stated policy: the stacked PC is the IR address plus six, exactly, and
     * inside the accepted [2,10] clamp but at neither endpoint. */
    pc=be32(frame+10);
    if(pc!=AFTER_ACCESS || pc<IR_ADDRESS || pc-IR_ADDRESS!=6u)
        MISMATCH("stacked PC %08x is not the after_access listing address",(unsigned)pc);
    if(pc-IR_ADDRESS<2u || pc-IR_ADDRESS>10u || pc-IR_ADDRESS==2u || pc-IR_ADDRESS==10u)
        MISMATCH("stacked PC offset %u is not the pinned interior +6",(unsigned)(pc-IR_ADDRESS));
    /* The twelve log words, in exact order. */
    CHECK(jw_machine_read_ram(m,LOG_ADDRESS,log,sizeof(log),&copied)==JW_OK && copied==sizeof(log));
    for(i=0;i<LOG_WORDS;++i){
        expected=expected_log[i];
        if(wrong && i==4)expected^=1u; /* planted-wrong: flip the expected IR word */
        if(be32(log+4u*i)!=expected)
            MISMATCH("log word %u is %08x, expected %08x",i,(unsigned)be32(log+4u*i),(unsigned)expected);
    }
    /* Distinctness from the v0.8 exceptions guest: only vector 3 is installed,
     * and every slot from 0x10 through 0x87 stays zero. */
    CHECK(jw_machine_read_ram(m,0x0c,slot,sizeof(slot),&copied)==JW_OK && copied==sizeof(slot));
    if(be32(slot)!=HANDLER_ADDRESS)MISMATCH("vector slot 0x0c holds %08x",(unsigned)be32(slot));
    CHECK(jw_machine_read_ram(m,0x10,empty,sizeof(empty),&copied)==JW_OK && copied==sizeof(empty));
    for(i=0;i<sizeof(empty);++i)if(empty[i])MISMATCH("vector slot region 0x10..0x87 is not zero at %u",i);
    /* The aborted access is neither completed nor retried: the sentinels and
     * the target long are intact. */
    if(s.d[2]!=0x11223344u || s.d[3]!=0x55667788u)MISMATCH("sentinels d2=%08x d3=%08x",(unsigned)s.d[2],(unsigned)s.d[3]);
    {
        uint8_t target[4];
        CHECK(jw_machine_read_ram(m,0x1800,target,sizeof(target),&copied)==JW_OK && copied==sizeof(target));
        if(be32(target)!=0xdeadbeefu)MISMATCH("target long at 0x1800 is %08x",(unsigned)be32(target));
    }
    return 0;
}

static int check(const char *path,int wrong)
{
    static uint8_t image[JW_MAX_CONTENT_BYTES+1];
    FILE *f=fopen(path,"rb");size_t size;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *m=NULL;uint64_t steps;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==ENVELOPE_BYTES);
    CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
    CHECK(!run(m,1000000,&steps));
    if(verify(m,wrong)){jw_machine_destroy(m);return 1;}
    jw_machine_destroy(m);
    return 0;
}

int main(int argc,char **argv)
{
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong"));
}
