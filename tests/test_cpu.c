#include "jaggywar/jaggywar.h"
#include "machine_compare.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr,"%s:%d: %s\n",__FILE__,__LINE__,#x); return 1; } } while(0)
static void put16(uint8_t *p, uint32_t n) { p[0]=(uint8_t)(n>>8); p[1]=(uint8_t)n; }
static void put32(uint8_t *p, uint32_t n) { put16(p,n>>16); put16(p+2,n); }
static jw_status load_words(jw_machine *m, const uint16_t *words, size_t n, uint32_t load)
{
    uint8_t image[512] = {0}; size_t i;
    if (!n || n>240) return JW_INVALID_ARGUMENT;
    memcpy(image,"JGD1",4); put16(image+4,1); put16(image+6,32);
    put32(image+8,m->profile_id); put32(image+12,load); put32(image+16,load);
    put32(image+20,0x200000); put32(image+24,(uint32_t)n*2);
    for(i=0;i<n;++i) put16(image+32+2*i,words[i]);
    return jw_machine_load(m,image,32+2*n);
}
static int vector(jw_machine *m, const uint16_t *words, size_t n, uint32_t steps, uint32_t d0, uint32_t flags, uint32_t pc)
{
    jw_input input={{0,0}}; jw_advance_result r; jw_state s;
    CHECK(load_words(m,words,n,0x1000)==JW_OK);
    CHECK(jw_machine_advance(m,steps,&input,&r)==JW_OK && r.actual_steps==steps);
    CHECK(jw_machine_inspect(m,&s)==JW_OK);
    if (s.d[0]!=d0 || (s.sr&31)!=flags || s.pc!=pc) fprintf(stderr,"observed D0=%08x flags=%x PC=%x; expected %08x %x %x\n",s.d[0],s.sr&31,s.pc,d0,flags,pc);
    CHECK(s.d[0]==d0 && (s.sr&31)==flags && s.pc==pc && s.sp==0x200000);
    return 0;
}
static int generated_fixture(jw_machine *m, const char *path, unsigned expected)
{
    uint8_t image[512], ram[4]; size_t n, copied;
    jw_state s; jw_input input={{0,0}}; jw_advance_result r;
    FILE *f=fopen(path,"rb");
    CHECK(f); n=fread(image,1,sizeof(image),f); CHECK(!ferror(f) && fclose(f)==0 && n==58);
    /* Independent encoding samples, including word-branch base and extensions. */
    CHECK(image[32]==0x70 && image[34]==0x52 && image[35]==0x80);
    CHECK(!memcmp(image+36,"\x0c\x80\0\0",4));
    CHECK(!memcmp(image+42,"\x66\0\0\x0c",4));
    CHECK(jw_machine_load(m,image,n)==JW_OK);
    CHECK(jw_machine_advance(m,100,&input,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING && r.retired_instructions==6);
    CHECK(jw_machine_inspect(m,&s)==JW_OK && s.pc==0x1018 && s.d[0]==expected);
    CHECK(jw_machine_read_ram(m,0x1800,ram,4,&copied)==JW_OK && copied==4);
    CHECK(ram[0]==0 && ram[1]==0 && ram[2]==0 && ram[3]==expected);
    return 0;
}
/* NXP M68000PRM §§1.7,2.2 and MOVE/LEA/ANDI/SUBQ/DBcc/Bcc.
 * Literal operands/flags are independent of the assembler and decoder. Internal
 * setup isolates one instruction; all observations use real scheduler commits. */
static void instruction(jw_machine *m,uint16_t op,uint32_t flags)
{
    (void)jw_machine_reset(m);m->state.content=JW_LOADED;m->state.pc=0x1000;
    m->state.sp=0x200000;m->state.sr=0x2700|flags;put16(m->ram+0x1000,op);
    m->state.d[0]=0x12345678;m->state.d[1]=0xaabbccdd;m->state.a[0]=0x1800;
}
static int one(jw_machine *m)
{
    jw_input input={{JW_PAD_A,JW_PAD_B}};jw_advance_result r;
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_OK && r.actual_steps==1 && r.retired_instructions==1 && r.stop_reason==JW_STOP_BUDGET);
    return 0;
}
static int failed_atomic(jw_machine *m,jw_fault fault)
{
    jw_machine *before=malloc(sizeof(*before));jw_input input={{JW_PAD_A,JW_PAD_B}};jw_advance_result r;
    CHECK(before);memcpy(before,m,sizeof(*before));
    CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps && !r.video.valid && !r.audio.valid);
    CHECK(m->state.fault==fault && m->state.fault_pc==before->state.pc);
    before->state.fault=m->state.fault;before->state.fault_pc=m->state.fault_pc;
    before->state.fault_address=m->state.fault_address;before->state.fault_opcode=m->state.fault_opcode;
    before->state.fault_opcode_valid=m->state.fault_opcode_valid;
    CHECK(same_machine(m,before));free(before);return 0;
}
static int signed_branches(jw_machine *m)
{
    /* Motorola M68000PRM table 3-19. Bits index Z,N,V in that order.
     * Test C and X too, because neither may influence signed comparisons. */
    static const uint8_t truth[] = {0x99, 0x66, 0x09, 0xf6};
    static const struct {uint16_t opcode, extension; uint32_t target, fall;} encodings[] = {
        {0x0006, 0, 0x1008, 0x1002}, {0x00fa, 0, 0x0ffc, 0x1002},
        {0, 0x0006, 0x1008, 0x1004}, {0, 0xfffa, 0x0ffc, 0x1004},
    };
    /* SingleStepTests/m68000 Bcc, pinned in docs/native-contract.md.
     * Record indices are zero-based. PC is normalized to the opcode address.
     * The corpus's next-prefetch adjustment cancels in these relative deltas. */
    static const struct {uint16_t opcode; uint8_t flags; int8_t delta;} corpus[] = {
        {0x6c98, 6, 2},   /* 046 */
        {0x6cfa, 1, -4},  /* 138 */
        {0x6d20, 11, 2},  /* 012 */
        {0x6db0, 9, -78}, /* 000 */
        {0x6ece, 4, 2},   /* 016 */
        {0x6ea0, 27, -94}, /* 158 */
        {0x6fc4, 26, 2},  /* 060 */
        {0x6fc6, 29, -56},/* 033 */
    };
    unsigned condition, flags;
    size_t i;
    for(condition=0;condition<sizeof(truth);++condition)
        for(flags=0;flags<32;++flags)
            for(i=0;i<sizeof(encodings)/sizeof(encodings[0]);++i) {
                unsigned index=((flags&4) ? 4u : 0u)|((flags&8) ? 2u : 0u)|((flags&2) ? 1u : 0u);
                const uint32_t expected=(truth[condition]&(1u<<index)) ? encodings[i].target : encodings[i].fall;
                instruction(m,(uint16_t)(0x6c00+(condition<<8)+encodings[i].opcode),flags);
                put16(m->ram+0x1002,encodings[i].extension);
                CHECK(!one(m) && m->state.pc==expected && m->state.sr==(0x2700|flags));
                CHECK(m->state.d[0]==0x12345678 && m->state.a[0]==0x1800 && m->state.sp==0x200000);
            }
    for(i=0;i<sizeof(corpus)/sizeof(corpus[0]);++i) {
        instruction(m,corpus[i].opcode,corpus[i].flags);
        CHECK(!one(m) && m->state.pc==(uint32_t)(0x1000+corpus[i].delta) &&
              m->state.sr==(0x2700u|corpus[i].flags));
    }
    instruction(m,0x6dff,8);
    CHECK(!failed_atomic(m,JW_FAULT_ADDRESS) && m->state.fault_address==0x1001);
    instruction(m,0x6dff,0);
    CHECK(!one(m) && m->state.pc==0x1002);
    instruction(m,0x6d00,0);
    m->state.pc=0x1ffffe;
    put16(m->ram+0x1ffffe,0x6d00);
    CHECK(!failed_atomic(m,JW_FAULT_ADDRESS) && m->state.fault_address==0x200000);
    return 0;
}

static int signed_branch_guest(jw_machine *m)
{
    uint16_t guest[] = {
        0x70ff, 0x0c80, 0, 1,       /* CMPI.L #1,D0 with D0=-1 */
        0x6d02, 0x4afc, 0x7201,    /* BLT.B reaches the first marker */
        0x7001, 0x0c80, 0xffff, 0xffff,
        0x6e00, 4, 0x4afc, 0x7402, /* BGT.W reaches the second marker */
        0x0c80, 0, 1,              /* Equal comparison */
        0x6c02, 0x4afc, 0x7603,    /* BGE.B takes equality */
        0x0c80, 0, 1,              /* Restore CCR after writing the marker */
        0x6f00, 4, 0x4afc, 0x7804, /* BLE.W takes equality */
        0x0c80, 0, 1,
        0x6e04, 0x4e72, 0x2700, 0x4afc, /* BGT.B falls through to STOP */
    };
    jw_input input={{0,0}};
    jw_advance_result result;
    jw_state state;
    CHECK(load_words(m,guest,sizeof(guest)/sizeof(guest[0]),0x1000)==JW_OK);
    jw_status status=jw_machine_advance(m,32,&input,&result);
    CHECK(jw_machine_inspect(m,&state)==JW_OK);
    if (status!=JW_OK || result.stop_reason!=JW_STOP_WAITING || result.retired_instructions!=17)
        fprintf(stderr,"signed branch guest: status=%u stop=%u retired=%u PC=%x fault=%u at %x\n",
                status,result.stop_reason,result.retired_instructions,state.pc,state.fault,state.fault_pc);
    CHECK(status==JW_OK && result.stop_reason==JW_STOP_WAITING && result.retired_instructions==17);
    CHECK(state.pc==0x1044 &&
          state.d[1]==1 && state.d[2]==2 && state.d[3]==3 && state.d[4]==4);
    guest[4]=0x6c02; /* Reversing the first comparison must fault on the trap. */
    CHECK(load_words(m,guest,sizeof(guest)/sizeof(guest[0]),0x1000)==JW_OK);
    CHECK(jw_machine_advance(m,32,&input,&result)==JW_GUEST_FAULT &&
          result.retired_instructions==3);
    CHECK(jw_machine_inspect(m,&state)==JW_OK && state.fault==JW_FAULT_UNSUPPORTED_OPCODE &&
          state.fault_pc==0x100a && state.d[1]==0);
    return 0;
}

static int development_vectors(void)
{
    jw_config c={JW_API_VERSION,2};jw_machine *m=NULL;unsigned i,j,k,x;
    static const struct {uint16_t store,post_store,load,post_load,reg,imm;uint32_t width,mask,negative,upper;} moves[]={
        {0x1080,0x10c0,0x1210,0x1218,0x1200,0x123c,1,0xff,0x80,0xaabbcc00},
        {0x3080,0x30c0,0x3210,0x3218,0x3200,0x323c,2,0xffff,0x8000,0xaabb0000},
        {0x2080,0x20c0,0x2210,0x2218,0x2200,0x223c,4,UINT32_MAX,0x80000000,0}};
    CHECK(jw_machine_create(&c,&m)==JW_OK);
    for(i=0;i<3;++i)for(j=0;j<3;++j)for(x=0;x<2;++x){
        uint32_t value=j==0 ? 0 : j==1 ? moves[i].negative : 0x7f;
        uint32_t flags=(x ? 16u : 0u)|(j==0 ? 4u : j==1 ? 8u : 0u);
        uint32_t address=i ? 0x1800 : 0x1801;
        for(k=0;k<6;++k){
            const uint16_t ops[]={moves[i].store,moves[i].post_store,moves[i].load,moves[i].post_load,moves[i].reg,moves[i].imm};
            instruction(m,ops[k],(x ? 16u : 0u)|15);m->state.a[0]=address;m->state.d[0]=value;
            if(k==2 || k==3){
                if(i==0)m->ram[address]=(uint8_t)value;else if(i==1)put16(m->ram+address,value);else put32(m->ram+address,value);
            }
            if(k==5){if(i==2)put32(m->ram+0x1002,value);else put16(m->ram+0x1002,value);}
            CHECK(!one(m) && (m->state.sr&31)==flags && m->state.pc==0x1002+(k==5 ? (i==2 ? 4u : 2u) : 0));
            CHECK(m->state.a[0]==address+((k==1 || k==3) ? moves[i].width : 0));
            if(k>=2)CHECK(m->state.d[1]==(moves[i].upper|value));
            else{
                uint8_t expected[4];unsigned b;
                for(b=0;b<moves[i].width;++b)expected[b]=(uint8_t)(value>>(8*(moves[i].width-1-b)));
                CHECK(!memcmp(m->ram+address,expected,moves[i].width) && m->state.d[0]==value && !m->ram[address-1] && !m->ram[address+moves[i].width]);
            }
        }
    }
    /* Complete extents, alignment and byte-MMIO refusal, in both directions
     * and both EA modes. Postincrement must not escape a failed transaction. */
    for(i=0;i<3;++i)for(k=0;k<4;++k){
        const uint16_t ops[]={moves[i].store,moves[i].post_store,moves[i].load,moves[i].post_load};
        uint32_t last=JW_ARENA_BYTES-moves[i].width;
        instruction(m,ops[k],31);m->state.a[0]=last;m->state.d[0]=0x12345678;
        CHECK(!one(m) && m->state.a[0]==last+((k==1 || k==3) ? moves[i].width : 0));
        instruction(m,ops[k],31);m->state.a[0]=i==2 ? JW_ARENA_BYTES-2 : JW_ARENA_BYTES;
        CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));
        if(i){instruction(m,ops[k],31);m->state.a[0]=0x1801;CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));}
        if(!i){instruction(m,ops[k],31);m->state.a[0]=0xf00402;CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));}
    }
    /* For MOVE.B Dn,(An)+ every A0-A6 and D0-D7 index is an architectural
     * field, not a separate addressing mode. This byte form excludes A7. */
    for(i=0;i<7;++i)for(j=0;j<8;++j){
        instruction(m,(uint16_t)(0x10c0|(i<<9)|j),16);m->state.a[i]=0x1801;m->state.d[j]=0x80;
        CHECK(!one(m) && m->ram[0x1801]==0x80 && m->state.a[i]==0x1802 && (m->state.sr&31)==24);
    }
    {static const struct {uint16_t op;uint32_t old,result,flags;} q[]={
        {0x5340,0x12340000,0x1234ffff,25},{0x5340,0x12348000,0x12347fff,2},
        {0x5340,0x12340001,0x12340000,4},{0x5380,0,UINT32_MAX,25},
        {0x5380,0x80000000,0x7fffffff,2},{0x5380,1,0,4}};
     for(i=0;i<sizeof(q)/sizeof(q[0]);++i){instruction(m,q[i].op,31);m->state.d[0]=q[i].old;CHECK(!one(m) && m->state.d[0]==q[i].result && (m->state.sr&31)==q[i].flags && m->state.pc==0x1002);}}
    instruction(m,0x5288,31);m->state.a[0]=UINT32_MAX;CHECK(!one(m) && !m->state.a[0] && (m->state.sr&31)==31);
    instruction(m,0x5388,31);m->state.a[0]=0;CHECK(!one(m) && m->state.a[0]==UINT32_MAX && (m->state.sr&31)==31);
    for(x=0;x<2;++x){
        instruction(m,0x0240,(x ? 16u : 0u)|15);put16(m->ram+0x1002,0x8000);
        m->state.d[0]=0xaabbffff;CHECK(!one(m) && m->state.d[0]==0xaabb8000 && (m->state.sr&31)==(x ? 24u : 8u) && m->state.pc==0x1004);
        instruction(m,0x0240,(x ? 16u : 0u)|15);put16(m->ram+0x1002,0);
        CHECK(!one(m) && m->state.d[0]==0x12340000 && (m->state.sr&31)==(x ? 20u : 4u));
        instruction(m,0x0c40,x ? 16 : 0);m->state.d[0]=0;put16(m->ram+0x1002,1);
        CHECK(!one(m) && (m->state.sr&31)==(x ? 25u : 9u));
    }
    instruction(m,0x41f9,31);put32(m->ram+0x1002,UINT32_MAX);CHECK(!one(m) && m->state.a[0]==UINT32_MAX && (m->state.sr&31)==31 && m->state.pc==0x1006);
    put16(m->ram+0x1006,0x1010);CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));
    instruction(m,0x43e8,31);put16(m->ram+0x1002,0xfffe);m->state.a[0]=1;
    CHECK(!one(m) && m->state.a[1]==UINT32_MAX && (m->state.sr&31)==31 && m->state.pc==0x1004);
    instruction(m,0x43e8,31);put16(m->ram+0x1002,2);m->state.a[0]=UINT32_MAX;
    CHECK(!one(m) && m->state.a[1]==1 && (m->state.sr&31)==31);
    for(i=0;i<32;++i){
        instruction(m,0x51c8,i);put16(m->ram+0x1002,0xfffe);m->state.d[0]=0xabcd0001;
        CHECK(!one(m) && m->state.d[0]==0xabcd0000 && (m->state.sr&31)==i && m->state.pc==0x1000);
        instruction(m,0x51c8,i);put16(m->ram+0x1002,0x7fff);m->state.d[0]=0xabcd0000;
        CHECK(!one(m) && m->state.d[0]==0xabcdffff && (m->state.sr&31)==i && m->state.pc==0x1004);
    }
    /* Literal truth masks for C,Z in order 00,01,10,11; N,V,X do not
     * participate. Both displacement widths, taken/not, preserve all CCR. */
    {static const struct {uint16_t op;unsigned truth;} branches[]={{0x6200,1},{0x6300,14},{0x6400,3},{0x6500,12},{0x6700,10}};
     for(i=0;i<5;++i)for(j=0;j<32;++j)for(k=0;k<2;++k){
        unsigned cz=((j&1) ? 2u : 0u)|((j&4) ? 1u : 0u);int taken=(branches[i].truth>>cz)&1;
        instruction(m,(uint16_t)(branches[i].op|(k ? 0 : 6)),j);put16(m->ram+0x1002,6);
        CHECK(!one(m) && m->state.pc==(taken ? 0x1008u : k ? 0x1004u : 0x1002u) && (m->state.sr&31)==j);
     }}
    {static const uint16_t unsupported[]={0x101f,0x1ec0,0x41ff,0x5348,0x5208,0x6802,0x0248,0x1008,0x103d};
     for(i=0;i<sizeof(unsupported)/sizeof(unsupported[0]);++i){instruction(m,unsupported[i],31);CHECK(!failed_atomic(m,JW_FAULT_UNSUPPORTED_OPCODE));}}
    {static const uint16_t extensions[]={0x41f9,0x43e8,0x123c,0x323c,0x223c,0x0240,0x51c8,0x6700};
     for(i=0;i<sizeof(extensions)/sizeof(extensions[0]);++i){instruction(m,extensions[i],0);m->state.pc=0x1ffffe;put16(m->ram+0x1ffffe,extensions[i]);CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));}}
    instruction(m,0x51c8,31);put16(m->ram+0x1002,1);m->state.d[0]=1;CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));
    instruction(m,0x67ff,4);CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));
    instruction(m,0x1010,0);m->state.pc=0x1ffffe;put16(m->ram+0x1ffffe,0x1010);CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));
    /* A valid staged RAM or MMIO write is rolled back if its next PC cannot
     * be fetched. The serial/palette state and input remain intact too. */
    for(i=0;i<2;++i){instruction(m,0x3080,31);m->state.a[0]=i ? 0xf00402 : 0x1800;m->state.pc=0x1ffffe;put16(m->ram+0x1ffffe,0x3080);CHECK(!failed_atomic(m,JW_FAULT_ADDRESS));}
    instruction(m,0x5140,0);m->state.d[0]=8;CHECK(!one(m) && !m->state.d[0] && (m->state.sr&31)==4);
    instruction(m,0x5088,31);m->state.a[0]=UINT32_MAX-6;CHECK(!one(m) && m->state.a[0]==1 && (m->state.sr&31)==31);
    instruction(m,0x5188,31);m->state.a[0]=7;CHECK(!one(m) && m->state.a[0]==UINT32_MAX && (m->state.sr&31)==31);
    CHECK(!signed_branches(m) && !signed_branch_guest(m));
    /* The 320x240 profile has the same extended forms. */
    m->profile_id=3;
    CHECK(!signed_branches(m) && !signed_branch_guest(m));
    /* Newly accepted instructions are still refused by the old profile. */
    m->profile_id=1;
    {static const uint16_t added[]={0xd1fc,0xd0fc,0x20d8,0x1080,0x10c0,0x1210,0x1218,0x1200,0x123c,0x3080,0x30c0,0x3210,0x3218,0x3200,0x323c,0x2080,0x20c0,0x2210,0x2218,0x2200,0x223c,0x41f9,0x43e8,0x41d0,0x41f8,0x41fb,0x4200,0x4210,0x4218,0x4220,0x4230,0x4238,0x4239,0x4250,0x4258,0x4270,0x4278,0x4279,0x4280,0x4290,0x4298,0x42b0,0x42b8,0x42b9,0x4a20,0x4a30,0x4a38,0x4a39,0x4a50,0x4a58,0x4a60,0x4a68,0x4a70,0x4a78,0x4a79,0x4a80,0x4a90,0x4a98,0x4aa0,0x4aa8,0x4ab0,0x4ab8,0x4ab9,
        0x11c0,0x13c0,0x31c0,0x31c8,0x33c8,0x21c0,0x21c8,0x23c8,0x10bc,0x10fc,0x113c,0x117c,0x11fc,0x13fc,0x30bc,0x30fc,0x313c,0x31fc,0x20bc,0x213c,0x21fc,0x3f3c,0x2260,0x2278,0x2279,0x227b,0x227c,0x3240,0x3248,0x3250,0x3258,0x3260,0x3268,0x3270,0x3278,0x3279,0x327a,0x327b,0x1038,0x1039,0x103a,0x1030,0x3008,0x3020,0x3030,0x3038,0x303a,0x303b,0x2020,0x2030,0x2038,0x203b,0x5010,0x5018,0x5020,0x5028,0x5030,0x5038,0x5039,0x5050,0x5058,0x5060,0x5070,0x5078,0x5079,0x5098,0x50a0,0x50a8,0x50b0,0x50b8,0x5110,0x5118,0x5120,0x5128,0x5130,0x5138,0x5139,0x5150,0x5158,0x5160,0x5170,0x5178,0x5179,0x5190,0x5198,0x51a0,0x51a8,0x51b0,0x51b8,0x51b9,0x5340,0x5380,0x5288,0x5388,0x0240,0x51c8,0x6202,0x6302,0x6402,0x6502,0x6702,
        0x2f00,0x260f,0x202f,0x2e42,0x387c,0x1eef,0x41f1,0x4240,0x42a0,0x4840,
        0x48e0,0x4cd8,0x4880,0x48c0,0x4e90,0x4eb9,0x4e75,0x6a02,0x6a00,0x6b00,0x46fc,0x295f,0xd159,
        0xd100,0xd108,0x9140,0x9188,0xc100,0x8108,0xc140,0xc148,0xc188,0x0108,0x01c8,0x4e50,0x4e58,0x6100,0x4e77,0x023c,0x003c,0x0a3c,
        0x8000,0x8150,0x80bc,0xb190,0xb140,0x0010,0x0a68,0x0290,0x4650,0x4690,0x4620,0xc040,0xc190,0x81c0,0x81d0,0x81fc,
        0xd080,0xd088,0xd090,0xd0a8,0xd1c0,0xd1c8,0xd040,0x0640,0x0680,0x50b9,0x508f,
        0x9080,0x9088,0x91c0,0x91c8,0xb088,0xb0a8,0xb1c8,0x4400,0x4480,
        0xc080,0xc0a8,0x0280,0x4600,0x4a00,0x4a40,0x0800,0xe080,0xe088,0xe188,0xe100,0xe160,0xe0a0,0xe1b8,0xe0d0,0xe3d8,0xe4e0,0xe7e8,0xe2f8,0xe5f9,0xc0c0,0xc0e8,0x80c0,
        0x4000,0x4050,0x4040,0x4800,0x4810,0x50c0,0x51d0,0x0140,0x0180,0x01c0,0x0100,0x0850,0x0890,0x08d0,0x4ed0,0x4efa,0xc1c0,0xc1d0,0x44c0,0x44fc,0x4ac0,0x4ad0,0x4e76};
     for(i=0;i<sizeof(added)/sizeof(added[0]);++i){instruction(m,added[i],0);CHECK(!failed_atomic(m,JW_FAULT_UNSUPPORTED_OPCODE));}}
    for(i=0;i<4;++i){instruction(m,(uint16_t)(0x6c02+(i<<8)),0);CHECK(!failed_atomic(m,JW_FAULT_UNSUPPORTED_OPCODE));}
    jw_machine_destroy(m);return 0;
}
int main(int argc, char **argv)
{
    jw_config c={JW_API_VERSION,1}; jw_machine *m=NULL; jw_state s;
    jw_input input={{0,0}}; jw_advance_result r;
    const uint16_t q7f[]={0x707f}, q80[]={0x7080}, qff[]={0x70ff}, qzero[]={0x7000};
    const uint16_t carryw[]={0x70ff,0x5240}, carryl[]={0x70ff,0x5280};
    const uint16_t eight[]={0x7000,0x5080}, over[]={0x23fc,0,0x7fff,0,0x1800,0x3039,0,0x1802,0x5240};
    const uint16_t overlong[]={0x23fc,0x7fff,0xffff,0,0x1800,0x2039,0,0x1800,0x5280};
    const uint16_t cmpborrow[]={0x7000,0x0c40,1}, cmpover[]={0x7080,0x0c80,0x7fff,0xffff};
    const uint16_t preserve[]={0x70ff,0x5240,0x7000,0x0c40,0};
    const uint16_t word[]={0x70ff,0x33fc,0x5678,0,0x1800,0x3039,0,0x1800};
    const uint16_t endian[]={0x23fc,0x1234,0x5678,0,0x1800,0x2039,0,0x1800,0x23c0,0,0x1810};
    const uint16_t bra[]={0x6004,0x7001,0x7002,0x7003}, braw[]={0x6000,6,0x7001,0x7002,0x7003};
    const uint16_t back[]={0x6000,0xfffe}, backbyte[]={0x60fe};
    const uint16_t bne[]={0x7001,0x6604,0x7002,0x7003,0x7004};
    const uint16_t bnew[]={0x7001,0x6600,6,0x7002,0x7003,0x7004};
    const uint16_t bneno[]={0x7000,0x6604,0x707f}, bnewno[]={0x7000,0x6600,6,0x707f};
    const uint16_t nop[]={0x70ff,0x4e71};
    const uint16_t bad[][5]={{0x7101},{0x4e73},{0x33fc,1,0,0x1801},{0x23fc,1,2,0x001f,0xfffe},
        {0x2039,0x0100,0},{0x3039,0x00f0,0x0050},{0x4e72,0},{0x4e72,0xa700},{0x4e72,0x2800},{0x33c0},{0x60ff}};
    size_t i;
    CHECK(jw_machine_create(&c,&m)==JW_OK);
    if(argc==3 && !strcmp(argv[1],"--forms")) {
        uint8_t image[512],bytes[4];size_t size,copied;FILE *f=fopen(argv[2],"rb");
        CHECK(f);size=fread(image,1,sizeof(image),f);CHECK(!ferror(f) && !fclose(f) && size<sizeof(image));
        m->profile_id=2;CHECK(jw_machine_load(m,image,size)==JW_OK);
        CHECK(jw_machine_advance(m,1000,&input,&r)==JW_OK && r.stop_reason==JW_STOP_WAITING && r.actual_steps<1000);
        CHECK(jw_machine_inspect(m,&s)==JW_OK && s.pc==0x108c && s.d[1]==0xfffe && s.d[2]==0x12345677 && s.d[3]==0 && s.a[0]==0x180c && s.a[1]==0x1814);
        CHECK(jw_machine_read_ram(m,0x1810,bytes,4,&copied)==JW_OK && copied==4 && !memcmp(bytes,"\x78\x78\x78\x78",4));
        jw_machine_destroy(m);return 0;
    }
    if(argc==4 && !strcmp(argv[1],"--fixture")) {
        unsigned expected=0; int result;
        CHECK(sscanf(argv[3],"%u",&expected)==1 && expected<=128);
        result=generated_fixture(m,argv[2],expected); jw_machine_destroy(m); return result;
    }
    CHECK(!vector(m,q7f,1,1,127,0,0x1002)); CHECK(!vector(m,q80,1,1,0xffffff80,8,0x1002));
    CHECK(!vector(m,qff,1,1,UINT32_MAX,8,0x1002)); CHECK(!vector(m,qzero,1,1,0,4,0x1002));
    CHECK(!vector(m,carryw,2,2,0xffff0000,21,0x1004)); CHECK(!vector(m,carryl,2,2,0,21,0x1004));
    CHECK(!vector(m,eight,2,2,8,0,0x1004)); CHECK(!vector(m,over,9,3,0x8000,10,0x1012));
    CHECK(!vector(m,overlong,9,3,0x80000000,10,0x1012));
    CHECK(!vector(m,cmpborrow,3,2,0,9,0x1006)); CHECK(!vector(m,cmpover,4,2,0xffffff80,2,0x1008));
    CHECK(!vector(m,preserve,5,4,0,20,0x100a)); CHECK(!vector(m,word,8,3,0xffff5678,0,0x1010));
    CHECK(!vector(m,endian,11,3,0x12345678,0,0x1016));
    { uint8_t bytes[4]; size_t copied; CHECK(jw_machine_read_ram(m,0x1810,bytes,4,&copied)==JW_OK && copied==4); CHECK(!memcmp(bytes,"\x12\x34\x56\x78",4)); }
    CHECK(!vector(m,bra,4,2,3,0,0x1008)); CHECK(!vector(m,braw,5,2,3,0,0x100a));
    CHECK(!vector(m,back,2,7,0,0,0x1000)); CHECK(!vector(m,backbyte,1,7,0,0,0x1000));
    CHECK(!vector(m,bne,5,3,4,0,0x100a)); CHECK(!vector(m,bnew,6,3,4,0,0x100c));
    CHECK(!vector(m,bneno,3,3,127,0,0x1006)); CHECK(!vector(m,bnewno,4,3,127,0,0x1008));
    CHECK(!vector(m,nop,2,2,UINT32_MAX,8,0x1004));
    for(i=0;i<sizeof(bad)/sizeof(bad[0]);++i) {
        uint8_t bytes[4]={99,99,99,99}; size_t copied;
        CHECK(load_words(m,bad[i],5,0x1000)==JW_OK);
        CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && r.actual_steps==0);
        CHECK(jw_machine_inspect(m,&s)==JW_OK && s.pc==0x1000 && s.sr==0x2700 && s.d[0]==0);
        CHECK(jw_machine_read_ram(m,0x1ffffc,bytes,4,&copied)==JW_OK && !bytes[0] && !bytes[1] && !bytes[2] && !bytes[3]);
    }
    { const uint16_t extension[]={0x23fc};
      CHECK(load_words(m,extension,1,0x1ffffe)==JW_OK);
      CHECK(jw_machine_advance(m,1,&input,&r)==JW_GUEST_FAULT && !r.actual_steps);
      CHECK(jw_machine_inspect(m,&s)==JW_OK && s.pc==0x1ffffe && s.fault_address==0x200000); }
    if(argc==2 && !strcmp(argv[1],"--expect-wrong")) { CHECK(s.pc==0xdead); }
    else CHECK(argc==1);
    jw_machine_destroy(m);CHECK(!development_vectors()); return 0;
}
