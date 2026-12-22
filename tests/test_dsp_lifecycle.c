/* Headless public-API checker for the profile-5 dsp_lifecycle guest. It loads
 * the built envelope into a TOM development machine and drives it to
 * JW_STOP_WAITING, then reads the ten lifecycle words the 68000 copied to main
 * RAM at 0x3000. Only the installed public header is used: the guest observes
 * DSPGO through a D_CTRL read, so the checker never needs internal state. A
 * static source-order proof walks the code in whole instructions and requires
 * three D_END writes with a differing mid-run value placed after a D_CTRL read
 * and before the next D_CTRL read and the self-stop poll.
 * The planted-wrong mode expects the run counter after the restart to stay 1;
 * the real value is 2, so it must exit 1 with the recipe's semantic marker.
 * The neutral mode removes the mid-run rewrite and requires the source-order
 * proof to reject it while the lifecycle words still match. */
#include "jaggywar/jaggywar.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(x) do {if(!(x)){fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x);return 1;}}while(0)

enum {PAYLOAD=512, RESULT_BASE=0x3000, RESULT_WORDS=10,
      CHUNK=4096, STEP_CAP=100000};

static const uint32_t expected_words[RESULT_WORDS]={
    0x2001u, /* D_CTRL after the start: version 2 plus GO */
    1u,      /* stage while running, before the mid-run rewrite */
    0x2001u, /* D_CTRL after the mid-run D_END rewrite: still running */
    0x2000u, /* D_CTRL after the DSP's own store of 0 stopped it */
    1u,      /* run counter after run 1 */
    2u,      /* stage after run 1 */
    1u,      /* done marker after run 1 */
    0x2001u, /* D_CTRL after the restart */
    2u,      /* run counter after run 2 */
    1u       /* done marker after run 2 */
};

static uint32_t be32(const uint8_t *p)
{return ((uint32_t)p[0]<<24)|((uint32_t)p[1]<<16)|((uint32_t)p[2]<<8)|p[3];}

/* Static source-order proof. The payload begins at header offset 32 and linked
 * 0x1000, so the code is walked from header offset 32 in whole instructions,
 * using only the forms this fixture documents. An unknown opcode, a truncated
 * instruction or an opcode word in the DSP data region is rejected, so an
 * operand or a data word can never be mistaken for code. The guest must contain
 * exactly three MOVE.L #imm,abs.L (0x23FC) writes to D_END, the second carrying
 * a different value. In source order the guest must write D_CTRL=1, read D_CTRL
 * (in either destination-register form), perform the mid-run rewrite, read
 * D_CTRL again, and only then reach the CMPI.L #0x2000 self-stop poll, which
 * places the rewrite while the DSP runs. The mid-run rewrite is a semantic no-op
 * for this value, so this source-order proof is what distinguishes the workload;
 * --neutral removes the rewrite and must be rejected here while its words still
 * match. */
typedef struct scan {
    long start;       /* D_CTRL=1 start write */
    long first_read;  /* first D_CTRL read, any destination register */
    long after_read;  /* first D_CTRL read after the mid-run rewrite */
    long stop_check;  /* first CMPI.L #0x2000 self-stop comparison */
    long end_offset[4];
    uint32_t end_value[4];
    int end_count;
} scan;

/* Byte length of each instruction form the fixture documents. */
static int instruction_length(unsigned op)
{
    if(op==0x4e72u)return 4;                 /* STOP #imm */
    if(op==0x4e71u)return 2;                 /* NOP (--neutral patch) */
    if(op==0x23fcu)return 10;                /* MOVE.L #imm,abs.L */
    if((op&0xf1ffu)==0x2039u)return 6;       /* MOVE.L abs.L,Dn, D0 or D1 */
    if((op&0xfff8u)==0x21c0u)return 4;       /* MOVE.L Dn,abs.W */
    if((op&0xfff8u)==0x0c80u)return 6;       /* CMPI.L #imm,Dn */
    if((op&0xff00u)==0x6000u)return (op&0xffu)==0u?4:2; /* BRA */
    if((op&0xff00u)==0x6600u)return (op&0xffu)==0u?4:2; /* Bcc */
    return 0;
}

static int scan_payload(const uint8_t *image,size_t size,scan *s)
{
    size_t i;
    int stopped=0;
    memset(s,0,sizeof(*s));
    s->start=s->first_read=s->after_read=s->stop_check=-1;
    for(i=32u;i+2u<=size;){
        const unsigned op=((unsigned)image[i]<<8)|image[i+1];
        const int length=instruction_length(op);
        if(length==0){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: unknown instruction %04x at payload offset %zu\n",
                op,i-32u);
            return 1;
        }
        if(i+(size_t)length>size){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: truncated instruction at payload offset %zu\n",
                i-32u);
            return 1;
        }
        if(op==0x23fcu){
            const uint32_t imm=be32(image+i+2);
            const uint32_t address=be32(image+i+6);
            if(address==0xf1a10cu && s->end_count<4){
                s->end_offset[s->end_count]=(long)i;
                s->end_value[s->end_count]=imm;
                ++s->end_count;
            }
            if(address==0xf1a114u && imm==1u && s->start<0)s->start=(long)i;
        } else if((op&0xf1ffu)==0x2039u){
            if(be32(image+i+2)==0xf1a114u){
                if(s->first_read<0)s->first_read=(long)i;
                if(s->end_count>=2 && s->after_read<0)s->after_read=(long)i;
            }
        } else if((op&0xfff8u)==0x0c80u && be32(image+i+2)==0x2000u && s->stop_check<0){
            s->stop_check=(long)i;
        } else if(op==0x4e72u){
            stopped=1;
            i+=(size_t)length;
            break;
        }
        i+=(size_t)length;
    }
    if(!stopped){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: STOP instruction absent\n");return 1;
    }
    /* The DSP program and any alignment padding follow STOP. No opcode word may
     * hide there and be counted as code. */
    for(;i+2u<=size;i+=2u){
        const unsigned word=((unsigned)image[i]<<8)|image[i+1];
        if(word==0x23fcu || (word&0xf1ffu)==0x2039u){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: opcode word in data region at payload offset %zu\n",
                i-32u);
            return 1;
        }
    }
    return 0;
}

static int sequence(const uint8_t *image,size_t size)
{
    scan s;
    if(scan_payload(image,size,&s))return 1;
    if(s.end_count<3){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: mid-run D_END rewrite absent\n");return 1;
    }
    if(s.end_count>3){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: mid-run D_END rewrite count differs\n");return 1;
    }
    if(s.end_value[1]==s.end_value[0]){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: mid-run D_END rewrite value unchanged\n");return 1;
    }
    if(s.start<0 || s.first_read<0){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: D_CTRL start or read absent\n");return 1;
    }
    if(s.after_read<0 || s.stop_check<0){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: D_CTRL read after the rewrite or self-stop poll absent\n");return 1;
    }
    if(!(s.start<s.first_read && s.first_read<s.end_offset[1] &&
         s.end_offset[1]<s.after_read && s.after_read<s.stop_check)){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: mid-run D_END rewrite position differs\n");return 1;
    }
    return 0;
}

/* Print the public fault record so a mis-encoded DSP program is diagnosable. */
static int fault_record(const jw_machine *machine)
{
    jw_state s;
    if(jw_machine_inspect(machine,&s)!=JW_OK){fprintf(stderr,"fault record unavailable\n");return 1;}
    fprintf(stderr,"JW_GUEST_FAULT: fault=%u processor=%u pc=%08x address=%08x opcode=%08x valid=%u\n",
        (unsigned)s.fault,(unsigned)s.fault_processor,(unsigned)s.fault_pc,
        (unsigned)s.fault_address,(unsigned)s.fault_opcode,(unsigned)s.fault_opcode_valid);
    return 1;
}

/* Drive the loaded machine until it waits, faults or exhausts the step cap. */
static int run_to_waiting(jw_machine *machine)
{
    jw_input no_input={{0,0}};
    jw_advance_result r;
    uint64_t steps=0;
    for(;;){
        const jw_status status=jw_machine_advance(machine,CHUNK,&no_input,&r);
        steps+=r.actual_steps;
        if(status==JW_GUEST_FAULT || r.stop_reason==JW_STOP_GUEST_FAULT)
            return fault_record(machine);
        if(status!=JW_OK){
            fprintf(stderr,"JW_GUEST_FAULT: advance status %s\n",jw_status_string(status));return 1;
        }
        if(r.stop_reason==JW_STOP_WAITING)return 0;
        if(steps>STEP_CAP){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: step cap exhausted after %llu steps\n",
                (unsigned long long)steps);return 1;
        }
    }
}

static int check(const uint8_t *image,size_t size,int wrong)
{
    jw_config config={JW_API_VERSION,JW_PROFILE_DEVELOPMENT_DIRECT_LOAD_TOM};
    jw_machine *machine=NULL;
    uint8_t results[RESULT_WORDS*4];
    size_t copied=0;
    unsigned i;
    uint32_t expected[RESULT_WORDS];
    memcpy(expected,expected_words,sizeof(expected));
    if(wrong)expected[8]=1u; /* the restart counter deliberately expected wrong */
    CHECK(size==PAYLOAD);
    CHECK(jw_machine_create(&config,&machine)==JW_OK);
    CHECK(jw_machine_load(machine,image,size)==JW_OK);
    if(run_to_waiting(machine)){jw_machine_destroy(machine);return 1;}
    CHECK(jw_machine_read_ram(machine,RESULT_BASE,results,sizeof(results),&copied)==JW_OK);
    CHECK(copied==sizeof(results));
    jw_machine_destroy(machine);
    for(i=0;i<RESULT_WORDS;++i){
        const uint32_t got=be32(results+4u*i);
        if(got!=expected[i]){
            fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: %s word %u got %08x expected %08x\n",
                wrong&&i==8u ? "run counter after restart" : "lifecycle",i,
                (unsigned)got,(unsigned)expected[i]);
            return 1;
        }
    }
    return 0;
}

/* Neutral control: the DSP started and stopped without the mid-run rewrite.
 * Patch the second D_END write to five NOPs in memory, require the static proof
 * to reject it with the absent reason, and require the patched run's ten words
 * to still match. The rejection line printed by sequence() is the expected
 * neutral evidence, not a failure of this mode. */
static int neutral(const uint8_t *image,size_t size)
{
    uint8_t patched[JW_MAX_CONTENT_BYTES+1];
    scan before,after;
    unsigned k;
    if(sequence(image,size))return 1;
    if(scan_payload(image,size,&before))return 1;
    memcpy(patched,image,size);
    for(k=0;k<5u;++k){
        patched[before.end_offset[1]+2u*k]=0x4eu;
        patched[before.end_offset[1]+2u*k+1u]=0x71u;
    }
    if(scan_payload(patched,size,&after))return 1;
    if(after.end_count!=2){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: neutral patch did not remove the rewrite\n");return 1;
    }
    if(!sequence(patched,size)){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: neutral source-order proof still passes\n");return 1;
    }
    if(check(patched,size,0)){
        fprintf(stderr,"JW_GUEST_SEMANTIC_MISMATCH: neutral lifecycle words differ\n");return 1;
    }
    return 0;
}

int main(int argc,char **argv)
{
    uint8_t image[JW_MAX_CONTENT_BYTES+1];
    size_t size;
    FILE *f;
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong") ||
        !strcmp(argv[2],"--neutral")));
    CHECK((f=fopen(argv[1],"rb"))!=NULL);
    size=fread(image,1,sizeof(image),f);
    CHECK(!ferror(f) && !fclose(f));
    if(!strcmp(argv[2],"--neutral"))return neutral(image,size);
    if(sequence(image,size))return 1;
    return check(image,size,!strcmp(argv[2],"--expect-wrong"));
}
