/* Public-API check of the authored exception guest on profile 4. Every expected
 * value comes from the guest source listing and the MC68000 programmer's
 * reference rules, worked by hand and by plain arithmetic over listing
 * addresses, never from a run of the machine. */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)
#define MISMATCH(...) do {fputs("JW_GUEST_SEMANTIC_MISMATCH: ",stderr);fprintf(stderr,__VA_ARGS__);fputc('\n',stderr);return 1;}while(0)

/* Guest listing, hex addresses (the .s file assembles to exactly these):
 *  1000..1056 nine vector writes; 105a lea 0x3000.l,%a5; 1060 lea 0x7000.l,%a0
 *  1066 move.l %a0,%usp (the first exception-class instruction)
 *  1068 moveq #0,%d7          106a move #0x2700,%sr   106e trap #1
 *  1070 move #0x2702,%sr      1074 trapv (V set)      1076 move #0x2700,%sr
 *  107a trapv (V clear)       107c..107e marker 41
 *  1080 moveq #10,%d2  1082 moveq #5,%d3  1084 move #0x2715,%sr  1088 chk.w %d3,%d2
 *  108a moveq #-3,%d2  108c move #0x2715,%sr  1090 chk.w %d3,%d2   1092..1094 marker 42
 *  1096 moveq #3,%d2   1098 moveq #0,%d0  109a move #0x2715,%sr  109e chk.w %d3,%d2
 *  10a0 move %sr,%d0   10a2 move.l %d0,(%a5)+
 *  10a4 moveq #0,%d4   10a6 moveq #7,%d5  10a8 move #0x2715,%sr  10ac divu.w %d4,%d5
 *  10ae move #0x2715,%sr   10b2 divs.w %d4,%d5   10b4 move #0x2700,%sr
 *  10b8 .word 0xa000   10ba .word 0xf000   10bc .word 0x4afc
 *  10be..10ca marker 43 and MOVE from SR   10cc..10dc marker 44 and MOVE to SR
 *  10de..10f4 marker 45 and the USP round trip   10f6 marker 46   10fa move #0x2700,%sr
 *  10fe andi.w #0xdfff,%sr   1102 move.l %sp,(%a5)+   1104 trap #1
 *  1106 lea 0x1234.l,%a0   110c move.l %a0,%usp (privileged)   110e..1110 marker 47
 *  1112 moveq #0,%d0  1114 move #0x0b,%ccr  1118 move %sr,%d0  111a move.l %d0,(%a5)+
 *  111c trap #0   111e nop   handlers 1120 (TRAP #1) 1142 (TRAPV) 115e (CHK)
 *  117a (divide) 1196 (line-A) 11b2 (line-F) 11ce (illegal) 11ea (privilege)
 *  120c (TRAP #0), whose stop #0x2700 is at 1228 and is four bytes long.
 *
 * Each frame event is the vector number, the stacked SR and the stacked PC; the
 * TRAP #1 handler adds the user stack pointer and its own stack pointer. The
 * rules applied: TRAP, TRAPV, CHK and divide stack the address after the
 * instruction; line-A, line-F, illegal and the privilege violation stack the
 * address of the word; the stacked SR is the status at the time of the
 * exception (S still as it was, T clear), so user-mode frames carry S clear.
 * CHK sets N from the sign of Dn and clears it above the bound, keeps X; the
 * pinned corpus fixes Z, V and C clear (the manual leaves them undefined).
 * Divide by zero clears C, keeps X and preserves the undefined N, Z and V. */
static const uint32_t expected_log[] = {
    33,0x2700,0x1070,0x7000,0x1ffffa,    /* 106e trap #1, SR 0x2700, frame at 0x200000-6 */
    7,0x2702,0x1076,                      /* 1074 trapv with V set */
    0x41,                                 /* 107a trapv with V clear took nothing */
    6,0x2710,0x108a,                      /* 1088 10 > 5: N clear, X kept from 0x2715 */
    6,0x2718,0x1092,                      /* 1090 -3: N set */
    0x42,0x2710,                          /* 109e 3 within 5: no exception, N Z V C clear */
    5,0x2714,0x10ae,                      /* 10ac divu.w by zero, C clear */
    5,0x2714,0x10b4,                      /* 10b2 divs.w by zero, C clear */
    10,0x2700,0x10b8,                     /* line-A at its own address */
    11,0x2700,0x10ba,                     /* line-F */
    4,0x2700,0x10bc,                      /* plain illegal word 0x4afc */
    0x43,0x2715,                          /* 10c8 MOVE from SR */
    0x44,0x2709,                          /* 10d8 MOVE to SR from d6, read back */
    0x45,0x6f00,                          /* 10e8 MOVE to USP, MOVE from USP */
    0x46,0x7000,                          /* 1102 user stack pointer in user mode */
    33,0x0700,0x1106,0x7000,0x1ffffa,    /* 1104 trap #1 in user mode, S clear */
    8,0x0700,0x110c,                      /* 110c move.l %a0,%usp in user mode */
    0x47,0x070b,                          /* 1118 MOVE from SR in user mode, CCR 0x0b */
    32,0x0700,0x111e,0x23d14              /* 111c trap #0; sum of the twelve SR+PC pairs */
};
enum {LOG_WORDS=sizeof(expected_log)/sizeof(expected_log[0]),LOG_ADDRESS=0x3000,ENVELOPE_BYTES=588,
      STEPS=232,EXCEPTIONS=12};
/* Event lengths in log words, in order; tag below 0x40 is a vector. */
static const unsigned event_words[]={5,3,1,3,3,2,3,3,3,3,3,2,2,2,2,5,3,2,4};
/* Sum of SR and PC over the twelve frame events, worked from the list above. */
static const uint32_t CHECKSUM=UINT32_C(0x23d14);
enum {FINAL_PC=0x122c,FINAL_SP=0x200000-6,FINAL_USP=0x7000,FINAL_SR=0x2700,FINAL_A5=LOG_ADDRESS+4*LOG_WORDS,
      FIRST_EXCEPTION_PC=0x1066,SETUP_STEPS=11};
static const struct {uint32_t slot,handler;} vectors[]={
    {0x10,0x11ce},{0x14,0x117a},{0x18,0x115e},{0x1c,0x1142},{0x20,0x11ea},
    {0x28,0x1196},{0x2c,0x11b2},{0x80,0x120c},{0x84,0x1120}};

static uint32_t word_at(const uint8_t *p){return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}

/* The event table must describe the log exactly and the checksum must be the
 * sum it names; a drift here is a bug in the expectation, not the machine. */
static int table_consistent(void)
{
    unsigned i,at=0,frames=0;uint32_t sum=0;
    for(i=0;i<sizeof(event_words)/sizeof(event_words[0]);++i){
        uint32_t tag=expected_log[at];
        if(tag<0x40){++frames;sum+=expected_log[at+1]+expected_log[at+2];}
        at+=event_words[i];
    }
    CHECK(at==LOG_WORDS && frames==EXCEPTIONS && sum==CHECKSUM && expected_log[LOG_WORDS-1]==CHECKSUM);
    return 0;
}

static void print_vectors(void)
{
    unsigned i,at=0,seen[64]={0};
    for(i=0;i<sizeof(event_words)/sizeof(event_words[0]);++i){
        if(expected_log[at]<0x40)seen[expected_log[at]]=1;
        at+=event_words[i];
    }
    printf("exceptions: %u; vectors:",(unsigned)EXCEPTIONS);
    for(i=0;i<64;++i)if(seen[i])printf(" %u",i);
    printf("\n");
}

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
    uint8_t bytes[4*LOG_WORDS],slots[0x30],top[6],gate[8];size_t copied=0;jw_state s;unsigned i;
    static const uint8_t frame[6]={0x07,0x00,0x00,0x00,0x11,0x1e};
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    CHECK(s.fault==JW_FAULT_NONE && s.stopped && steps==STEPS && s.total_steps==STEPS && s.retired_instructions==STEPS);
    CHECK(jw_machine_read_ram(m,LOG_ADDRESS,bytes,sizeof(bytes),&copied)==JW_OK && copied==sizeof(bytes));
    for(i=0;i<LOG_WORDS;++i){
        uint32_t expected=expected_log[i],actual=word_at(bytes+4*i);
        if(wrong && i==7)expected^=1;
        if(actual!=expected)MISMATCH("log word %u is %08x, expected %08x",i,(unsigned)actual,(unsigned)expected);
    }
    if(s.pc!=FINAL_PC||s.sp!=FINAL_SP||s.inactive_sp!=FINAL_USP||s.sr!=FINAL_SR||s.a[5]!=FINAL_A5)
        MISMATCH("final state pc=%x sp=%x usp=%x sr=%x a5=%x",(unsigned)s.pc,(unsigned)s.sp,
            (unsigned)s.inactive_sp,(unsigned)s.sr,(unsigned)s.a[5]);
    /* Registers: the handlers' scratch values, the divide operands untouched, the
     * privileged MOVE to USP skipped (a0 keeps its LEA value) and the checksum. */
    if(s.d[0]!=0x700||s.d[1]!=0x111e||s.d[2]!=3||s.d[3]!=5||s.d[4]!=0||s.d[5]!=7||s.d[6]!=0x2709||s.d[7]!=CHECKSUM||
       s.a[0]!=0x1234||s.a[1]!=0x6f00||s.a[2]!=0x7000)
        MISMATCH("registers d0=%x d1=%x d2=%x d3=%x d4=%x d5=%x d6=%x d7=%x a0=%x a1=%x a2=%x",
            (unsigned)s.d[0],(unsigned)s.d[1],(unsigned)s.d[2],(unsigned)s.d[3],(unsigned)s.d[4],(unsigned)s.d[5],
            (unsigned)s.d[6],(unsigned)s.d[7],(unsigned)s.a[0],(unsigned)s.a[1],(unsigned)s.a[2]);
    CHECK(s.interrupt_entries==0);
    /* The vector table the guest installed, from the listing's handler addresses. */
    CHECK(jw_machine_read_ram(m,0x10,slots,sizeof(slots),&copied)==JW_OK && copied==sizeof(slots));
    for(i=0;i<sizeof(vectors)/sizeof(vectors[0]);++i){
        uint8_t one[4];
        if(vectors[i].slot<0x30)memcpy(one,slots+vectors[i].slot-0x10,4);
        else{CHECK(jw_machine_read_ram(m,vectors[i].slot,one,4,&copied)==JW_OK && copied==4);}
        if(word_at(one)!=vectors[i].handler)MISMATCH("vector slot %x holds %08x",(unsigned)vectors[i].slot,(unsigned)word_at(one));
    }
    /* The last frame is still on the supervisor stack: SR 0x0700, PC 0x111e. */
    CHECK(jw_machine_read_ram(m,FINAL_SP,top,sizeof(top),&copied)==JW_OK && copied==sizeof(top));
    if(memcmp(top,frame,sizeof(frame)))MISMATCH("final frame bytes differ");
    CHECK(jw_machine_read_ram(m,LOG_ADDRESS+4*LOG_WORDS,gate,sizeof(gate),&copied)==JW_OK);
    for(i=0;i<sizeof(gate);++i)if(gate[i])MISMATCH("log continues past its last word");
    return 0;
}

/* Every public field of two states, and the RAM windows the guest touches. */
static int same_state(jw_machine *a,jw_machine *b)
{
    jw_state x,y;unsigned i,w;
    static const uint32_t windows[]={0,0x100,0x3000,0x7000-0x100,0x1fff00};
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

/* The same payload under a profile 2 or 3 header faults at the first
 * exception-class instruction with the log still empty. */
static int gated(const uint8_t *image,size_t size,uint32_t profile)
{
    static uint8_t copy[JW_MAX_CONTENT_BYTES];
    jw_config config={JW_API_VERSION,profile};jw_machine *m=NULL;
    jw_advance_result r;jw_input input={{0,0}};jw_state s;uint8_t log[4*LOG_WORDS],slot[4];size_t copied=0;unsigned i;
    jw_status status;
    memcpy(copy,image,size);
    copy[8]=0;copy[9]=0;copy[10]=0;copy[11]=(uint8_t)profile;
    CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,copy,size)==JW_OK);
    status=jw_machine_advance(m,JW_MAX_WORK_STEPS,&input,&r);
    CHECK(status==JW_GUEST_FAULT && r.stop_reason==JW_STOP_GUEST_FAULT);
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    if(s.fault!=JW_FAULT_UNSUPPORTED_OPCODE||s.fault_pc!=FIRST_EXCEPTION_PC||s.pc!=FIRST_EXCEPTION_PC||
       !s.fault_opcode_valid||s.fault_opcode!=0x4e60||s.total_steps!=SETUP_STEPS)
        MISMATCH("profile %u fault=%d pc=%x opcode=%x steps=%u",(unsigned)profile,(int)s.fault,(unsigned)s.fault_pc,
            (unsigned)s.fault_opcode,(unsigned)s.total_steps);
    CHECK(jw_machine_read_ram(m,LOG_ADDRESS,log,sizeof(log),&copied)==JW_OK && copied==sizeof(log));
    for(i=0;i<sizeof(log);++i)if(log[i])MISMATCH("profile %u wrote the log",(unsigned)profile);
    CHECK(jw_machine_read_ram(m,0x84,slot,4,&copied)==JW_OK && word_at(slot)==0x1120);
    jw_machine_destroy(m);
    return 0;
}

static int refused(uint32_t profile,const uint8_t *image,size_t size)
{
    jw_config config={JW_API_VERSION,profile};jw_machine *m=NULL;
    CHECK(jw_machine_create(&config,&m)==JW_OK);
    CHECK(jw_machine_load(m,image,size)==JW_UNSUPPORTED_PROFILE);
    jw_machine_destroy(m);return 0;
}

static int check(const char *path,int wrong)
{
    static const uint32_t chunks[]={1,17,257,1000000};
    static uint8_t image[JW_MAX_CONTENT_BYTES+1];
    FILE *f=fopen(path,"rb");size_t size;unsigned i;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_EXCEPTIONS};
    jw_machine *m=NULL,*whole=NULL;uint64_t steps;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==ENVELOPE_BYTES);
    if(table_consistent())return 1;
    CHECK(jw_machine_create(&config,&whole)==JW_OK && jw_machine_load(whole,image,size)==JW_OK);
    CHECK(!run(whole,1000000,&steps));
    if(verify(whole,steps,wrong)){jw_machine_destroy(whole);return 1;}
    for(i=0;i<sizeof(chunks)/sizeof(chunks[0]);++i){
        m=NULL;
        CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
        CHECK(!run(m,chunks[i],&steps));
        if(verify(m,steps,0) || same_state(m,whole)){jw_machine_destroy(m);jw_machine_destroy(whole);return 1;}
        if(chunks[i]==17){
            /* A reset replays the same run and ends in the same state. */
            CHECK(jw_machine_reset(m)==JW_OK && !run(m,257,&steps));
            if(verify(m,steps,0) || same_state(m,whole)){jw_machine_destroy(m);jw_machine_destroy(whole);return 1;}
        }
        jw_machine_destroy(m);
    }
    jw_machine_destroy(whole);
    if(gated(image,size,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD) || gated(image,size,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240))return 1;
    CHECK(!refused(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD,image,size));
    CHECK(!refused(JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_320X240,image,size));
    CHECK(!refused(JW_PROFILE_DIAGNOSTIC_NTSC,image,size));
    print_vectors();
    return 0;
}

/* Compares a jaggywar-headless run report with the same expectations. */
static const char *field(const char *text,const char *key)
{
    char pattern[64];const char *at;
    snprintf(pattern,sizeof(pattern),"\"%s\":",key);
    at=strstr(text,pattern);
    return at ? at+strlen(pattern) : NULL;
}
static int headless(const char *path)
{
    static char text[16384];
    FILE *f=fopen(path,"rb");size_t size;const char *at,*closing;unsigned i;int read_failed;
    static const struct {const char *key;unsigned long value;} numbers[]={
        {"total_steps",STEPS},{"retired_instructions",STEPS},{"pc",FINAL_PC},{"sp",FINAL_SP},{"sr",FINAL_SR},
        {"fault",0},{"interrupt_entries",0}};
    CHECK(f);
    size=fread(text,1,sizeof(text),f);
    read_failed=ferror(f);
    CHECK(fclose(f)==0 && !read_failed && size>0 && size<sizeof(text));
    text[size]=0;
    if(!strstr(text,"\"status\":\"ok\"") || !strstr(text,"\"stop_reason\":\"waiting\"") || !strstr(text,"\"completed\":true"))
        MISMATCH("headless run did not complete at the stop");
    for(i=0;i<sizeof(numbers)/sizeof(numbers[0]);++i){
        at=field(text,numbers[i].key);
        if(!at||strtoul(at,NULL,10)!=numbers[i].value)MISMATCH("headless %s differs",numbers[i].key);
    }
    at=field(text,"observed");
    if(!at||*at!='"')MISMATCH("headless observed bytes missing");
    ++at;
    closing=strchr(at,'"');
    if(!closing||(size_t)(closing-at)!=8*LOG_WORDS)MISMATCH("headless observed length differs");
    for(i=0;i<LOG_WORDS;++i){
        char digits[9];char *end;unsigned long value;
        memcpy(digits,at+8*i,8);digits[8]=0;
        value=strtoul(digits,&end,16);
        if(*end||value!=expected_log[i])MISMATCH("headless log word %u is %s",i,digits);
    }
    return 0;
}

int main(int argc,char **argv)
{
    if(argc==4 && !strcmp(argv[2],"--headless"))return headless(argv[3]);
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong"));
}
