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
      IR_ADDRESS=0x1030,AFTER_ACCESS=0x1036,HANDLER_ADDRESS=0x1076,FINAL_PC=0x1076,
      INITIAL_STACK=0x200000};

/* The check modes. CORRECT is the full oracle; WRONG_FLIP is the planted-wrong
 * log word; OFFSET4 and OFFSET8 pin the stacked PC to the IR address plus four
 * and eight, which the real +6 frame must fail. */
enum check_mode {MODE_CORRECT,MODE_WRONG_FLIP,MODE_OFFSET4,MODE_OFFSET8};

/* The three-word faulting form: MOVEM.L 1(A3),D2-D3 (opcode, displacement,
 * mask). The neutral control patches the displacement word to zero. */
static const uint8_t faulting_form[6]={0x4c,0xeb,0x00,0x01,0x00,0x0c};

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

/* The neutral control executes the same envelope with an even access, so the
 * handler never runs: log words 0 through 8 stay zero, then the resume path
 * writes its marker, the sentinel check (sentinels changed, so zero) and the
 * memory check. */
static const uint32_t expected_neutral_log[LOG_WORDS]={
    0u,0u,0u,0u,0u,0u,0u,0u,0u,2u,0u,4u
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

static int verify(jw_machine *m,enum check_mode mode)
{
    uint8_t frame[14],log[4*LOG_WORDS],slot[4],empty[0x78];
    size_t copied=0;jw_state s;unsigned i;
    uint32_t status,access,ir,pc,expected;
    int wrong=mode==MODE_WRONG_FLIP;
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
    /* Stated policy. The offset modes deliberately pin the wrong displacement:
     * the delivered frame carries IR + 6, so +4 and +8 must be rejected. The
     * correct modes require the exact after_access address and the pinned
     * interior +6 inside the accepted [2,10] clamp. */
    pc=be32(frame+10);
    if(mode==MODE_OFFSET4 || mode==MODE_OFFSET8){
        unsigned expected_offset=mode==MODE_OFFSET4?4u:8u;
        if(pc!=IR_ADDRESS+expected_offset)
            MISMATCH("stacked PC %08x is not the IR address + %u",(unsigned)pc,expected_offset);
    }else{
        if(pc!=AFTER_ACCESS || pc-IR_ADDRESS!=6u)
            MISMATCH("stacked PC %08x is not the after_access listing address",(unsigned)pc);
        if(pc-IR_ADDRESS<2u || pc-IR_ADDRESS>10u || pc-IR_ADDRESS==2u || pc-IR_ADDRESS==10u)
            MISMATCH("stacked PC offset %u is not the pinned interior +6",(unsigned)(pc-IR_ADDRESS));
    }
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

/* Every public field of two states, and the RAM windows the guest touches. */
static int same_state(jw_machine *a,jw_machine *b)
{
    jw_state x,y;unsigned i,w;
    static const uint32_t windows[]={0,0x1000,0x1800,0x3000,0x1fff00};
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

/* The exact delivered frame and the twelve handler-log words must match
 * between two runs. */
static int same_result(jw_machine *a,jw_machine *b)
{
    uint8_t fa[14],fb[14],la[4*LOG_WORDS],lb[4*LOG_WORDS];
    size_t na=0,nb=0;jw_state x,y;
    CHECK(jw_machine_inspect(a,&x)==JW_OK && jw_machine_inspect(b,&y)==JW_OK);
    CHECK(x.initial_stack==y.initial_stack);
    CHECK(jw_machine_read_ram(a,x.initial_stack-14u,fa,sizeof(fa),&na)==JW_OK && na==sizeof(fa));
    CHECK(jw_machine_read_ram(b,y.initial_stack-14u,fb,sizeof(fb),&nb)==JW_OK && nb==sizeof(fb));
    if(memcmp(fa,fb,sizeof(fa)))MISMATCH("delivered frame differs between runs");
    CHECK(jw_machine_read_ram(a,LOG_ADDRESS,la,sizeof(la),&na)==JW_OK && na==sizeof(la));
    CHECK(jw_machine_read_ram(b,LOG_ADDRESS,lb,sizeof(lb),&nb)==JW_OK && nb==sizeof(lb));
    if(memcmp(la,lb,sizeof(la)))MISMATCH("handler log differs between runs");
    return 0;
}

static int check(const char *path,enum check_mode mode)
{
    static const uint32_t chunks[]={1,17,257,1000000};
    static uint8_t image[JW_MAX_CONTENT_BYTES+1];
    FILE *f=fopen(path,"rb");size_t size;unsigned i;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *m=NULL,*whole=NULL;uint64_t steps;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==ENVELOPE_BYTES);
    CHECK(jw_machine_create(&config,&whole)==JW_OK && jw_machine_load(whole,image,size)==JW_OK);
    CHECK(!run(whole,1000000,&steps));
    if(verify(whole,mode)){jw_machine_destroy(whole);return 1;}
    /* The same envelope run in four chunk sizes, and a reset replay after the
     * seventeen-step chunk, must reach the same final state, frame and log as
     * the whole run. */
    for(i=0;i<sizeof(chunks)/sizeof(chunks[0]);++i){
        m=NULL;
        CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,image,size)==JW_OK);
        CHECK(!run(m,chunks[i],&steps));
        if(verify(m,MODE_CORRECT) || same_state(m,whole) || same_result(m,whole)){jw_machine_destroy(m);jw_machine_destroy(whole);return 1;}
        if(chunks[i]==17){
            /* A reset replays the same run and ends in the same state. */
            CHECK(jw_machine_reset(m)==JW_OK && !run(m,257,&steps));
            if(verify(m,MODE_CORRECT) || same_state(m,whole) || same_result(m,whole)){jw_machine_destroy(m);jw_machine_destroy(whole);return 1;}
        }
        jw_machine_destroy(m);
    }
    jw_machine_destroy(whole);
    return 0;
}

/* Neutral control: the same envelope with the faulting instruction's
 * displacement patched from one to zero. The access becomes even, no vector 3
 * is taken, the MOVEM.L executes, and the guest reaches a distinct checked
 * result. The patch location is found by scanning the payload for the exact
 * six-byte form; zero or multiple matches is a hard failure, and a patch that
 * changes no byte is a hard failure. */
static int neutral(const char *path)
{
    static uint8_t image[JW_MAX_CONTENT_BYTES+1];
    uint8_t patched[JW_MAX_CONTENT_BYTES+1],frame[14],log[4*LOG_WORDS];
    FILE *f=fopen(path,"rb");size_t size,match=SIZE_MAX,copied=0;unsigned i,matches=0;
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *m=NULL;uint64_t steps;jw_state s;
    CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size==ENVELOPE_BYTES);
    for(i=32u;i+sizeof(faulting_form)<=size;++i){
        if(!memcmp(image+i,faulting_form,sizeof(faulting_form))){match=i;++matches;}
    }
    if(matches!=1u)MISMATCH("neutral scan found %u matches of the three-word form, expected exactly 1",matches);
    memcpy(patched,image,size);
    patched[match+2]=0x00u;patched[match+3]=0x00u;
    if(patched[match+2]==image[match+2] && patched[match+3]==image[match+3])
        MISMATCH("neutral patch changed no displacement byte");
    CHECK(jw_machine_create(&config,&m)==JW_OK && jw_machine_load(m,patched,size)==JW_OK);
    CHECK(!run(m,1000000,&steps));
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    if(s.fault!=JW_FAULT_NONE || !s.stopped || s.sp!=s.initial_stack || s.sr!=0x2700u)
        MISMATCH("neutral state fault=%u stopped=%u sp=%08x initial=%08x sr=%04x",
            (unsigned)s.fault,(unsigned)s.stopped,(unsigned)s.sp,(unsigned)s.initial_stack,(unsigned)s.sr);
    if(s.d[2]!=0xdeadbeefu || s.d[3]!=0x00000000u)
        MISMATCH("neutral d2=%08x d3=%08x",(unsigned)s.d[2],(unsigned)s.d[3]);
    /* No frame was written: the 14 bytes below the initial stack stay zero. */
    CHECK(jw_machine_read_ram(m,s.initial_stack-14u,frame,sizeof(frame),&copied)==JW_OK && copied==sizeof(frame));
    for(i=0;i<sizeof(frame);++i)if(frame[i])MISMATCH("neutral frame byte %u is %02x, expected zero",i,frame[i]);
    CHECK(jw_machine_read_ram(m,LOG_ADDRESS,log,sizeof(log),&copied)==JW_OK && copied==sizeof(log));
    for(i=0;i<LOG_WORDS;++i){
        if(be32(log+4u*i)!=expected_neutral_log[i])
            MISMATCH("neutral log word %u is %08x, expected %08x",i,(unsigned)be32(log+4u*i),(unsigned)expected_neutral_log[i]);
    }
    jw_machine_destroy(m);
    return 0;
}

/* Compares a jaggywar-headless run report with the same authored literals the
 * library row holds. The report is a fixed JSON object on disk, so this is a
 * bounded field scan, not a JSON parser. The library row reads the raw 14-byte
 * frame at initial_stack - 14; this mode observes the twelve log words the
 * handler writes at 0x3000 and compares them with expected_log. */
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
        {"total_steps",STEPS},{"retired_instructions",STEPS},{"pc",FINAL_PC},{"sp",INITIAL_STACK},{"sr",0x2700u},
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
    CHECK(argc==3);
    if(!strcmp(argv[2],"--neutral"))return neutral(argv[1]);
    if(!strcmp(argv[2],"--expect-offset4"))return check(argv[1],MODE_OFFSET4);
    if(!strcmp(argv[2],"--expect-offset8"))return check(argv[1],MODE_OFFSET8);
    CHECK(!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong"));
    return check(argv[1],!strcmp(argv[2],"--expect-wrong")?MODE_WRONG_FLIP:MODE_CORRECT);
}
