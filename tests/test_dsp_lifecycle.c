/* Headless public-API checker for the profile-5 dsp_lifecycle guest. It loads
 * the built envelope into a TOM development machine and drives it to
 * JW_STOP_WAITING, then reads the ten lifecycle words the 68000 copied to main
 * RAM at 0x3000. Only the installed public header is used: the guest observes
 * DSPGO through a D_CTRL read, so the checker never needs internal state. The
 * planted-wrong mode expects the run counter after the restart to stay 1; the
 * real value is 2, so it must exit 1 with the recipe's semantic marker. */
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

int main(int argc,char **argv)
{
    uint8_t image[JW_MAX_CONTENT_BYTES+1];
    size_t size;
    FILE *f;
    CHECK(argc==3 && (!strcmp(argv[2],"--check") || !strcmp(argv[2],"--expect-wrong")));
    CHECK((f=fopen(argv[1],"rb"))!=NULL);
    size=fread(image,1,sizeof(image),f);
    CHECK(!ferror(f) && !fclose(f));
    return check(image,size,!strcmp(argv[2],"--expect-wrong"));
}
