/* Public-API check of the authored ADD/SUB memory-destination guest on profile
 * 4. Every expected value comes from the guest source listing and the MC68000
 * programmer's reference ADD/SUB rules, worked by hand and by plain arithmetic
 * over listing addresses, never from a run of the machine.
 *
 * The guest runs 42 cases in family order ADD.B, ADD.W, ADD.L, SUB.B, SUB.W,
 * SUB.L and mode order (An), (An)+, -(An), d16(An), d8(An,Xn), abs.W, abs.L.
 * Each case logs four 32-bit words at 0x3000: the case index, the captured SR,
 * the destination value read back at operand size after D3 is cleared, and A0
 * after the instruction. The log stride is 16 bytes, so 42 entries fill
 * 0x3000..0x329f and A5 finishes at 0x32a0. */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
#define MISMATCH(...) do {fputs("JW_GUEST_SEMANTIC_MISMATCH: ",stderr);fprintf(stderr,__VA_ARGS__);fputc('\n',stderr);return 1;}while(0)

/* ADD cases: 0x7f/0x7fff/0x7fffffff plus D0=1 gives N and V, X=C=0 (0x270a).
 * SUB cases: 1 minus D0=2 gives N, C and X, V=0 (0x2719). The value slot is
 * the read-back into a cleared D3, so byte and word results are zero-extended
 * and the long results keep all 32 bits. A0 is 0x1900 except where the
 * post-increment adds or the pre-decrement subtracts the operand size. */
static const uint32_t expected_log[] = {
    /* ADD.B D0,<ea>: destination 0x7f. */
    0,0x270a,0x00000080,0x1900,   /* (A0) */
    1,0x270a,0x00000080,0x1901,   /* (A0)+ */
    2,0x270a,0x00000080,0x18ff,   /* -(A0) */
    3,0x270a,0x00000080,0x1900,   /* 4(A0) */
    4,0x270a,0x00000080,0x1900,   /* 0(A0,D1.W) */
    5,0x270a,0x00000080,0x1900,   /* abs.W */
    6,0x270a,0x00000080,0x1900,   /* abs.L */
    /* ADD.W D0,<ea>: destination 0x7fff. */
    7,0x270a,0x00008000,0x1900,
    8,0x270a,0x00008000,0x1902,
    9,0x270a,0x00008000,0x18fe,
    10,0x270a,0x00008000,0x1900,
    11,0x270a,0x00008000,0x1900,
    12,0x270a,0x00008000,0x1900,
    13,0x270a,0x00008000,0x1900,
    /* ADD.L D0,<ea>: destination 0x7fffffff. */
    14,0x270a,0x80000000,0x1900,
    15,0x270a,0x80000000,0x1904,
    16,0x270a,0x80000000,0x18fc,
    17,0x270a,0x80000000,0x1900,
    18,0x270a,0x80000000,0x1900,
    19,0x270a,0x80000000,0x1900,
    20,0x270a,0x80000000,0x1900,
    /* SUB.B D0,<ea>: destination 1. */
    21,0x2719,0x000000ff,0x1900,
    22,0x2719,0x000000ff,0x1901,
    23,0x2719,0x000000ff,0x18ff,
    24,0x2719,0x000000ff,0x1900,
    25,0x2719,0x000000ff,0x1900,
    26,0x2719,0x000000ff,0x1900,
    27,0x2719,0x000000ff,0x1900,
    /* SUB.W D0,<ea>: destination 1. */
    28,0x2719,0x0000ffff,0x1900,
    29,0x2719,0x0000ffff,0x1902,
    30,0x2719,0x0000ffff,0x18fe,
    31,0x2719,0x0000ffff,0x1900,
    32,0x2719,0x0000ffff,0x1900,
    33,0x2719,0x0000ffff,0x1900,
    34,0x2719,0x0000ffff,0x1900,
    /* SUB.L D0,<ea>: destination 1. */
    35,0x2719,0xffffffff,0x1900,
    36,0x2719,0xffffffff,0x1904,
    37,0x2719,0xffffffff,0x18fc,
    38,0x2719,0xffffffff,0x1900,
    39,0x2719,0xffffffff,0x1900,
    40,0x2719,0xffffffff,0x1900,
    41,0x2719,0xffffffff,0x1900
};
enum {ENTRIES=42,ENTRY_WORDS=4,LOG_WORDS=ENTRIES*ENTRY_WORDS,LOG_ADDRESS=0x3000,
      LOG_BYTES=LOG_WORDS*4,ENVELOPE_BYTES=2064,FINAL_A5=LOG_ADDRESS+LOG_BYTES};

static uint32_t word_at(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}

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

/* A stopped machine with the whole log, the final log pointer and SR, and no
 * bytes past the last entry. A short, partial or faulted run fails here. */
static int verify(jw_machine *m,int wrong)
{
    uint8_t bytes[LOG_BYTES],gate[8];size_t copied=0,offset=0;jw_state s;unsigned i;
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    CHECK(s.fault==JW_FAULT_NONE && s.stopped);
    CHECK(s.a[5]==FINAL_A5 && s.sr==0x2700);
    /* The public read is bounded to 256 bytes, so the log is read in pieces. */
    while(offset<sizeof(bytes)){
        size_t piece=sizeof(bytes)-offset<256?sizeof(bytes)-offset:256;
        CHECK(jw_machine_read_ram(m,LOG_ADDRESS+(uint32_t)offset,bytes+offset,piece,&copied)==JW_OK && copied==piece);
        offset+=piece;
    }
    for(i=0;i<LOG_WORDS;++i){
        uint32_t expected=expected_log[i],actual=word_at(bytes+4*i);
        if(wrong && i==2)expected^=1;
        if(actual!=expected)MISMATCH("log word %u is %08x, expected %08x",i,(unsigned)actual,(unsigned)expected);
    }
    CHECK(jw_machine_read_ram(m,FINAL_A5,gate,sizeof(gate),&copied)==JW_OK && copied==sizeof(gate));
    for(i=0;i<sizeof(gate);++i)if(gate[i])MISMATCH("log continues past its last entry");
    return 0;
}

/* Every public field of two states, and the RAM windows the guest touches. */
static int same_state(jw_machine *a,jw_machine *b)
{
    jw_state x,y;unsigned i,w;
    static const uint32_t windows[]={0x1000,0x18f0,0x1a00,0x3000};
    CHECK(jw_machine_inspect(a,&x)==JW_OK && jw_machine_inspect(b,&y)==JW_OK);
    CHECK(x.pc==y.pc && x.sp==y.sp && x.inactive_sp==y.inactive_sp && x.sr==y.sr && x.stopped==y.stopped);
    CHECK(x.total_steps==y.total_steps && x.retired_instructions==y.retired_instructions);
    CHECK(x.interrupt_entries==y.interrupt_entries && x.fault==y.fault && x.fault_pc==y.fault_pc);
    CHECK(x.fault_address==y.fault_address && x.fault_opcode==y.fault_opcode && x.fault_opcode_valid==y.fault_opcode_valid);
    CHECK(!memcmp(x.d,y.d,sizeof(x.d)) && !memcmp(x.a,y.a,sizeof(x.a)) && !memcmp(x.pads,y.pads,sizeof(x.pads)));
    CHECK(x.video_fields==y.video_fields && x.audio_pairs==y.audio_pairs && x.tom.pit0==y.tom.pit0);
    for(w=0;w<sizeof(windows)/sizeof(windows[0]);++w){
        uint8_t p[256],q[256];size_t n=0,k=0;
        CHECK(jw_machine_read_ram(a,windows[w],p,sizeof(p),&n)==JW_OK && jw_machine_read_ram(b,windows[w],q,sizeof(q),&k)==JW_OK);
        CHECK(n==sizeof(p) && k==sizeof(q));
        for(i=0;i<sizeof(p);++i)if(p[i]!=q[i])MISMATCH("ram window %x differs at %u",(unsigned)windows[w],i);
    }
    return 0;
}

static int check(const char *path,int wrong)
{
    static const uint32_t chunks[]={1,17,257,1000000};
    static uint8_t image[JW_MAX_CONTENT_BYTES+1];
    FILE *f=fopen(path,"rb");size_t size;unsigned i;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    jw_machine *m=NULL,*whole=NULL;uint64_t steps;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==ENVELOPE_BYTES);
    CHECK(jw_machine_create(&config,&whole)==JW_OK && jw_machine_load(whole,image,size)==JW_OK);
    CHECK(!run(whole,1000000,&steps));
    if(verify(whole,wrong)){jw_machine_destroy(whole);return 1;}
    for(i=0;i<sizeof(chunks)/sizeof(chunks[0]);++i){
        m=NULL;
        CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
        CHECK(!run(m,chunks[i],&steps));
        if(verify(m,0) || same_state(m,whole)){jw_machine_destroy(m);jw_machine_destroy(whole);return 1;}
        if(chunks[i]==17){
            /* A reset replays the same run and ends in the same state. */
            CHECK(jw_machine_reset(m)==JW_OK && !run(m,257,&steps));
            if(verify(m,0) || same_state(m,whole)){jw_machine_destroy(m);jw_machine_destroy(whole);return 1;}
        }
        jw_machine_destroy(m);
    }
    jw_machine_destroy(whole);
    return 0;
}

int main(int argc,char **argv)
{
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong"));
}
