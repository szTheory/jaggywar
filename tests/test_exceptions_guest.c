/* Public-API check of the authored exception guest on profile 4. Every expected
 * value comes from the guest source listing and the MC68000 programmer's
 * reference rules, worked by hand, never from a run of the machine. */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
#define MISMATCH(...) do {fputs("JW_GUEST_SEMANTIC_MISMATCH: ",stderr);fprintf(stderr,__VA_ARGS__);fputc('\n',stderr);return 1;}while(0)

enum {LOG_ADDRESS=0x3000,ENVELOPE_BYTES=116,STEPS=22};

/* Listing (addresses in hex):
 *   1000 move.l #h_trap0,0x80.l   100a move.l #h_trap1,0x84.l   1014 lea 0x3000.l,%a5
 *   101a lea 0x7000.l,%a0   1020 move.l %a0,%usp   1022 andi.w #0xdfff,%sr
 *   1026 move.l #0x1234,%d0   102c trap #1   102e nop   1030 trap #0   1032 nop
 *   1034 h_trap1 ... 1042 rte   1044 h_trap0 ... 1050 stop #0x2700 (four bytes,
 *   so the PC after it is 1054).
 * Word 0: the TRAP #1 handler adds the stacked PC 0x102e (the address after the
 * trap) and the stacked SR shifted into the upper half to d0 = 0x1234. The SR
 * is 0x0700: S cleared by the ANDI from 0x2700, and the MOVE.L of a positive
 * nonzero immediate leaves N, Z, V and C clear with X as it was (clear):
 * 0x1234 + 0x102e = 0x2262, plus 0x0700 << 16 = 0x07002262.
 * Word 1: TRAP #0 is taken from user mode after the NOP, with the same SR. */
static const uint32_t expected_log[] = {UINT32_C(0x07002262), UINT32_C(0x00000700)};
enum {LOG_WORDS=sizeof(expected_log)/sizeof(expected_log[0])};
/* STOP pushes nothing; the TRAP #0 frame (6 bytes) is still on the supervisor
 * stack, which started at 0x200000. The user pointer is the 0x7000 set by
 * MOVE An,USP. SR is the STOP operand. */
enum {FINAL_PC=0x1054,FINAL_SP=0x200000-6,FINAL_USP=0x7000,FINAL_SR=0x2700,FINAL_A5=LOG_ADDRESS+4*LOG_WORDS};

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

static int verify(jw_machine *m,uint64_t steps,int wrong)
{
    uint8_t bytes[4*LOG_WORDS];size_t copied=0;jw_state s;unsigned i;
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    CHECK(s.fault==JW_FAULT_NONE && s.stopped && steps==STEPS && s.total_steps==STEPS);
    CHECK(jw_machine_read_ram(m,LOG_ADDRESS,bytes,sizeof(bytes),&copied)==JW_OK && copied==sizeof(bytes));
    for(i=0;i<LOG_WORDS;++i){
        uint32_t expected=expected_log[i],actual=word_at(bytes+4*i);
        if(wrong && i==1)expected^=1;
        if(actual!=expected)MISMATCH("log word %u is %08x, expected %08x",i,(unsigned)actual,(unsigned)expected);
    }
    if(s.pc!=FINAL_PC||s.sp!=FINAL_SP||s.inactive_sp!=FINAL_USP||s.sr!=FINAL_SR||s.a[5]!=FINAL_A5)
        MISMATCH("final state pc=%x sp=%x usp=%x sr=%x a5=%x",(unsigned)s.pc,(unsigned)s.sp,
            (unsigned)s.inactive_sp,(unsigned)s.sr,(unsigned)s.a[5]);
    return 0;
}

static int check(const char *path,int wrong)
{
    static const uint32_t chunks[]={1,17,257,1000000};
    static uint8_t image[JW_MAX_CONTENT_BYTES+1];
    FILE *f=fopen(path,"rb");size_t size;unsigned i;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    jw_machine *m=NULL;uint64_t steps;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==ENVELOPE_BYTES);
    for(i=0;i<sizeof(chunks)/sizeof(chunks[0]);++i){
        m=NULL;
        CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
        CHECK(!run(m,chunks[i],&steps));
        if(verify(m,steps,wrong && i==0)){jw_machine_destroy(m);return 1;}
        if(i==0){
            /* A reset replays the same run. */
            CHECK(jw_machine_reset(m)==JW_OK && !run(m,257,&steps));
            if(verify(m,steps,0)){jw_machine_destroy(m);return 1;}
        }
        jw_machine_destroy(m);
    }
    return 0;
}

int main(int argc,char **argv)
{
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong"));
}
